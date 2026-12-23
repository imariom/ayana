#!/usr/bin/env python3
"""Writes the Boulders sample (TODO 4.14, D-289): a valley of 900 rocks, each of 1.3 million triangles (1.2 billion in
all), drawn as virtualized geometry while a camera glides low between them, past 16 standing stones: a model of the
project's own, imported as Virtual (TODO 5.11, D-362).

    python tools/samples/gen_boulders.py

Writes samples/Boulders/: Scenes/Main.scene (the ground, the rocks, the stones, the sun, the sky, and the camera),
Scripts/glide.lua, and Models/: stone.glb with its pictures stone.png and stone_bumps.png. Run it again after changing something here; the output is the same every time.
"""

import hashlib
import json
import math
import os
import random
import struct

from gen_atrium import png

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_BOULDERS_OUT") or os.path.join(ROOT, "samples", "Boulders")
SIDE = 30       # rocks along each side
SPACING = 7.0   # between them
SIZE = SIDE * SPACING


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("boulders",) + parts).encode()).hexdigest()


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1)) -> str:
    return "\n".join([f"entity {guid(name)} {{", f'  EntityInfo {{ name "{name}" }}',
                      f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"])


def turn(axis, degrees):
    a = math.radians(degrees) / 2
    n = math.sqrt(sum(c * c for c in axis))
    return tuple(c / n * math.sin(a) for c in axis) + (math.cos(a),)


def scene() -> str:
    rng = random.Random(14)
    sun = turn((1, 0.3, 0), -40)
    things = [
        entity("Ground", f"  MeshRenderer {{ mesh Cube material {{ baseColor {vec(0.42, 0.36, 0.27)} roughness 1 }} }}",
               pos=(0, -0.5, 0), scale=(SIZE + 40, 1, SIZE + 40)),
        entity("Sun", "  Light { color (1 0.92 0.8) intensity 3.2 shadowDistance 90 }", rot=sun),
        entity("Sky", "  Environment3D { skyTop (0.25 0.42 0.7) skyHorizon (0.82 0.78 0.7) fogColor (0.78 0.74 0.66) fogDensity 0.006 fogStart 60 }"),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 55 farPlane 500 }",
               '  Scripts { entries [ { id 626f756c646572730000000000000001 language Lua path @' + guid("asset", "Scripts/glide.lua") +
               ' "Scripts/glide.lua" className "" enabled true properties [ ] } ] }', pos=(0, 4, 0)),
    ]
    for x in range(SIDE):
        for z in range(SIDE):
            px = (x - SIDE / 2 + 0.5) * SPACING + rng.uniform(-2.2, 2.2)
            pz = (z - SIDE / 2 + 0.5) * SPACING + rng.uniform(-2.2, 2.2)
            if abs(px) < 4 and abs(pz) < 4:  # room for the camera to start
                px += 6
            s = rng.uniform(0.8, 2.6)
            grey = rng.uniform(0.38, 0.55)
            color = (grey + rng.uniform(0, 0.06), grey, grey - rng.uniform(0, 0.05))
            rot = turn((rng.uniform(-1, 1), 1, rng.uniform(-1, 1)), rng.uniform(0, 360))
            things.append(entity(f"Rock {x} {z}", f"  MeshRenderer {{ mesh Rock material {{ baseColor {vec(*color)} roughness 0.95 }} }}",
                                 pos=(px, s * 0.45, pz), rot=rot, scale=(s * rng.uniform(0.9, 1.3), s * rng.uniform(0.6, 0.9), s)))
    for i in range(STONES):  # beside the camera's way, by turns on either side
        t = (i + 0.5) / STONES * 2 * math.pi
        x, z = math.cos(t) * 60, math.sin(t * 2) * 30
        dx, dz = -math.sin(t) * 60, math.cos(t * 2) * 60
        n, side = math.hypot(dx, dz), 4.2 if i % 2 else -4.2
        s = rng.uniform(1.6, 2.4)
        things.append(entity(f"Stone {i}", '  MeshRenderer { model "Models/stone.glb" }', pos=(x + dz / n * side, -0.3, z - dx / n * side),
                             rot=turn((rng.uniform(-0.06, 0.06), 1, rng.uniform(-0.06, 0.06)), rng.uniform(0, 360)), scale=(s, s * rng.uniform(1.0, 1.3), s)))
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_boulders.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


