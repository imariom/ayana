#!/usr/bin/env python3
"""Writes the Hollow sample (TODO 5.15, D-366): sound with space. A music box plays in a hut whose door shuts, and a spring runs in a cave. The explorer
from The Lost Gate walks to both, and you hear with their ears: muffled through the walls, clear in the doorway, and echoing in the cave.

    python tools/samples/gen_hollow.py

Writes samples/Hollow/: Scenes/Main.scene, Scripts/, Materials/, Sounds/, and copies Models/explorer.glb from samples/LostGate and the font from
samples/Sandbox. Run it again after changing something here; the output is the same every time.
"""

import math
import os
import random
import shutil

import gen_atrium as g
import gen_threshold as t
from gen_atrium import aim, look, num, vec
from gen_threshold import EXPLORER, RATE, asset, entity, rect, script, wav, write

g.OUT = os.environ.get("AYANA_HOLLOW_OUT") or os.path.join(g.ROOT, "samples", "Hollow")

GRASS, WOOD, PLANK, ROCK, WET = (0.13, 0.17, 0.1), (0.34, 0.21, 0.12), (0.24, 0.15, 0.09), (0.2, 0.2, 0.23), (0.07, 0.08, 0.1)

WALK = """-- Walks a round by itself, to the music box and to the spring, until you take over with WASD or the arrows.
properties = { speed = 2 }

local round = {
    { x = -1, z = 0 }, { x = -5.4, z = 0, wait = 4, says = "At the music box" }, { x = -1, z = 0 }, { x = 3, z = 0 },
    { x = 16, z = 0, wait = 4, says = "At the spring" }, { x = 3, z = 0 }, { x = 0, z = 5 },
}
local at, waited, step, mine = 1, 0, 0, false

local function keys()
    local x, z = 0, 0
    if input.down("d") or input.down("right") then x = x + 1 end
    if input.down("a") or input.down("left") then x = x - 1 end
    if input.down("s") or input.down("down") then z = z + 1 end
    if input.down("w") or input.down("up") then z = z - 1 end
    return x, z
end

local function onward(self, dt)
    local to = round[at]
    local x, z = to.x - self.position.x, to.z - self.position.z
    if x * x + z * z > 0.02 then return x, z end
    if waited == 0 and to.says then print(to.says) end
    waited = waited + dt
    if waited >= (to.wait or 0) then at, waited = at % #round + 1, 0 end
    return 0, 0
end

function on_update(self, dt)
    local x, z = keys()
    if x ~= 0 or z ~= 0 then mine = true end
    if not mine then x, z = onward(self, dt) end
    local moving = x ~= 0 or z ~= 0
    local way = if moving then vector.normalize(vec(x, 0, z)) else vec(0, 0, 0)
    local body = self.CharacterController3D
    body.velocity = vec(way.x * properties.speed, body.velocity.y, way.z * properties.speed)
    local clip = if moving then "Walk" else "Idle"
    if self.Animator3D.clip ~= clip then self:play_clip(clip) end
    if not moving then return end
    self:look_at(self.position - way)
    step = step - dt
    if step <= 0 then
        step = 0.42
        self.AudioSource.pitch = 0.9 + math.random() * 0.2
        self:play_sound() -- a placed sound too, so the steps echo where the explorer is
    end
end
"""

EARS = """-- Where everything is heard from: at the explorer's head, but turned as the picture is, so that left is left.
local who

function on_start(self)
    who = scene.find("Explorer")
end

function on_late_update(self, dt)
    self.position = who.position + vec(0, 1.2, 0)
end
"""

FOLLOW = """-- The camera above the explorer.
local who

function on_start(self)
    who = scene.find("Explorer")
end

function on_late_update(self, dt)
    local to = who.position + vec(0, 8.2, 6.4)
    self.position = self.position + (to - self.position) * math.min(1, dt * 3)
end
"""

DOOR = """-- Slides aside when the explorer comes near, and shuts behind them.
local who, shut

function on_start(self)
    who, shut = scene.find("Explorer"), self.position
end

function on_update(self, dt)
    local near = vector.magnitude(who.position - vec(shut.x, 0, shut.z)) < 1.7
    local to = if near then shut + vec(0, 0, 1.45) else shut
    self.position = self.position + (to - self.position) * math.min(1, dt * 6)
end
"""

DRIP = """-- A drop now and then, each at its own height of sound.
local left = 1

function on_update(self, dt)
    left = left - dt
    if left > 0 then return end
    left = 0.6 + math.random() * 1.8
    self.AudioSource.pitch = 0.8 + math.random() * 0.5
    self:play_sound()
end
"""


def solid(name, pos, size, color, roughness=0.9, *more, **where):
    return entity(name, f"  MeshRenderer {{ mesh Cube material {{ baseColor {vec(*color)} roughness {num(roughness)} metallic 0 }} }}", "  Collider3D { }", *more, pos=pos, scale=size, **where)


def sound(clip, near, far, volume=1, more=""):
    return f"  AudioSource {{ clip {asset(f'Sounds/{clip}.wav')} volume {num(volume)} space Position3D nearDistance {num(near)} farDistance {num(far)}{more} }}"


