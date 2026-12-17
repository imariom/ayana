"""Reading and writing the little of glTF that this sample needs: triangles with a normal and a color each, by material."""

from __future__ import annotations

import json
import struct
from dataclasses import dataclass, field

import numpy as np

# What the Polyland pack's materials are (its README).
MATERIALS = {
    "PL_Surface": {"pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": 0.85}},
    "PL_Foliage_DoubleSided": {"pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": 0.9}, "doubleSided": True},
    "PL_Glow": {"pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": 0.5}, "emissiveFactor": [1.0, 0.62, 0.22],
                "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 6.0}}},
    "PL_Water": {"pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": 0.2}},
    "LG_Star": {"pbrMetallicRoughness": {"metallicFactor": 0.2, "roughnessFactor": 0.35}, "emissiveFactor": [1.0, 0.7, 0.2],
                "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 2.2}}},
    "LG_Portal": {"pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": 1.0}, "emissiveFactor": [0.25, 0.7, 1.0],
                  "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 1.6}}, "alphaMode": "BLEND", "doubleSided": True},
}


@dataclass
class Triangles:
    """One material's: three corners each, not shared."""
    material: str
    position: np.ndarray  # (n, 3, 3)
    normal: np.ndarray    # (n, 3, 3)
    color: np.ndarray     # (n, 3, 4), linear

    def pick(self, keep: np.ndarray) -> "Triangles":
        return Triangles(self.material, self.position[keep], self.normal[keep], self.color[keep])

    def moved(self, matrix: np.ndarray) -> "Triangles":
        turn = matrix[:3, :3]
        n = self.normal @ np.linalg.inv(turn)
        n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-9)
        return Triangles(self.material, self.position @ turn.T + matrix[:3, 3], n, self.color)


@dataclass
class Node:
    name: str
    triangles: list[Triangles]
    at: tuple = (0.0, 0.0, 0.0)
    mesh: str = ""
    matrix: np.ndarray = field(default_factory=lambda: np.eye(4))


def flat(material: str, position, color) -> Triangles:
    """Triangles with their own normals. `color`: one for each, RGB or RGBA."""
    p = np.asarray(position, dtype=np.float64).reshape(-1, 3, 3)
    n = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
    c = np.asarray(color, dtype=np.float64)
    if c.ndim == 2:
        c = np.repeat(c[:, None, :], 3, axis=1)
    if c.shape[-1] == 3:
        c = np.concatenate([c, np.ones(c.shape[:-1] + (1,))], axis=-1)
    return Triangles(material, p, np.repeat(n[:, None, :], 3, axis=1), c)


