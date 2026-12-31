#!/usr/bin/env python3
"""Writes the Waterside sample (TODO 4.19, D-294): fluids. A lake whose surface rings where balls drop into it and
follows a raft that glides across it in a wake; beside it, a basin that a spout fills with 50,000 particles of water,
drawn as one surface, by way of a bucket that fills and tips over.

    python tools/samples/gen_waterside.py

Writes samples/Waterside/: Scenes/Main.scene, Scripts/raft.lua, drops.lua and bucket.lua. Run it again after changing
something here; the output is the same every time.
"""

import hashlib
import math
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_WATERSIDE_OUT") or os.path.join(ROOT, "samples", "Waterside")


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("waterside",) + parts).encode()).hexdigest()


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1), active=True, parent=None) -> str:
    return "\n".join([f"entity {guid(name)} {{", *([f"  parent {guid(parent)}"] if parent else []), f'  EntityInfo {{ name "{name}"{"" if active else " active false"} }}',
                      f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"])


def block(name, pos, scale, color, *more, parent=None):
    return entity(name, f"  MeshRenderer {{ mesh Cube material {{ baseColor {vec(*color)} roughness 0.95 }} }}", "  Collider3D { size (1 1 1) }", *more,
                  pos=pos, scale=scale, parent=parent)


def script(name, path):
    return (f'  Scripts {{ entries [ {{ id {guid("script", name)} language Lua path @{guid("asset", path)} "{path}" className "" enabled true '
            "properties [ ] } ] }")


def aim(d):
    """The rotation that turns -Z (where a camera looks, a light shines) to `d`, level: a turn about Y, then a tilt."""
    n = math.sqrt(sum(c * c for c in d))
    x, y, z = (c / n for c in d)
    yaw, pitch = math.atan2(-x, -z), math.asin(max(-1.0, min(1.0, y)))
    sy, cy, sp, cp = math.sin(yaw / 2), math.cos(yaw / 2), math.sin(pitch / 2), math.cos(pitch / 2)
    return (cy * sp, sy * cp, -sy * sp, cy * cp)


def scene() -> str:
    grass, earth, stone = (0.36, 0.48, 0.28), (0.3, 0.26, 0.2), (0.62, 0.6, 0.56)
    things = [
        block("Lake Bed", (0, -1.65, 0), (16, 0.7, 16), earth),
        block("Bank North", (0, -0.6, -10), (24, 1.6, 4), grass),
        block("Bank South", (0, -0.6, 10), (24, 1.6, 4), grass),
        block("Bank West", (-10, -0.6, 0), (4, 1.6, 16), grass),
        block("Bank East", (10, -0.6, 0), (4, 1.6, 16), grass),
        entity("Lake", "  Water3D { size (16 16) resolution 128 waveSpeed 3 damping 0.35 push 1 material { baseColor (0.06 0.2 0.26) roughness 0.05 } opacity 0.82 foam 0.9 foamWidth 0.7 }"),
        entity("Raft", "  MeshRenderer { mesh Cube material { baseColor (0.45 0.3 0.16) roughness 0.9 } }", "  Collider3D { size (1 1 1) }",
               "  RigidBody3D { type Kinematic }", script("Raft", "Scripts/raft.lua"), pos=(4, 0, 0), scale=(1.6, 0.35, 0.9)),
        entity("Ball", "  MeshRenderer { mesh Sphere material { baseColor (0.85 0.3 0.15) roughness 0.5 } }", "  Collider3D { shape Sphere radius 0.5 }",
               "  RigidBody3D { type Dynamic }", pos=(0, 5, 0), scale=(0.6, 0.6, 0.6), active=False),
        entity("Drops", script("Drops", "Scripts/drops.lua")),
    ]
    # The basin, on the east bank: four walls and a floor, open at the top, 2 x 1.2 x 2 inside.
    bx, bz, floor = 10.0, -2.0, 0.22  # a little above the bank, which would show through it
    things += [
        block("Basin Floor", (bx, floor - 0.1, bz), (2.4, 0.2, 2.4), stone),
        block("Basin North", (bx, floor + 0.45, bz - 1.1), (2.4, 0.9, 0.2), stone),
        block("Basin South", (bx, floor + 0.45, bz + 1.1), (2.4, 0.9, 0.2), stone),
        block("Basin West", (bx - 1.1, floor + 0.45, bz), (0.2, 0.9, 2.0), stone),
        block("Basin East", (bx + 1.1, floor + 0.45, bz), (0.2, 0.9, 2.0), stone),
        entity("Water", "  Fluid { basin (2 0.9 2) maxParticles 50000 particleSize 0.018 pourRate 3000 spout (-0.4 1.9 0.3) spoutRadius 0.13 "
                        "pourVelocity (0.8 -3 0) color (0.25 0.55 0.75) colliders true }", pos=(bx, floor, bz)),
        block("Spout", (bx - 0.75, floor + 2.0, bz + 0.3), (0.5, 0.12, 0.12), stone),
    ]
    # Under the spout, a bucket on an axle: it fills, tips over and comes back. The water knows it by its colliders (D-444).
    x, y, z, wood = bx - 0.25, floor + 1.15, bz + 0.3, (0.45, 0.3, 0.16)
    things += [
        entity("Bucket", script("Bucket", "Scripts/bucket.lua"), pos=(x, y, z)),
        block("Bucket Floor", (0, -0.27, 0), (0.68, 0.04, 0.68), wood, parent="Bucket"),
        block("Bucket West", (-0.32, 0, 0), (0.04, 0.5, 0.68), wood, parent="Bucket"),
        block("Bucket East", (0.32, 0, 0), (0.04, 0.5, 0.68), wood, parent="Bucket"),
        block("Bucket North", (0, 0, -0.32), (0.6, 0.5, 0.04), wood, parent="Bucket"),
        block("Bucket South", (0, 0, 0.32), (0.6, 0.5, 0.04), wood, parent="Bucket"),
        block("Post North", (x, floor + 0.6, z - 0.4), (0.08, 1.2, 0.08), wood),
        block("Post South", (x, floor + 0.6, z + 0.4), (0.08, 1.2, 0.08), wood),
        entity("Sun", "  Light { color (1 0.94 0.84) intensity 3 shadowDistance 50 }", rot=aim((0.4, -0.75, 0.5))),
        entity("Sky", "  Environment3D { skyTop (0.3 0.5 0.82) skyHorizon (0.78 0.84 0.9) }"),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 55 farPlane 200 }", pos=(3, 8, 10), rot=aim((3.5, -7, -10))),
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_waterside.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


RAFT = """-- Glides the raft round the lake, low in the water, leaving a wake (Waterside, D-294).
local t = 0
function on_update(self, dt)
    t = t + dt * 0.35
    self.position = vec(math.cos(t) * 4, -0.05, math.sin(t) * 4)
    self:look_at(vec(math.cos(t + 0.1) * 4, -0.05, math.sin(t + 0.1) * 4))
end
"""

DROPS = """-- Drops a ball into the lake every two seconds, somewhere else each time (Waterside, D-294).
local wait, n = 0.5, 0
function on_update(self, dt)
    wait = wait - dt
    if wait > 0 then return end
    wait = 2
    n = n + 1
    local ball = scene.spawn(scene.find("Ball"), vec(((n * 7) % 11) - 5, 5, ((n * 5) % 9) - 4))
    ball:destroy(5)
end
"""

BUCKET = """-- Lets the bucket fill, tips it over and brings it back, again and again (Waterside, D-444).
local FULL, TIP, EMPTY = 2.5, 0.8, 1.0 -- seconds: under the spout, turning, upside down
local t = 0
local function smooth(x)
    x = math.clamp(x, 0, 1)
    return x * x * (3 - 2 * x)
end
function on_update(self, dt)
    t = (t + dt) % (FULL + TIP + EMPTY + TIP)
    local over = smooth((t - FULL) / TIP) - smooth((t - FULL - TIP - EMPTY) / TIP)
    self.rotation_3d = vec(0, 0, -130 * over)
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
    write("Assets/Scripts/raft.lua", RAFT)
    meta("Scripts/raft.lua")
    write("Assets/Scripts/drops.lua", DROPS)
    meta("Scripts/drops.lua")
    write("Assets/Scripts/bucket.lua", BUCKET)
    meta("Scripts/bucket.lua")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Waterside\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
