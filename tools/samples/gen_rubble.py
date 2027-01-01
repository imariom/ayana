#!/usr/bin/env python3
"""Writes the Rubble sample (TODO 4.18, D-293): destruction. A cannon fires a ball every second and a half at a wall,
somewhere else each time; the wall breaks where it's hit, its pieces fall and settle, dust rises, and the rest of it
stands until the next ball. A pillar and a stack of crates break too.

    python tools/samples/gen_rubble.py

Writes samples/Rubble/: Scenes/Main.scene and Scripts/cannon.lua. Run it again after changing something here; the
output is the same every time.
"""

import hashlib
import math
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_RUBBLE_OUT") or os.path.join(ROOT, "samples", "Rubble")


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("rubble",) + parts).encode()).hexdigest()


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1), active=True) -> str:
    lines = [f"entity {guid(name)} {{", f'  EntityInfo {{ name "{name}"{"" if active else " active false"} }}',
             f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"]
    return "\n".join(lines)


def aim(d):
    """The rotation that turns -Z (where a camera looks, a light shines) to `d`, level: a turn about Y, then a tilt."""
    n = math.sqrt(sum(c * c for c in d))
    x, y, z = (c / n for c in d)
    yaw, pitch = math.atan2(-x, -z), math.asin(max(-1.0, min(1.0, y)))
    sy, cy, sp, cp = math.sin(yaw / 2), math.cos(yaw / 2), math.sin(pitch / 2), math.cos(pitch / 2)
    return (cy * sp, sy * cp, -sy * sp, cy * cp)  # (0, sy, 0, cy) * (sp, 0, 0, cp)


def block(name, pos, scale, color, *more):
    return entity(name, f"  MeshRenderer {{ mesh Cube material {{ baseColor {vec(*color)} roughness 0.9 }} }}", "  Collider3D { size (1 1 1) }", *more,
                  pos=pos, scale=scale)


DUST = guid("Dust")


def breakable(pieces, strength, reach, seed):
    return f"  Breakable {{ pieces {pieces} seed {seed} strength {num(strength)} reach {num(reach)} dust {DUST} dustAmount 220 }}"


def scene() -> str:
    things = [
        block("Ground", (0, -0.5, 0), (60, 1, 60), (0.5, 0.48, 0.42)),
        block("Wall", (0, 1.75, 0), (7, 3.5, 0.35), (0.72, 0.62, 0.5), breakable(64, 5, 0.9, 3)),
        block("Pillar", (5.5, 1.75, 1.5), (0.8, 3.5, 0.8), (0.75, 0.73, 0.7), breakable(20, 5, 0.8, 4)),
    ]
    for i, (x, y) in enumerate(((-5.6, 0.5), (-4.5, 0.5), (-5.05, 1.5))):
        things.append(block(f"Crate {i}", (x, y, 1.2), (1, 1, 1), (0.6, 0.42, 0.24), "  RigidBody3D { type Dynamic }", breakable(10, 6, 2, 10 + i)))
    things += [
        entity("Dust", "  ParticleEmitter3D { rate 0 maxParticles 6000 lifetime (1.5 3) speed (0.3 1.4) direction (0 1 0) spread 75 gravity (0 0.25 0) drag 1.2 "
                       "startColor (0.62 0.57 0.48 0.55) endColor (0.66 0.62 0.55 0) startSize 0.25 endSize 1.1 blend Alpha lit true lamps true shadow 0.6 }", pos=(0, 1, 0)),
        entity("Ball", "  MeshRenderer { mesh Sphere material { baseColor (0.15 0.15 0.17) metallic 0.6 roughness 0.4 } }",
               "  Collider3D { shape Sphere radius 0.5 }", "  RigidBody3D { type Dynamic }", pos=(0, 1.5, -12), scale=(0.5, 0.5, 0.5), active=False),
        entity("Cannon", "  MeshRenderer { mesh Cube material { baseColor (0.2 0.2 0.22) roughness 0.5 } }",
               '  Scripts { entries [ { id ' + guid("script") + ' language Lua path @' + guid("asset", "Scripts/cannon.lua") +
               ' "Scripts/cannon.lua" className "" enabled true properties [ ] } ] }', pos=(0, 1.2, -12), scale=(0.6, 0.6, 1.2)),
        entity("Sun", "  Light { color (1 0.94 0.84) intensity 3 shadowDistance 40 }", rot=aim((0.45, -0.7, 0.55))),
        entity("Sky", "  Environment3D { skyTop (0.32 0.5 0.8) skyHorizon (0.8 0.82 0.85) }"),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 55 farPlane 200 }", "  PostProcessing3D { motionBlur 1 }", pos=(-6.5, 3.2, -9), rot=aim((6.5, -1.9, 9))),  # at the wall's middle
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_rubble.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


CANNON = """-- Fires a ball at the wall every second and a half, somewhere else each time (Rubble, D-293). The wall breaks where a ball
-- hits it hard enough (its Breakable's Strength): no script needed for that. A ball goes after six seconds.
local wait, shot = 1.0, 0
local ball

function on_update(self, dt)
    wait = wait - dt
    if wait > 0 then return end
    wait = 1.6
    shot = shot + 1
    ball = ball or scene.find("Ball")
    -- Across the wall and up and down it, in a fixed order that looks random.
    local x = ((shot * 7) % 11) / 10 * 6 - 3
    local y = 0.5 + ((shot * 5) % 7) / 6 * 2.6
    local target = vec(x, y, 0)
    local copy = scene.spawn(ball, self.position + vec(0, 0, 1))
    local way = target - copy.position
    copy.velocity = way / math.sqrt(way.x * way.x + way.y * way.y + way.z * way.z) * 18
    copy:destroy(6)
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
    write("Assets/Scripts/cannon.lua", CANNON)
    meta("Scripts/cannon.lua")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Rubble\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