def zone(name, pos, size, fade, echo, seconds, brightness):
    return entity(name, f"  AudioZone {{ size {vec(*size)} fade {num(fade)} echo {num(echo)} echoSeconds {num(seconds)} brightness {num(brightness)} }}", pos=pos)


def scene() -> str:
    things = [
        entity("Main Camera", "  CameraComponent { mode Perspective fovYDegrees 45 farPlane 100 bloomStrength 0.3 }", script("follow"), pos=(0, 8.2, 12.4), rot=look(0, -50)),
        entity("Explorer", f"  MeshRenderer {{ model {asset('Models/explorer.glb')} material {{ baseColor (1 1 1) }} }}", '  Animator3D { clip "Idle" }',
               "  Collider3D { shape Capsule radius 0.27 height 1.3 offset (0 0.65 0) friction 0 }", "  CharacterController3D { }", sound("step", 4, 20, 0.5, " playOnStart false"), script("walk"),
               pos=(0, 0.02, 5), rot=(0, 1, 0, 0)),
        entity("Ears", "  AudioListener { }", script("ears"), pos=(0, 1.2, 5)),
        solid("Ground", (4, -0.5, 0), (60, 1, 40), GRASS, 1),
        entity("Evening Sun", "  Light { color (1 0.74 0.5) intensity 2 shadowDistance 35 }", rot=aim((-0.55, -0.75, -0.35))),
        entity("Sky", "  Environment3D { skyTop (0.12 0.18 0.36) skyHorizon (0.6 0.42 0.34) ambientSky (0.3 0.34 0.48) ambientGround (0.1 0.09 0.08) ambientStrength 1 }"),
        entity("Post Processing", "  PostProcessing3D { ambientOcclusion 1 contrast 1.05 vignette 0.25 }"),
        # The hut, without a roof so that one sees in. It has its zone too: a small, dull room.
        solid("Hut North", (-6, 1.2, -3), (6.3, 2.4, 0.3), WOOD), solid("Hut South", (-6, 1.2, 3), (6.3, 2.4, 0.3), WOOD), solid("Hut West", (-9, 1.2, 0), (0.3, 2.4, 6), WOOD),
        solid("Hut East 1", (-3, 1.2, -1.85), (0.3, 2.4, 2.3), WOOD), solid("Hut East 2", (-3, 1.2, 1.85), (0.3, 2.4, 2.3), WOOD),
        t.block("Hut Floor", (-6, 0.005, 0), (6, 0.03, 6), PLANK),
        solid("Door", (-2.76, 1.15, 0), (0.14, 2.3, 1.5), (0.5, 0.16, 0.1), 0.6, "  RigidBody3D { type Kinematic }", script("door")),
        t.block("Table", (-7.2, 0.4, -0.6), (1.3, 0.8, 0.9), PLANK),
        t.block("Rug", (-5.4, 0.03, 0), (2.2, 0.03, 2.8), (0.35, 0.08, 0.1)),
        entity("Music Box", f"  MeshRenderer {{ mesh Cube material {{ baseColor (0.75 0.52 0.2) roughness 0.35 metallic 0.9 }} }}", sound("musicbox", 1.5, 18, 0.9, " loop true wallMuffle 1"),
               pos=(-7.2, 0.93, -0.6), scale=(0.4, 0.26, 0.3)),
        entity("Lamp", f"  MeshRenderer {{ mesh Sphere castShadows false materialAsset {asset('Materials/lamp.material')} }}", "  Light { kind Point color (1 0.68 0.36) intensity 12 range 9 }", pos=(-8.2, 1.7, -2.2), scale=(0.24, 0.24, 0.24)),
        zone("Hut Zone", (-6, 1.2, 0), (6, 3, 6), 0.8, 0.35, 0.4, 0.3),
        # The cave: rock on both sides, a spring at its end.
        solid("Cave North", (13, 1.5, -2.9), (18, 3, 0.8), ROCK, 1), solid("Cave South", (13, 1.1, 2.9), (18, 2.2, 0.8), ROCK, 1), solid("Cave End", (22.2, 1.5, 0), (0.8, 3, 6.4), ROCK, 1),
        t.block("Cave Floor", (13, 0.005, 0), (18, 0.03, 5.4), WET, 0.35),
        t.block("Pool", (19.6, 0.02, 0), (3.2, 0.05, 3.6), (0.03, 0.12, 0.16), 0.05),
        entity("Spring", "  Light { kind Point color (0.35 0.75 1) intensity 9 range 11 }", sound("water", 1.5, 24, 0.8, " loop true wallMuffle 1"), pos=(20.2, 1.1, 0)),
        entity("Drops", sound("drip", 2, 22, 0.8, " playOnStart false wallMuffle 1"), script("drip"), pos=(11, 2.4, -1.6)),
        zone("Cave Zone", (13, 1.5, 0), (18, 5, 5.4), 2.5, 0.85, 3.8, 0.6),
        entity("Hud", "  UiCanvas { resolution (1280 720) order 0 }"),
        entity("Hint", rect((0, -40), (1100, 40), (0.5, 1)), '  UiText { text "WASD or the arrows: walk yourself. Listen with headphones" size 20 color (1 1 1 0.8) align Center verticalAlign Middle shadowColor (0 0 0 0.8) shadowOffset (1 1) }',
               parent="Hud"),
    ]
    rng = random.Random(8)
    for side, z, count in (("North", -2.5, 15), ("South", 2.6, 15)): # boulders along the walls, only to look at
        for i in range(count):
            size = rng.uniform(0.7, 1.4) * (1 if side == "North" else 0.75)
            shade = rng.uniform(0.75, 1.25)
            things.append(t.block(f"Rock {side} {i}", (4.6 + i * 1.2, rng.uniform(0.1, 0.5) + (1.3 if side == "North" and i % 3 == 0 else 0), z + rng.uniform(-0.25, 0.15) * (1 if z < 0 else -1)),
                                  (size, size * rng.uniform(0.7, 1.3), size), tuple(c * shade for c in ROCK), 1, rot=g.turn((rng.uniform(-1, 1), 1, rng.uniform(-1, 1)), rng.uniform(0, 90))))
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_hollow.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


