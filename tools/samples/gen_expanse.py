#!/usr/bin/env python3
"""Writes the Expanse sample (TODO 4.13, D-288): a world of 10 x 10 cells that streams in around a flying camera.

    python tools/samples/gen_expanse.py

Writes samples/Expanse/: Scenes/Main.scene (the World Streamer, a camera that flies a loop over the whole world, the
sun and the sky) and World/cell_X_Z.scene for X and Z from 0 to 9: ground of its own color, trees, rocks, and a marker
that turns (Rotator), whose turn is kept while its cell is away. Run it again after changing something here; the output
is the same every time.
"""

import hashlib
import math
import os
import random

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_EXPANSE_OUT") or os.path.join(ROOT, "samples", "Expanse")
CELL = 32.0
COUNT = 10


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("expanse",) + parts).encode()).hexdigest()


def num(v) -> str:
    if isinstance(v, bool):
        return "true" if v else "false"
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def entity(scene: str, name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1)) -> str:
    return "\n".join([f"entity {guid(scene, name)} {{", f'  EntityInfo {{ name "{name}" }}',
                      f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"])


def box(color, roughness=0.9) -> str:
    return f"  MeshRenderer {{ mesh Cube material {{ baseColor {vec(*color)} roughness {num(roughness)} }} }}"


def ball(color) -> str:
    return f"  MeshRenderer {{ mesh Sphere material {{ baseColor {vec(*color)} roughness 0.8 }} }}"


def scene_text(name: str, entities) -> str:
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_expanse.py: change it there.\n"
            f'ayana-scene 2\nname "{name}"\n\n' + "\n\n".join(entities) + "\n")


def cell(x: int, z: int) -> str:
    rng = random.Random(x * 1000 + z)
    name = f"Cell {x}, {z}"
    ox, oz = x * CELL, z * CELL
    # Rolling colors: green meadows to the south-west, autumn to the north-east.
    t = (x + z) / (2 * (COUNT - 1))
    ground = (0.25 + 0.35 * t, 0.42 - 0.12 * t, 0.18 - 0.05 * t)
    things = [entity(name, f"Ground {x} {z}", box(ground, 1.0), pos=(ox + CELL / 2, -0.5, oz + CELL / 2), scale=(CELL, 1, CELL))]
    for i in range(10):
        tx, tz = ox + rng.uniform(2, CELL - 2), oz + rng.uniform(2, CELL - 2)
        h = rng.uniform(3, 7)
        things.append(entity(name, f"Trunk {x} {z} {i}", box((0.32, 0.22, 0.14)), pos=(tx, h / 2, tz), scale=(0.5, h, 0.5)))
        leaf = (0.2 + 0.5 * t + rng.uniform(-0.05, 0.05), 0.45 - 0.15 * t, 0.15)
        things.append(entity(name, f"Crown {x} {z} {i}", ball(leaf), pos=(tx, h + 1.2, tz), scale=(3.2, 3.2, 3.2)))
    for i in range(4):
        s = rng.uniform(1.0, 2.5)
        things.append(entity(name, f"Rock {x} {z} {i}", box((0.45, 0.44, 0.46)),
                             pos=(ox + rng.uniform(2, CELL - 2), s / 2, oz + rng.uniform(2, CELL - 2)), scale=(s, s * 0.7, s * 1.2)))
    # A marker that turns while its cell is in: how far it got is kept when the cell goes and comes back.
    things.append(entity(name, f"Marker {x} {z}", box((0.9, 0.75, 0.2), 0.4), "  Rotator { degreesPerSecond 45 }",
                         pos=(ox + CELL / 2, 2.0, oz + CELL / 2), scale=(1.2, 3.0, 0.3)))
    return scene_text(name, things)


def main_scene() -> str:
    name = "Main"
    a = math.radians(-35)
    sun = (math.sin(a / 2), 0.0, 0.0, math.cos(a / 2))
    return scene_text(name, [
        entity(name, "World", f'  WorldStreamer {{ folder "World" cellSize {num(CELL)} loadDistance 90 unloadDistance 120 farDistance 400 }}'),
        entity(name, "Sun", "  Light { color (1 0.9 0.75) intensity 3 shadowDistance 80 }", rot=sun),
        entity(name, "Sky", "  Environment3D { skyTop (0.2 0.4 0.75) skyHorizon (0.75 0.8 0.85) fogColor (0.7 0.75 0.82) fogDensity 0.003 fogStart 40 }"),
        entity(name, "Camera", "  CameraComponent { mode Perspective fovYDegrees 55 farPlane 400 }",
               '  Scripts { entries [ { id 6578706e730000000000000000000001 language Lua path @' + guid("asset", "Scripts/fly.lua") +
               ' "Scripts/fly.lua" className "" enabled true properties [ ] } ] }', pos=(16, 18, 16)),
    ])


FLY = """-- Flies a slow loop over the whole world (Expanse, D-288), so cells keep coming in ahead and going behind.
local t = 0
function on_update(self, dt)
    t = t + dt * 0.05
    local r = 120
    local x, z = 160 + math.cos(t) * r, 160 + math.sin(t) * r
    local nx, nz = 160 + math.cos(t + 0.35) * r, 160 + math.sin(t + 0.35) * r
    self.position = vec(x, 18, z)
    self:look_at(vec(nx, 6, nz))
end
"""


def write(path: str, text: str) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)


def meta(path: str) -> None:
    write("Assets/" + path + ".meta", f"ayana-meta 1\nguid {guid('asset', path)}\n")


def main() -> None:
    for x in range(COUNT):
        for z in range(COUNT):
            write(f"Assets/World/cell_{x}_{z}.scene", cell(x, z))
            meta(f"World/cell_{x}_{z}.scene")
    write("Assets/Scenes/Main.scene", main_scene())
    meta("Scenes/Main.scene")
    write("Assets/Scripts/fly.lua", FLY)
    meta("Scripts/fly.lua")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Expanse\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
