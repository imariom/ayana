#!/usr/bin/env python3
"""Generates the low-poly glTF models used by samples/Sandbox (MIT, like the rest of the repo).

Run from the repository root:  python3 tools/gen_sample_models.py
Writes Models/tree.gltf (JSON + embedded base64 buffer, two materials, a node hierarchy)
and Models/rock.glb (binary glTF) into samples/Sandbox/Assets/. Output is deterministic.
"""

import base64
import json
import math
import os
import random
import struct

OUT = os.path.join("samples", "Sandbox", "Assets", "Models")


def flat(tris):
    """Triangles [(a, b, c)] of 3-tuples -> flat-shaded positions, normals, u16 indices."""
    pos, nrm, idx = [], [], []
    for a, b, c in tris:
        u = [b[i] - a[i] for i in range(3)]
        v = [c[i] - a[i] for i in range(3)]
        n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
        l = math.sqrt(sum(x * x for x in n)) or 1.0
        n = [x / l for x in n]
        for p in (a, b, c):
            idx.append(len(pos))
            pos.append(p)
            nrm.append(n)
    return pos, nrm, idx


def prism(radius, height, sides):
    tris = []
    for i in range(sides):
        a0 = 2 * math.pi * i / sides
        a1 = 2 * math.pi * (i + 1) / sides
        p0 = (radius * math.cos(a0), 0.0, -radius * math.sin(a0))
        p1 = (radius * math.cos(a1), 0.0, -radius * math.sin(a1))
        q0 = (p0[0], height, p0[2])
        q1 = (p1[0], height, p1[2])
        tris += [(p0, p1, q1), (p0, q1, q0)]
        tris.append(((0.0, height, 0.0), q0, q1))  # top cap
    return tris


def cone(radius, y0, height, sides, twist=0.0):
    tris = []
    apex = (0.0, y0 + height, 0.0)
    for i in range(sides):
        a0 = 2 * math.pi * i / sides + twist
        a1 = 2 * math.pi * (i + 1) / sides + twist
        p0 = (radius * math.cos(a0), y0, -radius * math.sin(a0))
        p1 = (radius * math.cos(a1), y0, -radius * math.sin(a1))
        tris.append((p0, p1, apex))
        tris.append(((0.0, y0, 0.0), p1, p0))  # bottom
    return tris


