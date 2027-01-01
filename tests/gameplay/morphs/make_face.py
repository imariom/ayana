#!/usr/bin/env python3
"""Writes project/Assets/Models/face.gltf, a model with morph targets for this test and for tests/test_morphs.cpp.

Face: a square of 9 x 9 points, 2 wide, facing +Z. Targets: "Wide" (half as wide again) and "Nose" (its middle comes forward by 0.8, kept sparse as
exporters do), of which a quarter is there at rest. Lid: a small square above it, with a "Wide" too. Tail: a square whose target has no name.
Clips of a second: "Talk" (Wide goes to 1 and back) and "Sniff" (Nose from 0 to 1, in a cubic curve)."""
import base64
import json
import math
import pathlib
import struct

blob, views, accessors = bytearray(), [], []


def view(data):
    while len(blob) % 4:
        blob.append(0)
    views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data)})
    blob.extend(data)
    return len(views) - 1


def accessor(values, shape, bounds=False, kind=5126):
    flat = [x for v in values for x in (v if isinstance(v, (list, tuple)) else [v])]
    out = {"bufferView": view(struct.pack(f"<{len(flat)}{'f' if kind == 5126 else 'H'}", *flat)), "componentType": kind, "count": len(values), "type": shape}
    if bounds:
        rows = values if shape != "SCALAR" else [[v] for v in values]
        out |= {"min": [min(r[i] for r in rows) for i in range(len(rows[0]))], "max": [max(r[i] for r in rows) for i in range(len(rows[0]))]}
    accessors.append(out)
    return len(accessors) - 1


def sparse(values, bounds=False):
    """Only those that aren't zero."""
    at = [i for i, v in enumerate(values) if any(v)]
    out = {"componentType": 5126, "count": len(values), "type": "VEC3",
           "sparse": {"count": len(at), "indices": {"bufferView": view(struct.pack(f"<{len(at)}H", *at)), "componentType": 5123},
                      "values": {"bufferView": view(struct.pack(f"<{len(at) * 3}f", *[x for i in at for x in values[i]]))}}}
    if bounds:
        out |= {"min": [min(v[i] for v in values) for i in range(3)], "max": [max(v[i] for v in values) for i in range(3)]}
    accessors.append(out)
    return len(accessors) - 1


def grid(n, half):
    points = [(half * (2 * i / (n - 1) - 1), half * (1 - 2 * j / (n - 1)), 0.0) for j in range(n) for i in range(n)]
    uv = [(i / (n - 1), j / (n - 1)) for j in range(n) for i in range(n)]
    faces = []
    for j in range(n - 1):
        for i in range(n - 1):
            a = j * n + i
            faces += [a, a + n, a + 1, a + 1, a + n, a + n + 1]
    return points, uv, faces


def nose(x, y):
    return 0.8 * math.cos(min(math.hypot(x, y) / 0.7, 1.0) * math.pi / 2) ** 2


def primitive(points, uv, faces, targets):
    return {"attributes": {"POSITION": accessor(points, "VEC3", True), "NORMAL": accessor([(0, 0, 1)] * len(points), "VEC3"), "TEXCOORD_0": accessor(uv, "VEC2")},
            "indices": accessor(faces, "SCALAR", kind=5123), "material": 0, "targets": targets}


points, uv, faces = grid(9, 1.0)
wide = [(0.5 * x, 0.0, 0.0) for x, _, _ in points]
ahead = [(0.0, 0.0, nose(x, y) if math.hypot(x, y) < 0.69 else 0.0) for x, y, _ in points]
turned = []
for (x, y, _), (_, _, z) in zip(points, ahead):
    e = 1e-3
    dx, dy = (nose(x + e, y) - nose(x - e, y)) / (2 * e), (nose(x, y + e) - nose(x, y - e)) / (2 * e)
    size = math.sqrt(dx * dx + dy * dy + 1)
    turned.append((-dx / size, -dy / size, 1 / size - 1) if z > 0 else (0.0, 0.0, 0.0))
face = primitive(points, uv, faces, [{"POSITION": accessor(wide, "VEC3", True)}, {"POSITION": sparse(ahead, True), "NORMAL": sparse(turned)}])
small, suv, sfaces = grid(2, 0.2)
lid = primitive(small, suv, sfaces, [{"POSITION": accessor([(x, 0.0, 0.0) for x, _, _ in small], "VEC3", True)}])
tail = primitive(small, suv, sfaces, [{"POSITION": accessor([(0.0, 0.0, 1.0)] * 4, "VEC3", True)}])
talk = {"input": accessor([0.0, 0.5, 1.0], "SCALAR", True), "output": accessor([0.0, 0.25, 1.0, 0.25, 0.0, 0.25], "SCALAR"), "interpolation": "LINEAR"}
# Cubic: for each key the ways in, the values and the ways out, of both targets.
sniff = {"input": accessor([0.0, 1.0], "SCALAR", True), "output": accessor([0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0], "SCALAR"), "interpolation": "CUBICSPLINE"}
model = {
    "asset": {"version": "2.0", "generator": "make_face.py"}, "scene": 0, "scenes": [{"nodes": [0]}],
    "nodes": [{"name": "Face", "mesh": 0, "children": [1, 2]}, {"name": "Lid", "mesh": 1, "translation": [0, 1.3, 0]}, {"name": "Tail", "mesh": 2, "translation": [0, -1.3, 0]}],
    "meshes": [{"name": "Face", "primitives": [face], "weights": [0.0, 0.25], "extras": {"targetNames": ["Wide", "Nose"]}},
               {"name": "Lid", "primitives": [lid], "extras": {"targetNames": ["Wide"]}}, {"name": "Tail", "primitives": [tail]}],
    "materials": [{"name": "Skin", "pbrMetallicRoughness": {"baseColorFactor": [0.8, 0.45, 0.3, 1], "metallicFactor": 0, "roughnessFactor": 0.7}}],
    "animations": [{"name": "Talk", "samplers": [talk], "channels": [{"sampler": 0, "target": {"node": 0, "path": "weights"}}]},
                   {"name": "Sniff", "samplers": [sniff], "channels": [{"sampler": 0, "target": {"node": 0, "path": "weights"}}]}],
    "accessors": accessors, "bufferViews": views,
}
model["buffers"] = [{"byteLength": len(blob), "uri": "data:application/octet-stream;base64," + base64.b64encode(bytes(blob)).decode()}]
(pathlib.Path(__file__).parent / "project/Assets/Models/face.gltf").write_text(json.dumps(model, separators=(",", ":")) + "\n")
