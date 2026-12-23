#!/usr/bin/env python3
"""Writes the Sandfall sample (TODO 4.23, D-298): a world of 1024 x 1024 cells where everything is sand, water, fire,
wood or stone and behaves like it. Sand pours from three spouts and piles on the hills; water runs into the lake; the
trees catch fire one by one and burn away into smoke; crates fall from the sky and break the ground they hit.

    python tools/samples/gen_sandfall.py

Writes samples/Sandfall/: Scenes/Main.scene, Scripts/weather.lua, and Sprites/crate.png (drawn here). Run it again
after changing something here; the output is the same every time.
"""

import hashlib
import os
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_SANDFALL_OUT") or os.path.join(ROOT, "samples", "Sandfall")


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("sandfall",) + parts).encode()).hexdigest()


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def png(width: int, height: int, pixel) -> bytes:
    rows = b"".join(b"\x00" + bytes(c for x in range(width) for c in pixel(x, y)) for y in range(height))
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def crate(x, y):
    edge = x in (0, 1, 14, 15) or y in (0, 1, 14, 15)
    brace = abs(x - y) <= 1 or abs(x + y - 15) <= 1
    if edge:
        return (92, 60, 32, 255)
    return (150, 104, 58, 255) if brace else (176, 128, 74, 255)


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1)) -> str:
    return "\n".join([f"entity {guid(name)} {{", f'  EntityInfo {{ name "{name}" }}',
                      f"  Transform {{ position {vec(*pos)} rotation (0 0 0 1) scale {vec(*scale)} }}", *components, "}"])


def scene() -> str:
    things = [
        entity("Camera", "  CameraComponent { mode Orthographic2D viewHeight 66 pixelsPerUnit 16 pixelPerfect false }", pos=(32, 31, 10)),
        entity("World", "  PixelWorld { width 1024 height 1024 cellSize 0.0625 terrain Hills seed 4 breakSpeed 8 fireSpread 0.07 }",
               f'  Scripts {{ entries [ {{ id {guid("script", "World")} language Lua path @{guid("asset", "Scripts/weather.lua")} "Scripts/weather.lua" '
               'className "" enabled true properties [ ] } ] }'),
    ]
    for i, x in enumerate((8, 19, 27, 38, 46, 57)):
        things.append(entity(f"Crate {i}", f'  SpriteRenderer {{ texture @{guid("asset", "Sprites/crate.png")} "Sprites/crate.png" pixelsPerUnit 8 order 5 }}',
                             "  Collider2D { shape Box size (2 2) }", "  RigidBody2D { type Dynamic }", pos=(x, 50 + (i % 3) * 5, 0)))
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_sandfall.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


WEATHER = """-- Weather over the pixel world (Sandfall, D-298): sand pours from three spouts, water runs into the lake, and every few
-- seconds a tree catches fire. Cells are painted with paint_cells and read with pixel_at, in world units.
local t, lit = 0, 0
local trees = nil

-- The wood in the world, found once: a point on each tree, from the left.
local function findTrees(world)
    local found, last = {}, -10
    for x = 1, 63, 0.5 do
        for y = 40, 10, -0.5 do
            if world:pixel_at(vec(x, y, 0)) == "wood" then
                if x - last > 3 then table.insert(found, vec(x, y, 0)) end
                last = x
                break
            end
        end
    end
    return found
end

local pour = 0

function on_update(self, dt)
    t = t + dt
    if not trees or #trees == 0 then trees = findTrees(self) end
    -- The spouts pour at the world's own pace, 60 times a second, however fast the frames come.
    pour = pour + dt
    while pour >= 1 / 60 do
        pour = pour - 1 / 60
        for i, x in ipairs({ 10, 24, 52 }) do
            self:paint_cells(vec(x + math.sin(t * 1.7 + i) * 2, 62, 0), 0.15, "sand")
        end
        if t % 8 < 4 then self:paint_cells(vec(40 + math.sin(t) * 3, 60, 0), 0.25, "water") end
    end
    if lit < #trees and t > 3 + lit * 5 then
        lit = lit + 1
        self:paint_cells(trees[lit], 0.6, "fire")
    end
end
"""


def write(path: str, data) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "wb") as fh:
        fh.write(data if isinstance(data, bytes) else data.encode("utf-8"))


def meta(path: str) -> None:
    write("Assets/" + path + ".meta", f"ayana-meta 1\nguid {guid('asset', path)}\n")


def main() -> None:
    write("Assets/Scenes/Main.scene", scene())
    meta("Scenes/Main.scene")
    write("Assets/Scripts/weather.lua", WEATHER)
    meta("Scripts/weather.lua")
    write("Assets/Sprites/crate.png", png(16, 16, crate))
    meta("Sprites/crate.png")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Sandfall\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
