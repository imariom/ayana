#!/usr/bin/env python3
"""Writes the Breeze sample (TODO 4.20, D-295): the explorer from The Lost Gate with 20,000 strands of long hair, on the
tour that Stroll's explorer takes (motion matching, D-291) in a breeze. The hair is on an object that follows its Head
joint, so it moves with the head; the wind blows it; the sun lights it along its strands.

    python tools/samples/gen_breeze.py

Writes samples/Breeze/: Scenes/Main.scene, Scripts/steer.lua and Scripts/follow.lua (those of Stroll), and copies
Models/explorer.glb from samples/LostGate. Run it again after changing something here; the output is the same every time.
"""

import hashlib
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_stroll  # noqa: E402  (its scripts)

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_BREEZE_OUT") or os.path.join(ROOT, "samples", "Breeze")
EXPLORER = os.path.join(ROOT, "samples", "LostGate", "Assets", "Models", "explorer.glb")


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("breeze",) + parts).encode()).hexdigest()


num, vec = gen_stroll.num, gen_stroll.vec


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1), parent=None) -> str:
    lines = [f"entity {guid(name)} {{"]
    if parent:
        lines.append(f"  parent {guid(parent)}")
    lines += [f'  EntityInfo {{ name "{name}" }}', f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"]
    return "\n".join(lines)


def script(name: str, path: str) -> str:
    return (f'  Scripts {{ entries [ {{ id {guid("script", name)} language Lua path @{guid("asset", path)} "{path}" className "" enabled true '
            "properties [ ] } ] }")


def scene() -> str:
    things = [
        entity("Ground", "  MeshRenderer { mesh Cube material { baseColor (0.5 0.55 0.4) roughness 1 } }", pos=(0, -0.5, 0), scale=(120, 1, 120)),
        entity("Sun", "  Light { color (1 0.93 0.8) intensity 3.2 shadowDistance 30 }", rot=(-0.38, 0.2, 0.08, 0.9)),
        entity("Sky", "  Environment3D { skyTop (0.32 0.52 0.86) skyHorizon (0.8 0.85 0.9) }"),
        entity("Explorer", '  MeshRenderer { model @' + guid("asset", "Models/explorer.glb") + ' "Models/explorer.glb" material { baseColor (1 1 1) } }',
               '  Animator3D { clip "Idle" }',
               "  MotionMatcher { walkSpeed 1.2 runSpeed 3 librarySeconds 600 responsiveness 0.2 }",
               '  FootPlacement { leftFoot "Foot Left" rightFoot "Foot Right" }',
               script("Explorer", "Scripts/steer.lua")),
        # On the head: the scalp is the top of a ball about the head's middle.
        entity("Hair", '  JointFollower { joint "Head" offset (0 0.06 -0.02) }',
               "  Hair { strands 20000 points 16 length 0.34 scalpRadius 0.14 coverage -0.25 stiffness 0.2 width 0.0022 "
               "rootColor (0.2 0.11 0.06) tipColor (0.62 0.4 0.2) curl 0.15 lamps true shadows true wind (1.6 0 0.6) gusts 0.5 }",
               parent="Explorer"),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 40 farPlane 200 }", script("Camera", "Scripts/follow.lua"), pos=(0, 3, 5)),
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_breeze.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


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
    write("Assets/Scripts/steer.lua", gen_stroll.STEER.replace("(Stroll, D-291)", "(Breeze, D-295)"))
    meta("Scripts/steer.lua")
    # Nearer than Stroll's camera: the hair is what's to see.
    write("Assets/Scripts/follow.lua", gen_stroll.FOLLOW.replace("(Stroll, D-291)", "(Breeze, D-295)").replace("vec(0, 3, 5)", "vec(0.6, 1.4, 2.2)"))
    meta("Scripts/follow.lua")
    os.makedirs(os.path.join(OUT, "Assets", "Models"), exist_ok=True)
    shutil.copyfile(EXPLORER, os.path.join(OUT, "Assets", "Models", "explorer.glb"))
    meta("Models/explorer.glb")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Breeze\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