def read(path: str) -> list[Node]:
    """The nodes that have a mesh, each with its place in the world."""
    with open(path, "rb") as f:
        data = f.read()
    size = struct.unpack_from("<I", data, 12)[0]
    doc = json.loads(data[20:20 + size])
    blob = data[20 + size + 8:]
    kinds = {5126: np.float32, 5125: np.uint32, 5123: np.uint16, 5121: np.uint8}
    widths = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}

    def accessor(i: int) -> np.ndarray:
        a = doc["accessors"][i]
        view = doc["bufferViews"][a["bufferView"]]
        kind, width = kinds[a["componentType"]], widths[a["type"]]
        step = view.get("byteStride", width * np.dtype(kind).itemsize)
        at = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        raw = np.frombuffer(blob, np.uint8, count=step * (a["count"] - 1) + width * np.dtype(kind).itemsize, offset=at)
        rows = np.lib.stride_tricks.as_strided(raw, (a["count"], width * np.dtype(kind).itemsize), (step, 1))
        out = np.ascontiguousarray(rows).view(kind).reshape(a["count"], width)
        if a.get("normalized"):
            out = out / np.iinfo(kind).max
        return out

    meshes = {}

    def triangles(i: int) -> list[Triangles]:
        if i not in meshes:
            meshes[i] = []
            for p in doc["meshes"][i]["primitives"]:
                at = accessor(p["indices"])[:, 0].reshape(-1, 3).astype(np.int64)
                a = p["attributes"]
                color = accessor(a["COLOR_0"]).astype(np.float64)
                if color.shape[1] == 3:
                    color = np.concatenate([color, np.ones((len(color), 1))], axis=1)
                meshes[i].append(Triangles(doc["materials"][p["material"]]["name"].split(".")[0], accessor(a["POSITION"])[at].astype(np.float64),
                                           accessor(a["NORMAL"])[at].astype(np.float64), color[at]))
        return meshes[i]

    out = []

    def walk(i: int, parent: np.ndarray) -> None:
        n = doc["nodes"][i]
        m = np.eye(4)
        if "matrix" in n:
            m = np.array(n["matrix"], dtype=np.float64).reshape(4, 4).T
        else:
            x, y, z, w = n.get("rotation", (0, 0, 0, 1))
            m[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                                  [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                                  [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * np.array(n.get("scale", (1, 1, 1)))
            m[:3, 3] = n.get("translation", (0, 0, 0))
        m = parent @ m
        if "mesh" in n:
            out.append(Node(n.get("name", ""), triangles(n["mesh"]), tuple(m[:3, 3]), doc["meshes"][n["mesh"]]["name"], m))
        for child in n.get("children", []):
            walk(child, m)

    for i in doc["scenes"][doc.get("scene", 0)]["nodes"]:
        walk(i, np.eye(4))
    return out


def write(nodes: list[Node]) -> bytes:
    """A .glb with these nodes, their vertices shared where they're the same. Colors take 8 bits for each part."""
    names = []
    views, accessors, meshes, out_nodes, blob = [], [], [], [], bytearray()

    def add(array: np.ndarray, kind: int, shape: str, target: int, **more) -> int:
        while len(blob) % 4:
            blob.append(0)
        views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": array.nbytes, "target": target})
        blob.extend(array.tobytes())
        accessors.append({"bufferView": len(views) - 1, "componentType": kind, "count": len(array), "type": shape, **more})
        return len(accessors) - 1

    for node in nodes:
        primitives = []
        for t in node.triangles:
            if len(t.position) == 0:
                continue
            if t.material not in names:
                names.append(t.material)
            rows = np.concatenate([np.round(t.position.reshape(-1, 3), 5), np.round(t.normal.reshape(-1, 3), 3), np.round(np.clip(t.color, 0, 1).reshape(-1, 4) * 65535)], axis=1)
            unique, index = np.unique(rows, axis=0, return_inverse=True)
            p = unique[:, :3].astype("<f4")
            index = index.reshape(-1)
            small = len(unique) < 65535
            primitives.append({
                "attributes": {
                    "POSITION": add(p, 5126, "VEC3", 34962, min=p.min(axis=0).tolist(), max=p.max(axis=0).tolist()),
                    "NORMAL": add(unique[:, 3:6].astype("<f4"), 5126, "VEC3", 34962),
                    "COLOR_0": add(unique[:, 6:].astype("<u2"), 5123, "VEC4", 34962, normalized=True)},
                "indices": add(index.astype("<u2" if small else "<u4"), 5123 if small else 5125, "SCALAR", 34963),
                "material": names.index(t.material)})
        meshes.append({"name": node.name, "primitives": primitives})
        out_nodes.append({"name": node.name, "mesh": len(meshes) - 1, "translation": [round(float(v), 5) for v in node.at]})
    while len(blob) % 4:
        blob.append(0)
    doc = {"asset": {"version": "2.0", "generator": "Ayana lostgate-assets"}, "scene": 0, "scenes": [{"nodes": list(range(len(out_nodes)))}],
           "nodes": out_nodes, "meshes": meshes, "materials": [{"name": n, **MATERIALS[n]} for n in names],
           "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(blob)}]}
    if any("extensions" in MATERIALS[n] for n in names):
        doc["extensionsUsed"] = ["KHR_materials_emissive_strength"]
    text = json.dumps(doc, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    return (struct.pack("<4sIIII", b"glTF", 2, 28 + len(text) + len(blob), len(text), 0x4E4F534A) + text +
            struct.pack("<II", len(blob), 0x004E4942) + bytes(blob))


def pieces(t: Triangles) -> np.ndarray:
    """For each triangle, the number of the connected piece that it's part of."""
    keys = np.round(t.position.reshape(-1, 3), 4)
    _, place = np.unique(keys, axis=0, return_inverse=True)
    place = place.reshape(-1, 3)
    label = np.arange(place.max() + 1)
    while True:
        low = label[place].min(axis=1)
        new = label.copy()
        for k in range(3):
            np.minimum.at(new, place[:, k], low)
        new = new[new]
        if np.array_equal(new, label):
            break
        label = new
    return np.unique(label[place[:, 0]], return_inverse=True)[1]