def music_box() -> bytes:
    """Sixteen beats of plucked, bell-like notes, whose ends run on into the start, so that it loops."""
    beat, notes = 0.42, [76, 79, 84, 79, 81, 84, 88, 84, 76, 81, 84, 81, 79, 74, 79, 86]
    count = int(RATE * beat * len(notes))
    out = [0.0] * count
    for n, note in enumerate(notes):
        for low, loud in ((note, 1.0), *(((note - 24, 0.6),) if n % 4 == 0 else ())):
            f, start = 440 * 2 ** ((low - 69) / 12), int(n * beat * RATE)
            for i in range(int(RATE * 1.6)):
                s = i / RATE
                out[(start + i) % count] += loud * math.exp(-3.2 * s) * (math.sin(2 * math.pi * f * s) + 0.35 * math.exp(-6 * s) * math.sin(2 * math.pi * f * 4.02 * s)) * min(1, i / 40)
    return wav(out)


def water() -> bytes:
    """Three seconds of trickling: soft noise and many small rising blips, looping."""
    rng, count = random.Random(12), int(RATE * 3)
    soft, a = [], 0.0
    for i in range(count + 2000):
        a += (rng.uniform(-1, 1) - a) * 0.12
        soft.append(a)
    out = [soft[i] if i >= 2000 else soft[i] * i / 2000 + soft[count + i] * (1 - i / 2000) for i in range(count)]
    for _ in range(170):
        start, f, long = rng.randrange(count), rng.uniform(500, 1700), rng.uniform(0.015, 0.05)
        n, loud = int(RATE * long), rng.uniform(0.1, 0.5)
        for i in range(n):
            s = i / RATE
            out[(start + i) % count] += loud * math.sin(math.pi * i / n) * math.sin(2 * math.pi * (f * s + f * 6 * s * s))
    return wav(out)


def drip() -> bytes:
    return wav([math.exp(-38 * i / RATE) * math.sin(2 * math.pi * (900 * i / RATE + 5200 * (i / RATE) ** 2)) * min(1, i / 30) for i in range(int(RATE * 0.16))])


def main() -> None:
    files = {
        "Scripts/walk.lua": WALK, "Scripts/ears.lua": EARS, "Scripts/follow.lua": FOLLOW, "Scripts/door.lua": DOOR, "Scripts/drip.lua": DRIP, "Scenes/Main.scene": scene(),
        "Materials/lamp.material": "base_color = 1 0.75 0.4\nroughness = 1\nemissive = 1 0.6 0.25\nemissive_strength = 3\n",
        "Sounds/musicbox.wav": music_box(), "Sounds/water.wav": water(), "Sounds/drip.wav": drip(),
        "Sounds/step.wav": t.rush(6, 0.14, 0.05, 0.5, lambda at: min(1, at * 20) * (1 - at) ** 3),
    }
    for font in ("Inter-Regular.ttf", "Inter-OFL.txt"):
        with open(os.path.join(g.ROOT, "samples", "Sandbox", "Assets", "Fonts", font), "rb") as fh:
            files[f"Fonts/{font}"] = fh.read()
    for path, data in files.items():
        write(f"Assets/{path}", data)
        g.write(f"Assets/{path}.meta", f"ayana-meta 1\nguid {g.guid('asset', path)}\n")
    os.makedirs(os.path.join(g.OUT, "Assets", "Models"), exist_ok=True)
    shutil.copyfile(EXPLORER, os.path.join(g.OUT, "Assets", "Models", "explorer.glb"))
    g.write("Assets/Models/explorer.glb.meta", f"ayana-meta 1\nguid {g.guid('asset', 'Models/explorer.glb')}\n")
    g.write("project.ayana", "# Ayana project settings (key = value)\nname = Hollow\nstart_scene = Scenes/Main.scene\n"
                             "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {g.OUT}")


if __name__ == "__main__":
    main()