GLIDE = """-- Glides low through the valley in a wide loop (Boulders, D-289): rocks pass close by, in full detail, and far ones
-- stand on the horizon in a few clusters each.
local t = 0
function on_update(self, dt)
    t = t + dt * 0.04
    local r = 60
    local x, z = math.cos(t) * r, math.sin(t * 2) * r * 0.5
    local nx, nz = math.cos(t + 0.1) * r, math.sin((t + 0.1) * 2) * r * 0.5
    self.position = vec(x, 3.5, z)
    self:look_at(vec(nx, 2.5, nz))
end
"""


STONES = 16
AROUND, UP = 128, 170  # 43,000 triangles, as a larger file doesn't belong in a repository. A scan has millions
PICTURE = 256


def loop(seed: int, cells: int):
    """Smooth noise from 0 to 1 that repeats every 1, both ways."""
    rng = random.Random(seed)
    grid = [[rng.random() for _ in range(cells)] for _ in range(cells)]

    def at(u, v):
        x, y = u % 1 * cells, v % 1 * cells
        i, j = int(x), int(y)
        a, b = x - i, y - j
        a, b = a * a * (3 - 2 * a), b * b * (3 - 2 * b)
        p, q, k, m = i % cells, (i + 1) % cells, j % cells, (j + 1) % cells
        return (grid[k][p] * (1 - a) + grid[k][q] * a) * (1 - b) + (grid[m][p] * (1 - a) + grid[m][q] * a) * b
    return at


