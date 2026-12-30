#!/usr/bin/env python3
"""The desert explorer as one light model, from its 15 pieces (TODO 7.1 f, D-403).

    make_explorer.py GEAR_FOLDER OUT.glb [--size 512]

The pieces (Suit.glb, Helmet.glb, ...) share one skeleton and hold all its clips each. This makes one file of them: one skeleton, each clip once, every
piece a mesh of its own name, smaller numbers for the vertices, and pictures at most --size wide. The pieces themselves aren't changed. Pictures are made
smaller by macOS's `sips`, so it runs on a Mac; the samples have what it made.
"""

import glob
import json
import os
import struct
import subprocess
import sys
import tempfile

KINDS = {5120: ("b", 1), 5121: ("B", 1), 5122: ("h", 2), 5123: ("H", 2), 5125: ("I", 4), 5126: ("f", 4)}
PARTS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


class Piece:
    def __init__(self, path):
        with open(path, "rb") as f:
            data = f.read()
        length = struct.unpack_from("<I", data, 12)[0]
        self.name = os.path.splitext(os.path.basename(path))[0]
        self.g, self.bin = json.loads(data[20:20 + length]), data[28 + length:]

    def read(self, index):
        """An accessor's rows."""
        a = self.g["accessors"][index]
        view = self.g["bufferViews"][a["bufferView"]]
        letter, size = KINDS[a["componentType"]]
        n = PARTS[a["type"]]
        step = view.get("byteStride") or size * n
        at = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        return [struct.unpack_from(f"<{n}{letter}", self.bin, at + i * step) for i in range(a["count"])]

    def view(self, index):
        v = self.g["bufferViews"][index]
        return self.bin[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]


