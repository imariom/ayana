"""Small models for the samples' generators, as .gltf with everything inside: parts of one material each, with morph targets, and clips that move those."""

import base64
import json
import math
import struct


def normals(points, faces):
    out = [[0.0, 0.0, 0.0] for _ in points]
    for k in range(0, len(faces), 3):
        a, b, c = (points[faces[k + i]] for i in range(3))
        u, v = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        for i in range(3):
            for j in range(3):
                out[faces[k + i]][j] += n[j]
    return [tuple(round(x / (math.hypot(*n) or 1.0), 5) for x in n) for n in out]


def grid(columns, rows):
    """The triangles of (columns + 1) * (rows + 1) points, row after row."""
    faces = []
    for j in range(rows):
        for i in range(columns):
            a = j * (columns + 1) + i
            faces += [a, a + columns + 1, a + 1, a + 1, a + columns + 1, a + columns + 2]
    return faces


def ball(size, at=(0, 0, 0), columns=24, rows=16, bottom=math.pi, tip=0.0):
    """An ellipsoid, its seam at the back. `bottom`: how far down it goes, pi for all of it. `tip`: how far it's turned forward, radians."""
    points = []
    for j in range(rows + 1):
        up = bottom * j / rows
        for i in range(columns + 1):
            a = 2 * math.pi * i / columns + math.pi
            x, y, z = size[0] * math.sin(up) * math.sin(a), size[1] * math.cos(up), size[2] * math.sin(up) * math.cos(a)
            y, z = y * math.cos(tip) - z * math.sin(tip), y * math.sin(tip) + z * math.cos(tip)
            points.append((at[0] + x, at[1] + y, at[2] + z))
    return points, grid(columns, rows)


class Model:
    def __init__(self):
        self.blob, self.views, self.accessors, self.meshes, self.nodes, self.materials, self.pictures = bytearray(), [], [], [], [], [], []

    def accessor(self, values, kind="VEC3", code="f", bounds=False):
        while len(self.blob) % 4:
            self.blob.append(0)
        rows = [v if isinstance(v, (list, tuple)) else (v,) for v in values]
        if code == "f":
            rows = [struct.unpack(f"<{len(r)}f", struct.pack(f"<{len(r)}f", *(round(x, 5) + 0.0 for x in r))) for r in rows]
        data = struct.pack(f"<{len(rows) * len(rows[0])}{code}", *[x for r in rows for x in r])
        self.views.append({"buffer": 0, "byteOffset": len(self.blob), "byteLength": len(data)})
        self.blob.extend(data)
        out = {"bufferView": len(self.views) - 1, "componentType": {"f": 5126, "H": 5123}[code], "count": len(rows), "type": kind}
        if bounds:
            out |= {"min": [min(c) for c in zip(*rows)], "max": [max(c) for c in zip(*rows)]}
        self.accessors.append(out)
        return len(self.accessors) - 1

    def material(self, name, color, rough=0.7, picture=""):
        """`color` as a screen shows it, 0 to 1. `picture`: a file beside the model, such as "../Textures/grass.png"."""
        surface = {"baseColorFactor": [*(round(c ** 2.2, 4) for c in color), 1], "metallicFactor": 0, "roughnessFactor": rough}
        if picture:
            surface["baseColorTexture"] = {"index": len(self.pictures)}
            self.pictures.append(picture)
        self.materials.append({"name": name, "pbrMetallicRoughness": surface})
        return len(self.materials) - 1

    def part(self, name, material, points, faces, shapes=None, uv=None):
        """`shapes`: for each morph target's name, where the points are then."""
        base = normals(points, faces)
        attributes = {"POSITION": self.accessor(points, bounds=True), "NORMAL": self.accessor(base)}
        if uv:
            attributes["TEXCOORD_0"] = self.accessor(uv, "VEC2")
        primitive = {"attributes": attributes, "indices": self.accessor(faces, "SCALAR", "H"), "material": material}
        mesh = {"name": name, "primitives": [primitive]}
        if shapes:
            primitive["targets"] = [{"POSITION": self.accessor([tuple(b - a for a, b in zip(p, q)) for p, q in zip(points, there)], bounds=True),
                                     "NORMAL": self.accessor([tuple(b - a for a, b in zip(p, q)) for p, q in zip(base, normals(there, faces))])} for there in shapes.values()]
            mesh["extras"] = {"targetNames": list(shapes)}
        self.meshes.append(mesh)
        self.nodes.append({"name": name, "mesh": len(self.meshes) - 1})

    def text(self) -> str:
        pictures = {"textures": [{"source": i} for i in range(len(self.pictures))], "images": [{"uri": p} for p in self.pictures]} if self.pictures else {}
        return json.dumps(pictures | {"asset": {"version": "2.0", "generator": "Ayana's tools/samples/gltf.py"}, "scene": 0, "scenes": [{"nodes": list(range(len(self.nodes)))}], "nodes": self.nodes,
                           "meshes": self.meshes, "materials": self.materials, "accessors": self.accessors, "bufferViews": self.views,
                           "buffers": [{"byteLength": len(self.blob), "uri": "data:application/octet-stream;base64," + base64.b64encode(bytes(self.blob)).decode()}]}, separators=(",", ":")) + "\n"