def icosphere(subdivisions, rnd, scale):
    t = (1.0 + math.sqrt(5.0)) / 2.0
    verts = [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t), (0, -1, -t), (0, 1, -t),
             (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]
    verts = [tuple(c / math.sqrt(sum(x * x for x in v)) for c in v) for v in verts]
    faces = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2),
             (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11),
             (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    for _ in range(subdivisions):
        cache, new = {}, []

        def mid(i, j):
            key = (min(i, j), max(i, j))
            if key not in cache:
                m = [(verts[i][k] + verts[j][k]) / 2 for k in range(3)]
                l = math.sqrt(sum(x * x for x in m))
                verts.append(tuple(x / l for x in m))
                cache[key] = len(verts) - 1
            return cache[key]

        for a, b, c in faces:
            ab, bc, ca = mid(a, b), mid(b, c), mid(c, a)
            new += [(a, ab, ca), (b, bc, ab), (c, ca, bc), (ab, bc, ca)]
        faces = new
    jitter = [1.0 + rnd.uniform(-0.18, 0.12) for _ in verts]
    pts = [tuple(v[k] * jitter[i] * scale[k] for k in range(3)) for i, v in enumerate(verts)]
    # Flatten the bottom so it sits on the ground.
    pts = [(p[0], max(p[1], -scale[1] * 0.35), p[2]) for p in pts]
    return [(pts[a], pts[b], pts[c]) for a, b, c in faces]


class Builder:
    def __init__(self):
        self.buffer = bytearray()
        self.views, self.accessors, self.meshes = [], [], []

    def _view(self, data, target):
        while len(self.buffer) % 4:
            self.buffer.append(0)
        self.views.append({"buffer": 0, "byteOffset": len(self.buffer), "byteLength": len(data), "target": target})
        self.buffer += data
        return len(self.views) - 1

    def mesh(self, name, tris, material):
        pos, nrm, idx = flat(tris)
        pv = self._view(b"".join(struct.pack("<3f", *p) for p in pos), 34962)
        nv = self._view(b"".join(struct.pack("<3f", *n) for n in nrm), 34962)
        iv = self._view(b"".join(struct.pack("<H", i) for i in idx), 34963)
        lo = [min(p[k] for p in pos) for k in range(3)]
        hi = [max(p[k] for p in pos) for k in range(3)]
        a = len(self.accessors)
        self.accessors += [
            {"bufferView": pv, "componentType": 5126, "count": len(pos), "type": "VEC3", "min": lo, "max": hi},
            {"bufferView": nv, "componentType": 5126, "count": len(nrm), "type": "VEC3"},
            {"bufferView": iv, "componentType": 5123, "count": len(idx), "type": "SCALAR"},
        ]
        self.meshes.append({"name": name, "primitives": [
            {"attributes": {"POSITION": a, "NORMAL": a + 1}, "indices": a + 2, "material": material}]})
        return len(self.meshes) - 1

    def gltf(self, nodes, materials, scene_nodes):
        return {
            "asset": {"version": "2.0", "generator": "Ayana tools/gen_sample_models.py"},
            "scene": 0,
            "scenes": [{"nodes": scene_nodes}],
            "nodes": nodes,
            "meshes": self.meshes,
            "materials": materials,
            "accessors": self.accessors,
            "bufferViews": self.views,
            "buffers": [{"byteLength": len(self.buffer)}],
        }


def material(name, rgb, roughness):
    return {"name": name, "pbrMetallicRoughness": {"baseColorFactor": [*rgb, 1.0], "metallicFactor": 0.0,
                                                   "roughnessFactor": roughness}}


def tree():
    b = Builder()
    trunk = b.mesh("Trunk", prism(0.12, 0.55, 6), 0)
    leaves = b.mesh("Leaves", cone(0.55, 0.0, 0.75, 7) + cone(0.42, 0.45, 0.65, 7, twist=0.4), 1)
    nodes = [
        {"name": "Tree", "children": [1, 2]},
        {"name": "Trunk", "mesh": trunk},
        {"name": "Leaves", "mesh": leaves, "translation": [0.0, 0.45, 0.0]},
    ]
    doc = b.gltf(nodes, [material("Bark", (0.20, 0.09, 0.04), 0.9), material("Leaves", (0.05, 0.28, 0.06), 0.75)], [0])
    doc["buffers"][0]["uri"] = "data:application/octet-stream;base64," + base64.b64encode(bytes(b.buffer)).decode()
    with open(os.path.join(OUT, "tree.gltf"), "w") as f:
        json.dump(doc, f, indent=1)


def rock():
    b = Builder()
    mesh = b.mesh("Rock", icosphere(1, random.Random(11), (0.55, 0.38, 0.45)), 0)
    doc = b.gltf([{"name": "Rock", "mesh": mesh, "translation": [0.0, 0.13, 0.0]}],
                 [material("Stone", (0.22, 0.22, 0.24), 0.85)], [0])
    js = json.dumps(doc, separators=(",", ":")).encode()
    js += b" " * ((4 - len(js) % 4) % 4)
    bin_ = bytes(b.buffer) + b"\0" * ((4 - len(b.buffer) % 4) % 4)
    glb = struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(js) + 8 + len(bin_))
    glb += struct.pack("<I4s", len(js), b"JSON") + js + struct.pack("<I4s", len(bin_), b"BIN\0") + bin_
    with open(os.path.join(OUT, "rock.glb"), "wb") as f:
        f.write(glb)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    tree()
    rock()
    print("wrote", ", ".join(sorted(os.listdir(OUT))))
