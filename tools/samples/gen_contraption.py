#!/usr/bin/env python3
"""Writes the Contraption sample (TODO 5.13, D-364): a course for a ball, seen from the side, made of 3D joints. The ball is locked to its lane. It
pushes through a swing door (a hinge that springs back), over a bridge of planks (hinges), rides a lift (a slider with a motor), knocks a lantern on
a chain (balls), crosses a pad on a spring, tips a seesaw (a hinge with limits), and breaks a gate (fixed, with a break force).

    python tools/samples/gen_contraption.py

Writes samples/Contraption/: Scenes/Main.scene, Scripts/. Run it again after changing something here; the output is the same every time.
"""

import math
import os

import gen_atrium as g
from gen_atrium import aim, entity, look, num, turn, vec

g.OUT = os.environ.get("AYANA_CONTRAPTION_OUT") or os.path.join(g.ROOT, "samples", "Contraption")

STONE, WOOD, IRON, BRASS, RED = (0.3, 0.29, 0.31), (0.42, 0.22, 0.09), (0.2, 0.22, 0.26), (0.85, 0.6, 0.25), (0.75, 0.12, 0.08)

BALL = """-- Rolls the ball: A and D, or left and right. Until one is pressed it finds its way by itself.
properties = {
    speed = 3.5,
    push = 40, -- the most force it rolls with
}

local lift
local by_itself = true
local done = 0

function on_start(self)
    lift = scene.find("Lift")
end

local function way(self)
    local x = self.position.x
    if x > 19.6 and x < 21.2 and lift.position.y < 2.8 then return (20.5 - x) * 2 end -- waits on the lift
    if x > 18 and x <= 19.6 and lift.position.y > 0 then return 0 end                 -- or for it
    return properties.speed
end

function on_fixed_update(self, dt)
    local move = 0
    if input.down("d") or input.down("right") then move = 1 end
    if input.down("a") or input.down("left") then move = move - 1 end
    if move ~= 0 then by_itself = false end
    local wanted = if by_itself then way(self) else move * properties.speed
    if by_itself or move ~= 0 then
        local force = math.clamp((wanted - self.velocity.x) * 16, -properties.push, properties.push)
        self:apply_force(vec(force, 0, 0))
    end
end

function on_update(self, dt)
    if self.position.x > 50 and done == 0 then print("The ball is through") end
    if self.position.x > 50 or self.position.y < -6 then done = done + dt end
    if done > 2 then scene.load(scene.current()) end
end
"""

LIFT = """-- Goes up while the ball is on it, and down again after: a slider's motor, turned around.
properties = { speed = 1.6 }

local ball

function on_start(self)
    ball = scene.find("Ball")
end

function on_update(self, dt)
    local off = ball.position - self.position
    local on = math.abs(off.x) < 0.7 and off.y > 0 and off.y < 1.5
    self.Joint3D.motorSpeed = if on then properties.speed else -properties.speed
end
"""

CAMERA = """-- Keeps the ball in the picture, a little ahead of it.
local ball

function on_start(self)
    ball = scene.find("Ball")
end

function on_late_update(self, dt)
    local to = ball.position + vec(1.5, 1.9, 9)
    self.position = self.position + (to - self.position) * math.min(1, dt * 4)
end
"""


def script(name: str) -> str:
    return (f'  Scripts {{ entries [ {{ id {g.guid("script", name)} language Lua path @{g.guid("asset", f"Scripts/{name}.lua")} "Scripts/{name}.lua" className "" '
            "enabled true properties [ ] } ] }")


def body(name, mesh, color, pos, size, *, mass=None, joint=None, extra="", roughness=0.8, metallic=0, rot=(0, 0, 0, 1), locks="", more=()):
    """A thing with a collider, that moves if it has a mass."""
    shape = {"Cube": "Box", "Sphere": "Sphere"}[mesh]
    parts = [f"  MeshRenderer {{ mesh {mesh} material {{ baseColor {vec(*color)} roughness {num(roughness)} metallic {num(metallic)}{extra} }} }}", f"  Collider3D {{ shape {shape} }}"]
    if mass:
        parts.append(f"  RigidBody3D {{ mass {num(mass)}{locks} }}")
    if joint:
        parts.append(f"  Joint3D {{ {joint} }}")
    return entity(name, *parts, *more, pos=pos, scale=size, rot=rot)


def ground(name, left, right, top, joint=None):
    return body(name, "Cube", STONE, ((left + right) / 2, top - 2, 0), (right - left, 4, 3), joint=joint, roughness=0.95)


