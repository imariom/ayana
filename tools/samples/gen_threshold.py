#!/usr/bin/env python3
"""Writes the Threshold sample (TODO 5.14, D-365): a cutscene. By night the explorer from The Lost Gate walks up to a great door between fires that
light as they pass, and it opens. Four cameras that move, cut and blend, the doors, the fires, the walk, sounds, events and a title are all tracks of
one timeline. Space skips it; after it, you walk.

    python tools/samples/gen_threshold.py

Writes samples/Threshold/: Scenes/Main.scene, Timelines/opening.timeline, Scripts/, Materials/, Sounds/, and copies Models/explorer.glb from
samples/LostGate and the font from samples/Sandbox. Run it again after changing something here; the output is the same every time.
"""

import io
import math
import os
import random
import shutil
import struct
import wave

import gen_atrium as g
from gen_atrium import aim, look, num, vec

g.OUT = os.environ.get("AYANA_THRESHOLD_OUT") or os.path.join(g.ROOT, "samples", "Threshold")
EXPLORER = os.path.join(g.ROOT, "samples", "LostGate", "Assets", "Models", "explorer.glb")

STONE, DARK, PAVING, BRONZE = (0.3, 0.3, 0.34), (0.16, 0.16, 0.19), (0.24, 0.24, 0.27), (0.42, 0.25, 0.11)
DOOR = -10.0  # where the doors stand, along z

TIMELINE = """length = 15

track = camera
shot = 0 0 Shot Wide
shot = 3.5 0 Shot Side
shot = 7 1.5 Shot Door
shot = 11.5 0 Shot Face
shot = 14 0

track = field Shot Wide : position
key = 0 out 0 7 16
key = 3.5 linear 0 4.6 12.5

track = field Shot Side : position
key = 3.5 linear 3.7 1.1 -0.5
key = 7 linear 3.7 1.1 -6.2

track = field Shot Face : position
key = 11.5 out 1.1 1.9 -12.4
key = 15 linear 0.8 1.6 -11

track = field Explorer : position
key = 0 linear 0 0 6
key = 8 linear 0 0 -6

track = clip Explorer
clip = 0 0 loop Walk
clip = 7.8 0.4 loop Idle
clip = 14 0.3 loop

track = field Left Hinge : rotation
key = 8.8 smooth 0 0 0
key = 12.8 linear 0 105 0

track = field Right Hinge : rotation
key = 8.8 smooth 0 0 0
key = 12.8 linear 0 -105 0

track = field Inner Light : Light.intensity
key = 8.8 smooth 0
key = 12.5 linear 110

track = active Fires 0
active = 1.4 on

track = active Fires 1
active = 3.4 on

track = active Fires 2
active = 5.4 on

track = active Title
active = 12.2 on
active = 14.6 off

track = sound effects
sound = 1.4 0.5 Sounds/flare.wav
sound = 3.4 0.5 Sounds/flare.wav
sound = 5.4 0.5 Sounds/flare.wav
sound = 8.8 0.9 Sounds/door.wav

track = sound music
sound = 11.6 0.6 Sounds/chord.wav

track = event
event = 8.8 doors_move
event = 12.8 doors_open
"""

SHOW = """-- Around the cutscene: Space skips it, and the doors shake the picture as they move.
events.on("doors_move", function()
    camera.shake(0.03, 3.5)
    -- The night's cold colors turn warm. Look Fade says how slowly.
    scene.find("Post Processing").PostProcessing3D.look = "Looks/warm.cube"
end)
events.on("doors_open", function()
    print("The doors are open")
end)
events.on("timeline_finished", function(show)
    print(string.format("The cutscene is over after %.1f seconds", time()))
end)

function on_update(self, dt)
    if self:timeline_playing() and input.pressed("space") then self:finish_timeline() end
end
"""

