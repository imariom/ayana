#!/usr/bin/env python3
"""Writes the Countryside sample (TODO 4.21, D-296): The Lost Gate's terrain with a forest painted onto it, a meadow, and
a road with its fences, all placed by rules. The forest is a Scatter painted in a few blobs: pines and maples where the
ground is gentle and low, boulders on the steep parts. The meadow is a Scatter of grass and flowers everywhere else it's
gentle. The road is a Road through five points, laid on the ground, with fences along both sides. A camera circles.

    python tools/samples/gen_countryside.py

Writes samples/Countryside/: Scenes/Main.scene and Scripts/orbit.lua, and copies the models it uses from
samples/LostGate. What the rules place isn't in the file: the editor places it when it opens the scene, and a game when
it starts. Run it again after changing something here; the output is the same every time.
"""

import hashlib
import math
import os
import shutil

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_COUNTRYSIDE_OUT") or os.path.join(ROOT, "samples", "Countryside")
MODELS = os.path.join(ROOT, "samples", "LostGate", "Assets", "Models")
USED = ["terrain", "pine_tall", "pine_medium", "tree_maple_orange", "boulder_medium", "grass_clump", "flowers_daisy"]

SIZE, CELL = 60.0, 2.0


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("countryside",) + parts).encode()).hexdigest()


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def model(name: str) -> str:
    path = f"Models/{name}.glb"
    return f'@{guid("asset", path)} "{path}"'


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1)) -> str:
    return "\n".join([f"entity {guid(name)} {{", f'  EntityInfo {{ name "{name}" }}',
                      f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"])


def look(d):
    """The rotation that turns -Z (where a camera looks) to `d`, staying upright: a turn about Y, then a tilt."""
    yaw = math.atan2(-d[0], -d[2])
    pitch = math.atan2(d[1], math.hypot(d[0], d[2]))
    cy, sy, cp, sp = math.cos(yaw / 2), math.sin(yaw / 2), math.cos(pitch / 2), math.sin(pitch / 2)
    return (cy * sp, sy * cp, -sy * sp, cy * cp)  # yaw(Y) * pitch(X)


def rule(name, what, density, spacing, min_slope=0, max_slope=30, max_height=1000, scale=(0.8, 1.2), align=False, sink=0.0) -> str:
    return (f'{{ name "{name}" model {model(what)} density {num(density)} spacing {num(spacing)} minSlope {num(min_slope)} '
            f'maxSlope {num(max_slope)} maxHeight {num(max_height)} scale {vec(*scale)} alignToSlope {"true" if align else "false"} sink {num(sink)} }}')


def painted() -> str:
    """The forest's cells: a few blobs, one where the road bends."""
    n = int(SIZE / CELL)
    blobs = [(-14, -10, 11), (12, 8, 9), (-4, 16, 7), (16, -16, 6)]
    cells = []
    for z in range(n):
        for x in range(n):
            px, pz = -SIZE / 2 + (x + 0.5) * CELL, -SIZE / 2 + (z + 0.5) * CELL
            cells.append(1 if any((px - bx) ** 2 + (pz - bz) ** 2 < r * r for bx, bz, r in blobs) else 0)
    return "[ " + " ".join(str(c) for c in cells) + " ]"


def scene() -> str:
    a = math.radians(-50)
    sun = (math.sin(a / 2) * 0.9, math.sin(a / 2) * 0.35, 0.0, math.cos(a / 2))
    n = math.sqrt(sum(c * c for c in sun))
    sun = tuple(c / n for c in sun)
    forest = (f"  Scatter {{ size ({num(SIZE)} {num(SIZE)}) seed 7 paintedOnly true cell {num(CELL)} painted {painted()} rules [ "
              + rule("Pine", "pine_tall", 0.05, 2.6, max_slope=22, max_height=4.0)
              + " " + rule("Small Pine", "pine_medium", 0.05, 2.0, max_slope=25, max_height=5.0)
              + " " + rule("Maple", "tree_maple_orange", 0.03, 3.0, max_slope=15, max_height=2.0)
              + " " + rule("Boulder", "boulder_medium", 0.08, 1.5, min_slope=18, max_slope=70, scale=(0.6, 1.4), align=True, sink=0.15)
              + " ] }")
    meadow = ("  Scatter { size (" + num(SIZE) + " " + num(SIZE) + ") seed 3 rules [ "
              + rule("Grass", "grass_clump", 0.35, 0.9, max_slope=30, scale=(0.7, 1.3), align=True)
              + " " + rule("Daisies", "flowers_daisy", 0.06, 1.2, max_slope=20, max_height=3.0, align=True)
              + " ] }")
    road = ("  Road { points [ (-30 0 4) (-12 0 -2) (0 0 6) (14 0 -4) (30 0 2) ] width 3 thickness 0.12 color (0.48 0.42 0.34) "
            "step 1 fences true fenceSpacing 2.5 fenceOffset 0.5 fenceHeight 0.9 fenceColor (0.42 0.3 0.18) }")
    things = [
        entity("Terrain", f'  MeshRenderer {{ model {model("terrain")} material {{ baseColor (1 1 1) }} }}', "  Collider3D { shape Mesh friction 0.8 }"),
        entity("Sun", "  Light { color (1 0.94 0.84) intensity 3 shadowDistance 70 }", rot=sun),
        entity("Sky", "  Environment3D { skyTop (0.3 0.5 0.85) skyHorizon (0.8 0.85 0.9) fogColor (0.75 0.8 0.86) fogDensity 0.006 fogStart 40 }"),
        entity("Forest", forest),
        entity("Meadow", meadow),
        entity("Road", road),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 50 farPlane 300 }",
               f'  Scripts {{ entries [ {{ id {guid("script", "Camera")} language Lua path @{guid("asset", "Scripts/orbit.lua")} "Scripts/orbit.lua" '
               'className "" enabled true properties [ ] } ] }', pos=(-36, 24, -36), rot=look((36, -24, 36))),  # at the middle
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_countryside.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


ORBIT = """-- Circles the countryside slowly, looking at its middle (Countryside, D-296).
local t = 0
function on_update(self, dt)
    t = t + dt * 0.05
    self.position = vec(math.cos(t) * 42, 24, math.sin(t) * 42)
    self:look_at(vec(0, 0, 0))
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
    write("Assets/Scripts/orbit.lua", ORBIT)
    meta("Scripts/orbit.lua")
    os.makedirs(os.path.join(OUT, "Assets", "Models"), exist_ok=True)
    for name in USED:
        shutil.copyfile(os.path.join(MODELS, name + ".glb"), os.path.join(OUT, "Assets", "Models", name + ".glb"))
        meta(f"Models/{name}.glb")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Countryside\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