def scene() -> str:
    to = lambda name: f"connected {g.guid(name)}"  # noqa: E731
    things = [ground("Start", -6, 8, 0)]
    things.append(body("Ball", "Sphere", RED, (0, 0.5, 0), (1, 1, 1), mass=2, locks=" lockZ true lockTurnX true lockTurnY true", roughness=0.25, more=(script("ball"),)))

    # A door that swings both ways and shuts by itself. Its hinge is at its far edge.
    things.append(body("Door", "Cube", WOOD, (4, 0.95, 0), (0.12, 1.8, 1.7), mass=1.5, joint="kind Hinge anchor (0 0 -0.5) axis (0 1 0) springBack true frequency 0.6 dampingRatio 0.4"))
    things.append(body("Door Post", "Cube", IRON, (4, 1.2, -1.05), (0.25, 2.4, 0.25), roughness=0.5))

    # Planks from edge to edge over a gap, each hinged to the one before. The far ground holds the last.
    left, right, count, sag = 8.0, 14.0, 9, 0.45
    ends = [(left + (right - left) * i / count, -0.06 - sag * (1 - (2 * i / count - 1) ** 2)) for i in range(count + 1)]
    for i, (a, b) in enumerate(zip(ends, ends[1:])):
        long = math.dist(a, b)
        size = (long * 0.94, 0.1, 2.2)
        before = f"Plank {i - 1}" if i else "Start"
        things.append(body(f"Plank {i}", "Cube", WOOD, ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, 0), size, mass=1, rot=turn((0, 0, 1), math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))),
                           joint=f"kind Hinge {to(before)} anchor ({num(-0.5 / 0.94)} 0 0) axis (0 0 1)"))
    middle = (14 + 19) / 2
    things.append(ground("Before the Lift", 14, 19, 0, joint=f"kind Hinge {to(f'Plank {count - 1}')} anchor ({num((ends[-1][0] - middle) / 5)} {num((ends[-1][1] + 2) / 4)} 0) axis (0 0 1)"))

    things.append(ground("Lift Shaft", 19, 22, -1.5))
    things.append(body("Lift", "Cube", IRON, (20.5, -0.1, 0), (2.7, 0.2, 2.4), mass=6, roughness=0.4, metallic=1, more=(script("lift"),),
                       joint="kind Slider axis (0 1 0) useLimits true lowerMove 0 upperMove 3 useMotor true motorSpeed -1.6 maxMotorForce 400"))
    things.append(ground("Upstairs", 22, 30, 3))

    # A lantern on a chain, from a beam. The ball knocks it.
    things.append(body("Beam", "Cube", WOOD, (25.5, 7.2, 0), (3, 0.25, 0.4)))
    before, top = "Beam", 7.0
    for i in range(6):
        things.append(entity(f"Link {i}", f"  MeshRenderer {{ mesh Cylinder material {{ baseColor {vec(*IRON)} metallic 1 roughness 0.4 }} }}", "  RigidBody3D { mass 0.3 angularDamping 0.6 }",
                             f"  Joint3D {{ kind Ball {to(before)} anchor (0 0.5 0) }}", pos=(25.5, top - 0.2, 0), scale=(0.07, 0.4, 0.07)))
        before, top = f"Link {i}", top - 0.4
    things.append(body("Lantern", "Sphere", BRASS, (25.5, top - 0.35, 0), (0.7, 0.7, 0.7), mass=0.6, joint=f"kind Ball {to(before)} anchor (0 0.5 0)",
                       more=("  Light { kind Point color (1 0.7 0.4) intensity 7 range 6 }",)))

    # A pad on a spring, that only goes up and down.
    things.append(ground("Spring Pit", 30, 33, 0))
    things.append(body("Pad", "Cube", BRASS, (31.5, 2.8, 0), (2.6, 0.2, 2.4), mass=3, roughness=0.35, metallic=1, locks=" fixedRotation true lockX true lockZ true",
                       joint="kind Spring connectedAnchor (0 -2.5 0) frequency 1.4 dampingRatio 0.25"))
    things.append(ground("Landing", 33, 36, 2.55))

    things.append(ground("Under the Seesaw", 36, 42.2, 0))
    things.append(body("Seesaw", "Cube", WOOD, (39, 2.45, 0), (5.9, 0.16, 2.2), mass=3, joint="kind Hinge axis (0 0 1) useLimits true lowerAngle -13 upperAngle 13"))
    things.append(entity("Pivot", f"  MeshRenderer {{ mesh Cylinder material {{ baseColor {vec(*IRON)} metallic 1 roughness 0.4 }} }}", pos=(39, 2.1, 0), scale=(0.5, 2.3, 0.5), rot=turn((1, 0, 0), 90)))
    things.append(ground("Finish", 42.2, 56, 1.6))

    things.append(body("Gate", "Cube", RED, (47, 2.45, 0), (0.15, 1.6, 2.2), mass=1.5, joint="kind Fixed anchor (0 -0.5 0) breakForce 90"))
    things += [
        body("Flag Pole", "Cube", IRON, (51, 3.1, -1.1), (0.08, 3, 0.08)),
        entity("Flag", f"  MeshRenderer {{ mesh Cube material {{ baseColor {vec(*RED)} }} }}", pos=(51.45, 4.25, -1.1), scale=(0.9, 0.6, 0.03)),
        entity("Back Wall", "  MeshRenderer { mesh Cube material { baseColor (0.2 0.27 0.34) roughness 1 } }", pos=(25, 4, -4.2), scale=(90, 24, 0.4)),
        entity("Sun", "  Light { color (1 0.92 0.8) intensity 1.9 shadowDistance 30 }", rot=aim((0.45, -0.9, -0.75))),
        entity("Sky", "  Environment3D { skyTop (0.3 0.45 0.7) skyHorizon (0.75 0.8 0.85) ambientSky (0.55 0.62 0.75) ambientGround (0.3 0.27 0.25) ambientStrength 0.45 }"),
        entity("Post Processing", "  PostProcessing3D { ambientOcclusion 1 contrast 1.05 }"),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 42 farPlane 100 }", script("camera"), pos=(1.5, 2.4, 9), rot=look(0, -9)),
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_contraption.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


def main() -> None:
    for name, text in (("ball", BALL), ("lift", LIFT), ("camera", CAMERA)):
        g.write(f"Assets/Scripts/{name}.lua", text)
        g.write(f"Assets/Scripts/{name}.lua.meta", f"ayana-meta 1\nguid {g.guid('asset', f'Scripts/{name}.lua')}\n")
    g.write("Assets/Scenes/Main.scene", scene())
    g.write("Assets/Scenes/Main.scene.meta", f"ayana-meta 1\nguid {g.guid('asset', 'Scenes/Main.scene')}\n")
    g.write("project.ayana", "# Ayana project settings (key = value)\nname = Contraption\nstart_scene = Scenes/Main.scene\n"
                             "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {g.OUT}")


if __name__ == "__main__":
    main()