WALK = """-- Walks with WASD or the arrows, once the cutscene has let go.
properties = { speed = 1.5 }

local mine = false

function on_start(self)
    events.on("timeline_finished", function() mine = true end)
end

function on_update(self, dt)
    if not mine then return end
    local x, z = 0, 0
    if input.down("d") or input.down("right") then x = x + 1 end
    if input.down("a") or input.down("left") then x = x - 1 end
    if input.down("s") or input.down("down") then z = z + 1 end
    if input.down("w") or input.down("up") then z = z - 1 end
    local moving = x ~= 0 or z ~= 0
    local clip = if moving then "Walk" else "Idle"
    if self.Animator3D.clip ~= clip then self:play_clip(clip) end
    if not moving then return end
    local way = vector.normalize(vec(x, 0, z))
    local to = self.position + way * properties.speed * dt
    self.position = vec(math.clamp(to.x, -1.6, 1.6), 0, math.clamp(to.z, -16, 8))
    self:look_at(self.position - way)
end
"""

FOLLOW = """-- The game's own camera, behind the explorer.
local who

function on_start(self)
    who = scene.find("Explorer")
end

function on_late_update(self, dt)
    local to = who.position + vec(0, 2.6, 5.2)
    self.position = self.position + (to - self.position) * math.min(1, dt * 4)
end
"""


