#!/usr/bin/env python3
"""Writes the Stroll sample (TODO 4.16, D-291): the explorer from The Lost Gate, moved by motion matching. The left stick
or WASD says where to go (pushed halfway it walks, all the way it runs); until either is touched it takes a tour by
itself: standing, walking, turning, running and stopping. A camera follows it.

    python tools/samples/gen_stroll.py

Writes samples/Stroll/: Scenes/Main.scene, Scripts/steer.lua and Scripts/follow.lua, and copies Models/explorer.glb
from samples/LostGate. Run it again after changing something here; the output is the same every time.
"""

import hashlib
import math
import os
import shutil

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_STROLL_OUT") or os.path.join(ROOT, "samples", "Stroll")
EXPLORER = os.path.join(ROOT, "samples", "LostGate", "Assets", "Models", "explorer.glb")


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("stroll",) + parts).encode()).hexdigest()


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1)) -> str:
    return "\n".join([f"entity {guid(name)} {{", f'  EntityInfo {{ name "{name}" }}',
                      f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"])


def script(name: str, path: str) -> str:
    return (f'  Scripts {{ entries [ {{ id {guid("script", name)} language Lua path @{guid("asset", path)} "{path}" className "" enabled true '
            "properties [ ] } ] }")


def scene() -> str:
    things = [
        entity("Ground", "  MeshRenderer { mesh Cube material { baseColor (0.46 0.52 0.38) roughness 1 } }", pos=(0, -0.5, 0), scale=(120, 1, 120)),
    ]
    # Stones in rings, so that how it moves shows against something.
    for ring, (radius, count) in enumerate(((6, 8), (14, 16))):
        for i in range(count):
            a = 2 * math.pi * i / count + ring * 0.2
            things.append(entity(f"Stone {ring} {i}", "  MeshRenderer { mesh Cube material { baseColor (0.62 0.6 0.56) roughness 0.9 } }",
                                 pos=(radius * math.cos(a), 0.3, radius * math.sin(a)), scale=(0.5, 0.6, 0.5)))
    things += [
        entity("Sun", "  Light { color (1 0.94 0.82) intensity 3 shadowDistance 30 }", rot=(-0.38, 0.2, 0.08, 0.9)),
        entity("Sky", "  Environment3D { skyTop (0.3 0.5 0.85) skyHorizon (0.78 0.84 0.9) }"),
        entity("Explorer", '  MeshRenderer { model @' + guid("asset", "Models/explorer.glb") + ' "Models/explorer.glb" material { baseColor (1 1 1) } }',
               '  Animator3D { clip "Idle" }',
               "  MotionMatcher { walkSpeed 1.2 runSpeed 3 librarySeconds 3600 responsiveness 0.2 }",
               '  FootPlacement { leftFoot "Foot Left" rightFoot "Foot Right" }',
               script("Explorer", "Scripts/steer.lua")),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 50 farPlane 200 }", script("Camera", "Scripts/follow.lua"), pos=(0, 3, 5)),
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_stroll.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


STEER = """-- Steers the explorer by motion matching (Stroll, D-291). The left stick or WASD says where to go, as the screen shows
-- it: pushed halfway it walks, all the way it runs. Until one of them is touched, it takes a tour by itself.
local TOUR = { -- seconds, and the way to go (x, z), in units a second
    {2.5, 0, 0}, {3, 0, -1.2}, {3, 1.2, 0}, {3.5, 0, 3}, {2, 0, 0},
    {3, -1.2, 0}, {3, -2.1, -2.1}, {2.5, 0, 0}, {4, 1.2, 1.2}, {3, 0, -3},
}
local t, touched = 0, false

function on_update(self, dt)
    t = t + dt
    local x, y = input.axis("horizontal"), input.axis("vertical")
    if math.abs(x) + math.abs(y) > 0.15 then touched = true end
    local want
    if touched then
        want = vec(x * 3, 0, -y * 3) -- the camera looks along -Z: up on the stick is away from it
    else
        local total = 0
        for _, step in ipairs(TOUR) do total = total + step[1] end
        local at = t % total
        for _, step in ipairs(TOUR) do
            if at < step[1] then
                want = vec(step[2], 0, step[3])
                break
            end
            at = at - step[1]
        end
    end
    self.MotionMatcher.desiredVelocity = want
end
"""

FOLLOW = """-- Follows the explorer from behind and above, easing after it (Stroll, D-291).
function on_update(self, dt)
    local who = scene.find("Explorer")
    if not who then return end
    local target = who.position + vec(0, 3, 5)
    self.position = self.position + (target - self.position) * math.min(1, dt * 2.5)
    self:look_at(who.position + vec(0, 0.7, 0))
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
    write("Assets/Scripts/steer.lua", STEER)
    meta("Scripts/steer.lua")
    write("Assets/Scripts/follow.lua", FOLLOW)
    meta("Scripts/follow.lua")
    os.makedirs(os.path.join(OUT, "Assets", "Models"), exist_ok=True)
    shutil.copyfile(EXPLORER, os.path.join(OUT, "Assets", "Models", "explorer.glb"))
    meta("Models/explorer.glb")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Stroll\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
