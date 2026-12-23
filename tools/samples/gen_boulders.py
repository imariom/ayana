#!/usr/bin/env python3
"""Writes the Boulders sample (TODO 4.14, D-289): a valley of 900 rocks, each of 1.3 million triangles (1.2 billion in
all), drawn as virtualized geometry while a camera glides low between them.

    python tools/samples/gen_boulders.py

Writes samples/Boulders/: Scenes/Main.scene (the ground, the rocks, the sun, the sky, and the camera) and
Scripts/glide.lua. Run it again after changing something here; the output is the same every time.
"""

import hashlib
import math
import os
import random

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


def write(path: str, text: str) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)


def meta(path: str) -> None:
    write("Assets/" + path + ".meta", f"ayana-meta 1\nguid {guid('asset', path)}\n")


def main() -> None:
    write("Assets/Scenes/Main.scene", scene())
    meta("Scenes/Main.scene")
    write("Assets/Scripts/glide.lua", GLIDE)
    meta("Scripts/glide.lua")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Boulders\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