def entity(name, *components, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1), parent=None, active=True):
    lines = [f"entity {g.guid(name)} {{"]
    if parent:
        lines.append(f"  parent {g.guid(parent)}")
    return "\n".join(lines + [f'  EntityInfo {{ name "{name}"{"" if active else " active false"} }}',
                              f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"])


def block(name, pos, size, color, roughness=0.9, metallic=0, **more):
    return entity(name, f"  MeshRenderer {{ mesh Cube material {{ baseColor {vec(*color)} roughness {num(roughness)} metallic {num(metallic)} }} }}", pos=pos, scale=size, **more)


def asset(path):
    return f'@{g.guid("asset", path)} "{path}"'


def script(name):
    return (f'  Scripts {{ entries [ {{ id {g.guid("script", name)} language Lua path {asset(f"Scripts/{name}.lua")} className "" enabled true properties [ ] }} ] }}')


def camera(fov, on=True):
    return f"  CameraComponent {{ {'' if on else 'enabled false '}mode Perspective fovYDegrees {num(fov)} farPlane 150 bloomStrength 0.35 }}"


def rect(pos, size, low=(0.5, 0.5), high=None):
    return f"  UiRect {{ anchorMin {vec(*low)} anchorMax {vec(*(high or low))} pivot (0.5 0.5) position {vec(*pos)} size {vec(*size)} }}"


def scene() -> str:
    things = [
        entity("Cutscene", f"  TimelinePlayer {{ timeline {asset('Timelines/opening.timeline')} }}", script("show")),
        entity("Main Camera", camera(50), script("follow"), pos=(0, 2.6, -0.8), rot=look(0, -14)),
        # The shots' cameras are off: only the timeline shows them.
        entity("Shot Wide", camera(45, False), pos=(0, 7, 16), rot=look(0, -13)),
        entity("Shot Side", camera(38, False), pos=(3.7, 1.1, -0.5), rot=look(104, 1)),
        entity("Shot Door", camera(48, False), pos=(0.9, 0.7, -2.6), rot=look(4, 15)),
        entity("Shot Face", camera(36, False), pos=(1.1, 1.9, -12.4), rot=look(170, -5)),
        entity("Explorer", f"  MeshRenderer {{ model {asset('Models/explorer.glb')} material {{ baseColor (1 1 1) }} }}", '  Animator3D { clip "Idle" }', script("walk"),
               pos=(0, 0, 6), rot=(0, 1, 0, 0)),
        block("Ground", (0, -0.55, 0), (60, 1, 60), DARK, 1),
        entity("Moon", "  Light { color (0.55 0.68 1) intensity 1.5 shadowDistance 40 }", rot=aim((-0.5, -0.8, -0.45))),
        entity("Night", "  Environment3D { skyTop (0.01 0.015 0.04) skyHorizon (0.05 0.07 0.13) ambientSky (0.12 0.16 0.3) ambientGround (0.04 0.04 0.06) ambientStrength 1 clouds 0.15 cloudColor (0.12 0.15 0.25) "
                        "fogColor (0.03 0.04 0.08) fogDensity 0.02 }"),
        entity("Post Processing", f"  PostProcessing3D {{ ambientOcclusion 1 contrast 1.06 look {asset('Looks/cold.cube')} lookFade 4 vignette 0.3 }}"),
    ]
    rng = random.Random(5)
    for i in range(13):  # the way there
        z = 8.4 - i * 1.4
        shade = rng.uniform(0.85, 1.12)
        things.append(block(f"Slab {i}", (rng.uniform(-0.04, 0.04), -0.06 + rng.uniform(-0.015, 0.015), z), (3.6, 0.12, 1.34), tuple(c * shade for c in PAVING)))
    # The wall and its doors. Each door hangs on an empty object at its hinge.
    things += [
        block("Wall Left", (-7.2, 3.5, DOOR), (10, 7, 1.2), STONE), block("Wall Right", (7.2, 3.5, DOOR), (10, 7, 1.2), STONE),
        block("Lintel", (0, 5.9, DOOR), (4.4, 2.2, 1.2), STONE), block("Threshold Stone", (0, 0.0, DOOR), (4.4, 0.1, 1.5), PAVING),
        block("Post Left", (-2.35, 2.6, DOOR + 0.4), (0.5, 5.2, 1.0), DARK), block("Post Right", (2.35, 2.6, DOOR + 0.4), (0.5, 5.2, 1.0), DARK),
        block("Crown", (0, 5.3, DOOR + 0.5), (5.6, 0.45, 1.1), DARK),
        entity("Left Hinge", pos=(-2.1, 0, DOOR)), entity("Right Hinge", pos=(2.1, 0, DOOR)),
    ]
    for side, s in (("Left", 1), ("Right", -1)):
        hinge = f"{side} Hinge"
        things.append(block(f"{side} Door", (1.04 * s, 2.45, 0), (2.08, 4.75, 0.22), BRONZE, 0.45, 0.8, parent=hinge))
        for row in range(4):
            things.append(block(f"{side} Panel {row}", (1.04 * s, 0.75 + row * 1.13, 0.13), (1.6, 0.85, 0.08), tuple(c * 0.7 for c in BRONZE), 0.4, 0.8, parent=hinge))
    # What's behind them: a hall, and the light in it.
    things += [
        block("Hall Floor", (0, -0.03, DOOR - 6), (8, 0.1, 11), PAVING), block("Hall Back", (0, 3, DOOR - 11.5), (8, 6.4, 0.6), STONE),
        block("Hall Left", (-4.2, 3, DOOR - 6), (0.6, 6.4, 11.4), STONE), block("Hall Right", (4.2, 3, DOOR - 6), (0.6, 6.4, 11.4), STONE),
        block("Hall Roof", (0, 6.1, DOOR - 6), (9, 0.4, 11.6), STONE),
        entity("Inner Light", "  Light { kind Point color (1 0.78 0.45) intensity 0 range 24 }", pos=(0, 3.2, DOOR - 4)),
        entity("Orb", f"  MeshRenderer {{ mesh Sphere castShadows false materialAsset {asset('Materials/flame.material')} }}", pos=(0, 3.4, DOOR - 7), scale=(0.5, 0.5, 0.5)),
    ]
    # Fires in pairs along the way. Each pair is under one object, which the timeline switches on.
    for pair in range(3):
        z = 3.2 - pair * 3.6
        things.append(entity(f"Fires {pair}", pos=(0, 0, z), active=False))
        for side, x in (("Left", -2.5), ("Right", 2.5)):
            name = f"{side} {pair}"
            things.append(block(f"Stand {name}", (x, 0.55, z), (0.28, 1.1, 0.28), DARK))
            things.append(entity(f"Bowl {name}", f"  MeshRenderer {{ mesh Cylinder material {{ baseColor {vec(*BRONZE)} metallic 0.8 roughness 0.5 }} }}", pos=(x, 1.16, z), scale=(0.62, 0.16, 0.62)))
            things.append(entity(f"Flame {name}", f"  MeshRenderer {{ mesh Sphere castShadows false materialAsset {asset('Materials/flame.material')} }}", "  Light { kind Point color (1 0.55 0.22) intensity 14 range 9 }",
                                 pos=(x, 1.4, 0), scale=(0.2, 0.36, 0.2), parent=f"Fires {pair}"))
    things += [
        entity("Hud", "  UiCanvas { resolution (1280 720) order 0 }"),
        entity("Title", rect((0, -210), (1100, 120)), '  UiText { text "THRESHOLD" size 72 color (1 0.9 0.72 1) align Center verticalAlign Middle shadowColor (0 0 0 0.8) shadowOffset (2 2) }',
               parent="Hud", active=False),
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_threshold.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


def cube(title, grade) -> str:
    """A look as color grading tools write it: what each of 9 x 9 x 9 colors becomes, red changing fastest."""
    size = 9
    rows = [grade(r / (size - 1), g / (size - 1), b / (size - 1)) for b in range(size) for g in range(size) for r in range(size)]
    return (f'TITLE "{title}"\nLUT_3D_SIZE {size}\nDOMAIN_MIN 0.0 0.0 0.0\nDOMAIN_MAX 1.0 1.0 1.0\n\n'
            + "\n".join(" ".join(f"{min(1, max(0, c)):.4f}" for c in row) for row in rows) + "\n")


def tinted(dark, light, colors):
    """Shadows towards one color and lights towards another, and how much of its own color is left."""
    def grade(r, g, b):
        gray = 0.2126 * r + 0.7152 * g + 0.0722 * b
        return [(gray + (c - gray) * colors) * (1 + (d + (l - d) * gray)) for c, d, l in zip((r, g, b), dark, light)]
    return grade


RATE = 22050


def wav(samples) -> bytes:
    peak = max(abs(s) for s in samples)
    data = io.BytesIO()
    with wave.open(data, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(round(s / peak * 26000))) for s in samples))
    return data.getvalue()


def rush(seed, seconds, low, high, shape) -> bytes:
    """Noise between two smoothings, 0 to 1 (1: all of it), as loud as `shape` of 0 to 1 says."""
    rng, a, b, out = random.Random(seed), 0.0, 0.0, []
    count = int(RATE * seconds)
    for i in range(count):
        n = rng.uniform(-1, 1)
        a += (n - a) * high
        b += (n - b) * low
        out.append((a - b) * shape(i / count))
    return wav(out)


def chord() -> bytes:
    count = int(RATE * 3.4)
    return wav([sum(math.sin(2 * math.pi * f * i / RATE) / (k + 1) for k, f in enumerate((146.8, 220.0, 293.7, 370.0, 587.3))) * min(1, i / 9000) * (1 - i / count) ** 1.4 for i in range(count)])


def write(path, data) -> None:
    if isinstance(data, str):
        return g.write(path, data)
    full = os.path.join(g.OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "wb") as fh:
        fh.write(data)


def main() -> None:
    files = {
        "Scripts/show.lua": SHOW, "Scripts/walk.lua": WALK, "Scripts/follow.lua": FOLLOW, "Timelines/opening.timeline": TIMELINE, "Scenes/Main.scene": scene(),
        "Materials/flame.material": "base_color = 1 0.6 0.25\nroughness = 1\nemissive = 1 0.36 0.07\nemissive_strength = 3.5\n",
        "Looks/cold.cube": cube("Cold night", tinted((-0.3, -0.05, 0.3), (0.02, 0.0, 0.0), 0.8)),
        "Looks/warm.cube": cube("Warm hall", tinted((0.12, 0.0, -0.12), (0.12, 0.03, -0.18), 1.12)),
        "Sounds/door.wav": rush(3, 4.2, 0.004, 0.03, lambda t: min(1, t * 8) * (1 - t) ** 0.5 * (0.75 + 0.25 * math.sin(t * 90))),
        "Sounds/flare.wav": rush(4, 0.9, 0.02, 0.25, lambda t: min(1, t * 14) * (1 - t) ** 2.5),
        "Sounds/chord.wav": chord(),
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
    g.write("project.ayana", "# Ayana project settings (key = value)\nname = Threshold\nstart_scene = Scenes/Main.scene\n"
                             "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {g.OUT}")


if __name__ == "__main__":
    main()