class Out:
    def __init__(self):
        self.bin, self.views, self.accessors, self.known = bytearray(), [], [], {}

    def view(self, data, **more):
        self.bin += b"\0" * (-len(self.bin) % 4)
        self.views.append({"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(data), **more})
        self.bin += data
        return len(self.views) - 1

    def accessor(self, rows, kind, letter, component, stride=0, normalized=False, target=0, bounds=False):
        n = PARTS[kind]
        pad = b"\0" * max(0, stride - n * KINDS[component][1])
        data = b"".join(struct.pack(f"<{n}{letter}", *r) + pad for r in rows)
        key = (data, kind, component)
        if key in self.known:
            return self.known[key]
        more = {**({"byteStride": stride} if stride else {}), **({"target": target} if target else {})}
        a = {"bufferView": self.view(data, **more), "componentType": component, "count": len(rows), "type": kind}
        if normalized:
            a["normalized"] = True
        if bounds:
            f = [struct.unpack(f"<{n}{letter}", struct.pack(f"<{n}{letter}", *r)) for r in rows]
            a["min"], a["max"] = [min(c) for c in zip(*f)], [max(c) for c in zip(*f)]
        self.accessors.append(a)
        self.known[key] = len(self.accessors) - 1
        return self.known[key]


def smaller(data, png, size, folder):
    end = "png" if png else "jpg"
    a, b = os.path.join(folder, "in." + end), os.path.join(folder, "out." + end)
    with open(a, "wb") as f:
        f.write(data)
    width = int(subprocess.run(["sips", "-g", "pixelWidth", a], check=True, capture_output=True, text=True).stdout.split()[-1])
    options = [] if width <= size else ["-Z", str(size)]
    options += [] if png else ["-s", "format", "jpeg", "-s", "formatOptions", "80"]
    if not options:
        return data
    subprocess.run(["sips", *options, a, "--out", b], check=True, capture_output=True)
    with open(b, "rb") as f:
        made = f.read()
    return min(made, data, key=len)


def whole(weights):
    """Four weights as bytes that add up to 255."""
    total = sum(weights) or 1.0
    w = [round(x / total * 255) for x in weights]
    w[w.index(max(w))] += 255 - sum(w)
    return w


def main():
    source, target = sys.argv[1], sys.argv[2]
    size = int(sys.argv[sys.argv.index("--size") + 1]) if "--size" in sys.argv else 512
    pieces = [Piece(p) for p in sorted(glob.glob(os.path.join(source, "*.glb")))]
    out = Out()
    nodes, place, joints, binds = [], {}, [], {}
    images, textures, samplers, materials, meshes = [], [], [{}], [], []
    clips, order = {}, []

    def node_of(piece, i, parents):
        name = piece.g["nodes"][i]["name"]
        if name not in place:
            place[name] = len(nodes)
            nodes.append({k: v for k, v in piece.g["nodes"][i].items() if k in ("name", "translation", "rotation", "scale", "matrix")})
            if i in parents:
                nodes[node_of(piece, parents[i], parents)].setdefault("children", []).append(place[name])
        return place[name]

    for piece in pieces:
        g = piece.g
        parents = {c: i for i, n in enumerate(g["nodes"]) for c in n.get("children", [])}
        skin = g["skins"][0]
        for joint, bind in zip(skin["joints"], piece.read(skin["inverseBindMatrices"])):
            at = node_of(piece, joint, parents)
            if at not in binds:
                joints.append(at)
                binds[at] = bind
        for clip in g["animations"]:
            if clip["name"] not in clips:
                clips[clip["name"]] = {}
                order.append(clip["name"])
            for c in clip["channels"]:
                key = (node_of(piece, c["target"]["node"], parents), c["target"]["path"])
                if key not in clips[clip["name"]]:
                    s = clip["samplers"][c["sampler"]]
                    clips[clip["name"]][key] = (piece.read(s["input"]), piece.read(s["output"]), s.get("interpolation", "LINEAR"))

    with tempfile.TemporaryDirectory() as folder:
        for piece in pieces:
            g = piece.g
            skin = g["skins"][0]["joints"]
            to_ours = [joints.index(place[g["nodes"][j]["name"]]) for j in skin]
            data = {}  # a texture that means light or roughness can be half as wide
            for m in g.get("materials", []):
                for name, t in (("emissiveTexture", m.get("emissiveTexture")), ("orm", m["pbrMetallicRoughness"].get("metallicRoughnessTexture"))):
                    if t:
                        data[g["textures"][t["index"]]["source"]] = size // 2
            first_image, first_texture = len(images), len(textures)
            for i, image in enumerate(g.get("images", [])):
                png = image["mimeType"] == "image/png"
                images.append({"mimeType": image["mimeType"], "name": f"{piece.name} {i}", "bufferView": out.view(smaller(piece.view(image["bufferView"]), png, data.get(i, size), folder))})
            for t in g.get("textures", []):
                textures.append({"source": first_image + t["source"], "sampler": 0})
            first_material = len(materials)
            for m in g.get("materials", []):
                m = json.loads(json.dumps(m))
                for t in (m.get("normalTexture"), m.get("occlusionTexture"), m.get("emissiveTexture"), m["pbrMetallicRoughness"].get("baseColorTexture"),
                          m["pbrMetallicRoughness"].get("metallicRoughnessTexture")):
                    if t:
                        t["index"] += first_texture
                materials.append(m)
            primitives = []
            for p in (p for m in g["meshes"] for p in m["primitives"]):
                a = p["attributes"]
                weights = [whole(w) for w in piece.read(a["WEIGHTS_0"])]
                bones = [[to_ours[j] if w else 0 for j, w in zip(js, ws)] for js, ws in zip(piece.read(a["JOINTS_0"]), weights)]
                normals = [[max(-127, min(127, round(x * 127))) for x in n] for n in piece.read(a["NORMAL"])]
                uv = piece.read(a["TEXCOORD_0"])
                fits = all(-1e-4 <= x <= 1.0001 for t in uv for x in t)
                indices = piece.read(p["indices"])
                primitives.append({"attributes": {
                    "POSITION": out.accessor(piece.read(a["POSITION"]), "VEC3", "f", 5126, target=34962, bounds=True),
                    "NORMAL": out.accessor(normals, "VEC3", "b", 5120, stride=4, normalized=True, target=34962),
                    "TEXCOORD_0": out.accessor([[max(0, min(65535, round(x * 65535))) for x in t] for t in uv], "VEC2", "H", 5123, normalized=True, target=34962) if fits
                    else out.accessor(uv, "VEC2", "f", 5126, target=34962),
                    "JOINTS_0": out.accessor(bones, "VEC4", "B", 5121, target=34962),
                    "WEIGHTS_0": out.accessor(weights, "VEC4", "B", 5121, normalized=True, target=34962),
                }, "indices": out.accessor(indices, "SCALAR", "H", 5123, target=34963), "material": first_material + p["material"]})
            meshes.append({"name": piece.name, "primitives": primitives})

    skin = {"joints": joints, "inverseBindMatrices": out.accessor([binds[j] for j in joints], "MAT4", "f", 5126)}
    animations = []
    for name in order:
        clip = {"name": name, "samplers": [], "channels": []}
        for (node, path), (times, values, how) in clips[name].items():
            if all(max(abs(x - y) for x, y in zip(v, values[0])) < 1e-5 for v in values):  # it stays: its first and last say so
                times, values = [times[0], times[-1]], [values[0], values[-1]]
            clip["samplers"].append({"input": out.accessor(times, "SCALAR", "f", 5126, bounds=True), "interpolation": how,
                                     "output": out.accessor(values, f"VEC{len(values[0])}", "f", 5126)})
            clip["channels"].append({"sampler": len(clip["samplers"]) - 1, "target": {"node": node, "path": path}})
        animations.append(clip)
    children = {c for n in nodes for c in n.get("children", [])}
    roots = [i for i in range(len(nodes)) if i not in children]
    for i, m in enumerate(meshes):
        roots.append(len(nodes))
        nodes.append({"name": m["name"] + " Mesh" if m["name"] in place else m["name"], "mesh": i, "skin": 0})
    out.bin += b"\0" * (-len(out.bin) % 4)
    text = json.dumps({
        "asset": {"version": "2.0", "generator": "Ayana make_explorer.py"}, "scene": 0, "scenes": [{"nodes": roots}], "nodes": nodes, "meshes": meshes,
        "skins": [skin], "animations": animations, "materials": materials, "textures": textures, "images": images, "samplers": samplers,
        "accessors": out.accessors, "bufferViews": out.views, "buffers": [{"byteLength": len(out.bin)}],
        "extensionsUsed": ["KHR_materials_emissive_strength", "KHR_mesh_quantization"], "extensionsRequired": ["KHR_mesh_quantization"],
    }, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    os.makedirs(os.path.dirname(os.path.abspath(target)), exist_ok=True)
    with open(target, "wb") as f:
        f.write(b"glTF" + struct.pack("<II", 2, 28 + len(text) + len(out.bin)))
        f.write(struct.pack("<I", len(text)) + b"JSON" + text + struct.pack("<I", len(out.bin)) + b"BIN\0" + out.bin)
    print(f"{target}: {os.path.getsize(target) / 1e6:.1f} MB, {len(joints)} joints, {len(animations)} clips, {len(meshes)} pieces")


if __name__ == "__main__":
    main()