def stone() -> bytes:
    """A standing stone, as a .glb: a weathered slab 2 units high, with four bands cut around it."""
    lumps, grit = loop(3, 6), loop(4, 40)

    def place(i, j):
        u, v = i / AROUND, j / UP
        c, s = math.cos(u * 2 * math.pi), math.sin(u * 2 * math.pi)
        r = (abs(c) ** 3 + abs(s / 0.55) ** 3) ** (-1 / 3) * 0.42 * (1 - 0.35 * v)  # a slab with round corners, narrower at the top
        r *= math.sqrt(max(0.0, 1 - max(0.0, (v - 0.85) / 0.15) ** 2))  # which is rounded off
        cut = sum(math.exp(-(((v - band) / 0.008) ** 2)) for band in (0.2, 0.235, 0.7, 0.735))
        r *= 1 + 0.22 * (lumps(u, v * 0.99) - 0.5) + 0.05 * (grit(u, v * 0.99) - 0.5) - 0.05 * cut
        return (c * r, v * 2, -s * r)

    def between(a, b):
        return tuple(y - x for x, y in zip(a, b))

    positions, normals, uvs, indices = [], [], [], []
    for j in range(UP + 1):
        for i in range(AROUND + 1):
            a, b = between(place(i - 1, j), place(i + 1, j)), between(place(i, max(j - 1, 0)), place(i, min(j + 1, UP)))
            n = (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
            size = math.sqrt(sum(c * c for c in n))
            positions.append(place(i % AROUND, j))
            normals.append(tuple(c / size for c in n) if j < UP else (0.0, 1.0, 0.0))
            uvs.append((i / AROUND * 2, 2 - j / UP * 2))
            if i < AROUND and j < UP:
                k = j * (AROUND + 1) + i
                indices += [k, k + 1, k + AROUND + 1]
                if j + 1 < UP:
                    indices += [k + 1, k + AROUND + 2, k + AROUND + 1]

    # In steps that a float holds exactly, so that every computer writes the same file.
    def floats(rows, steps):
        return b"".join(struct.pack("<f", round(c * steps) / steps) for row in rows for c in row)
    parts = [floats(positions, 65536), floats(normals, 16384), floats(uvs, 65536), struct.pack(f"<{len(indices)}H", *indices)]
    data, views = b"", []
    for p in parts:
        views.append({"buffer": 0, "byteOffset": len(data), "byteLength": len(p)})
        data += p + b"\0" * (-len(p) % 4)
    box = [[round(f(p[k] for p in positions) * 65536) / 65536 for k in range(3)] for f in (min, max)]
    count = len(positions)
    says = json.dumps({
        "asset": {"version": "2.0"}, "scenes": [{"nodes": [0]}], "nodes": [{"name": "Stone", "mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3, "material": 0}]}],
        "materials": [{"name": "Stone", "normalTexture": {"index": 1},
                       "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0, "roughnessFactor": 0.92}}],
        "textures": [{"source": 0}, {"source": 1}], "images": [{"uri": "stone.png"}, {"uri": "stone_bumps.png"}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": count, "type": "VEC3", "min": box[0], "max": box[1]},
                      {"bufferView": 1, "componentType": 5126, "count": count, "type": "VEC3"},
                      {"bufferView": 2, "componentType": 5126, "count": count, "type": "VEC2"},
                      {"bufferView": 3, "componentType": 5123, "count": len(indices), "type": "SCALAR"}],
        "bufferViews": views, "buffers": [{"byteLength": len(data)}]}, separators=(",", ":")).encode()
    says += b" " * (-len(says) % 4)
    return (struct.pack("<4sII", b"glTF", 2, 28 + len(says) + len(data)) + struct.pack("<I4s", len(says), b"JSON") + says
            + struct.pack("<I4s", len(data), b"BIN\0") + data)


def pictures() -> tuple:
    """Gray stone with patches of lichen, and a normal map of its pits."""
    n = PICTURE
    coarse, fine, grain = loop(20, 6), loop(21, 22), loop(22, 90)
    height = [[0.5 * coarse(x / n, y / n) + 0.3 * fine(x / n, y / n) + 0.2 * grain(x / n, y / n) for x in range(n)] for y in range(n)]
    color, bumps = bytearray(), bytearray()
    for y in range(n):
        for x in range(n):
            h = height[y][x]
            lichen = max(0.0, min(1.0, (h - 0.56) * 9))
            shade = 0.62 + 0.6 * h
            for bare, grown in ((205, 178), (198, 174), (186, 118)):
                color.append(int(min(255, (bare * (1 - lichen) + grown * lichen) * shade)))
            color.append(255)
            dx, dy = height[y][(x + 1) % n] - height[y][x - 1], height[(y + 1) % n][x] - height[y - 1][x]
            nx, ny = -dx * 5, dy * 5  # green is up the picture
            size = math.sqrt(nx * nx + ny * ny + 1)
            bumps += bytes([round((nx / size * 0.5 + 0.5) * 255), round((ny / size * 0.5 + 0.5) * 255), round((0.5 / size + 0.5) * 255), 255])
    return png(n, n, bytes(color)), png(n, n, bytes(bumps))


def write(path: str, what) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "wb") as fh:
        fh.write(what if isinstance(what, bytes) else what.encode())


def meta(path: str, settings: str = "") -> None:
    write("Assets/" + path + ".meta", f"ayana-meta 1\nguid {guid('asset', path)}\n{settings}")


def main() -> None:
    write("Assets/Scenes/Main.scene", scene())
    meta("Scenes/Main.scene")
    write("Assets/Scripts/glide.lua", GLIDE)
    meta("Scripts/glide.lua")
    write("Assets/Models/stone.glb", stone())
    meta("Models/stone.glb", "model.virtual on\n")
    color, bumps = pictures()
    for name, picture in (("Models/stone.png", color), ("Models/stone_bumps.png", bumps)):
        write("Assets/" + name, picture)
        meta(name)
    write("project.ayana", "# Ayana project settings (key = value)\nname = Boulders\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
