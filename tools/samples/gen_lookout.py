#!/usr/bin/env python3
"""Writes the Lookout sample (TODO 5.18, D-369): a cabin in the hills, where a day takes four minutes and the weather changes by itself. Rain stays off the
porch, puddles gather on the stones, snow covers the roof, and the lamps are lit at night.

    python tools/samples/gen_lookout.py

Writes samples/Lookout/: Scenes/Main.scene, Scripts/, Materials/, Sounds/, and copies Models/explorer.glb from samples/LostGate and the font from
samples/Sandbox. Run it again after changing something here; the output is the same every time.
"""

import math
import os
import random
import shutil

import gen_atrium as g
import gen_hollow as h
import gen_threshold as t
import kit
from gen_atrium import look, num, vec
from gen_threshold import EXPLORER, RATE, asset, entity, rect, script, wav, write

g.OUT = os.environ.get("AYANA_LOOKOUT_OUT") or os.path.join(g.ROOT, "samples", "Lookout")

GRASS, STONE, WOOD, DARK, ROOF, PINE = (0.16, 0.24, 0.09), (0.36, 0.35, 0.33), (0.4, 0.25, 0.14), (0.2, 0.12, 0.07), (0.28, 0.13, 0.1), (0.07, 0.18, 0.09)

WEATHER = """-- Changes the weather every so often, until you choose with 1 to 7. The Weather and Time component does the rest.
properties = { every = 22 }

local kinds = { "Clear", "Cloudy", "Overcast", "Fog", "Rain", "Storm", "Snow" }
local round = { "Rain", "Storm", "Cloudy", "Fog", "Clear", "Snow", "Overcast" }
local at, waited, mine, was = 0, 0, false, 0
local rain, thunder, words

function on_start(self)
    rain, thunder, words = scene.find("Rain Sound"), scene.find("Thunder"), scene.find("Hint")
end

local function become(self, kind)
    self.Weather.kind = kind
    print("Weather: " .. kind)
end

function on_update(self, dt)
    local w = self.Weather
    for i, kind in kinds do
        if input.pressed(tostring(i)) then
            mine = true
            become(self, kind)
        end
    end
    waited = waited + dt
    if not mine and waited > properties.every then
        at, waited = at % #round + 1, 0
        become(self, round[at])
    end
    rain.AudioSource.volume = w.raining * 0.7
    if w.flash > 0.5 and was <= 0.5 then -- the light first, then the thunder
        timer.after(0.4 + math.random() * 1.5, function()
            thunder.AudioSource.pitch = 0.75 + math.random() * 0.4
            thunder:play_sound()
        end)
    end
    was = w.flash
    words.UiText.text = string.format("%02d:%02d  %s\\n1 to 7: the weather. WASD: walk", math.floor(w.hour), math.floor(w.hour % 1 * 60), tostring(w.kind))
end
"""

LAMP = """-- Lit when it gets dark, and in the worst weather.
properties = { bright = 14 }

local sky

function on_start(self)
    sky = scene.find("Weather")
end

function on_update(self, dt)
    local w = sky.Weather
    local wanted = if w.daylight < 0.45 or w.raining > 0.8 then properties.bright else 0
    self.Light.intensity = self.Light.intensity + (wanted - self.Light.intensity) * math.min(1, dt * 3)
end
"""

MUD = """-- Mud on the explorer from walking in the rain (D-460). Each step leaves a splash on the legs or the coat: a copy of "Mud Splash", a decal that is On
-- Character, so it stays on the skin as the legs move. Once the rain is over they dry and fade, the oldest first.
properties = { most = 14 }

local splashes, step, dry, sky, splash = {}, 0, 0, nil, nil

function on_start(self)
    sky, splash = scene.find("Weather"), scene.find("Mud Splash")
end

local function add(self)
    local around, high = math.random() * math.pi * 2, 0.08 + math.random() ^ 2 * 0.55
    local middle = self.position + vec(0, high, 0)
    local one = scene.spawn(splash, middle + vec(math.cos(around), 0, math.sin(around)) * 0.3) -- next to its template: under the explorer
    one:look_at(middle) -- it falls along its -Z, onto the explorer
    local wide = 0.12 + math.random() * 0.16
    one.Decal.size = vec(wide, wide, 0.56)
    table.insert(splashes, one)
end

function on_update(self, dt)
    local wet = sky.Weather.raining
    local v = self.CharacterController3D.velocity
    step = step - dt
    if wet > 0.3 and v.x * v.x + v.z * v.z > 1 and self.position.z > 0.9 and step <= 0 then
        step = 0.42
        if #splashes < properties.most then add(self) end
    end
    dry = if wet < 0.05 then dry + dt else 0
    if dry > 1.5 and #splashes > 0 then
        local old = table.remove(splashes, 1)
        tween.to(old, "Decal.color.a", 0, 1.5, { on_done = function() old:destroy() end })
        dry = 0
    end
end
"""

FOLLOW = """-- The camera, before the porch: it goes along with the explorer, slowly.
local who, from

function on_start(self)
    who, from = scene.find("Explorer"), self.position
end

function on_late_update(self, dt)
    local to = from + vec(who.position.x * 0.45, 0, (who.position.z - 2) * 0.35)
    self.position = self.position + (to - self.position) * math.min(1, dt * 1.5)
end
"""

WALK = h.WALK.replace("to the music box and to the spring, until", "off the porch and back, until").replace(
    h.WALK[h.WALK.index("local round = {"):h.WALK.index("local at, waited")],
    """local round = {
    { x = -0.6, z = -0.6, wait = 6, says = "Under the porch" }, { x = -0.6, z = 3.4 }, { x = 3.4, z = 4.2, wait = 4, says = "In the open" }, { x = -3.2, z = 4.4 }, { x = -0.6, z = 3.4 },
}
""")


def scripts(*names):
    """One component with them all."""
    return "  Scripts { entries [ " + " ".join(e[e.index("{ id"):e.rindex(" ] }")] for e in map(script, names)) + " ] }"


def box(name, pos, size, color, roughness=0.9, *more, **where):
    return h.solid(name, pos, size, color, roughness, *more, **where)


def lamp(name, pos, reach):
    return entity(name, f"  MeshRenderer {{ mesh Sphere castShadows false materialAsset {asset('Materials/lamp.material')} }}",
                  f"  Light {{ kind Point color (1 0.66 0.34) intensity 0 range {num(reach)} }}", script("lamp"), pos=pos, scale=(0.2, 0.2, 0.2))


def scene() -> str:
    things = [
        entity("Main Camera", "  CameraComponent { mode Perspective fovYDegrees 48 farPlane 300 bloomStrength 0.3 }", script("follow"), pos=(1.2, 2.5, 10.4), rot=look(4, -8)),
        entity("Weather", "  Weather { hour 9 dayLength 4 changeTime 6 soakTime 8 dryTime 25 noonHeight 48 sunTurn -35 trackDepth 0.1 }", script("weather")),
        entity("Sun", "  Light { color (1 0.95 0.86) intensity 2.6 shadowDistance 45 }"),
        entity("Sky", "  Environment3D { clouds 0.25 fogDensity 0.004 sunShafts 0.5 }"),
        entity("Post Processing", "  PostProcessing3D { ambientOcclusion 1 screenReflections 0.8 autoExposure true autoRange 1.2 vignette 0.2 }"),
        entity("Explorer", f"  MeshRenderer {{ model {asset('Models/explorer.glb')} material {{ baseColor (1 1 1) }} }}", '  Animator3D { clip "Idle" }',
               "  Collider3D { shape Capsule radius 0.27 height 1.3 offset (0 0.65 0) friction 0 }", "  CharacterController3D { }", h.sound("step", 4, 20, 0.4, " playOnStart false"), scripts("walk", "mud"),
               pos=(-0.6, 0.35, -0.6), rot=(0, 1, 0, 0)),
        entity("Mud Splash", f"  Decal {{ material {asset('Materials/mud.material')} size (0.2 0.2 0.56) cover 0.8 maxAngle 80 onCharacter true }}", parent="Explorer", active=False),
        box("Ground", (0, -0.52, 0), (160, 1, 160), GRASS, 1),
        # The cabin: a room, its floor going on as the porch, and a roof over both.
        box("Porch", (0, 0.12, -1.2), (8, 0.26, 3.4), DARK, 0.8), box("Step", (-0.6, 0.02, 0.75), (2, 0.2, 0.6), DARK, 0.8),
        box("Front Left", (-2.75, 1.55, -3), (2.5, 2.7, 0.25), WOOD), box("Front Right", (2.2, 1.55, -3), (3.6, 2.7, 0.25), WOOD), box("Over Door", (-0.55, 2.62, -3), (1.9, 0.56, 0.25), WOOD),
        box("Door", (-0.55, 1.3, -3.02), (1.8, 2.1, 0.12), (0.45, 0.12, 0.08), 0.5), box("Left", (-4, 1.55, -5), (0.25, 2.7, 4), WOOD), box("Right", (4, 1.55, -5), (0.25, 2.7, 4), WOOD), box("Back", (0, 1.55, -7), (8.2, 2.7, 0.25), WOOD),
        entity("Window", f"  MeshRenderer {{ mesh Cube castShadows false materialAsset {asset('Materials/window.material')} }}", pos=(2.2, 1.65, -2.86), scale=(1.5, 1, 0.06)),
        box("Roof Front", (0, 3.45, -1.75), (9.2, 0.16, 5.1), ROOF, 0.85, rot=g.turn((1, 0, 0), 17)), box("Roof Back", (0, 3.45, -6.55), (9.2, 0.16, 5.1), ROOF, 0.85, rot=g.turn((1, 0, 0), -17)),
        box("Bench", (2.4, 0.62, -2.3), (1.8, 0.1, 0.5), WOOD, 0.7), box("Bench Left", (1.7, 0.42, -2.3), (0.1, 0.35, 0.45), DARK), box("Bench Right", (3.1, 0.42, -2.3), (0.1, 0.35, 0.45), DARK),
        box("Crate", (-3, 0.6, -2.2), (0.7, 0.7, 0.7), (0.5, 0.35, 0.2), 0.8, rot=g.turn((0, 1, 0), 18)),
        entity("Barrel", "  MeshRenderer { mesh Cylinder material { baseColor (0.16 0.2 0.24) roughness 0.4 metallic 0.8 } }", "  Collider3D { shape Capsule }", pos=(4.7, 0.45, 0.4), scale=(0.7, 0.9, 0.7)),
        box("Lamp Post", (5.4, 1.25, 3.6), (0.12, 2.5, 0.12), (0.06, 0.06, 0.07), 0.4), lamp("Yard Lamp", (5.4, 2.6, 3.6), 13), lamp("Porch Lamp", (-1.9, 2.5, -1.4), 9),
        # A pane of glass before the yard, in the open: rain runs down it (D-446).
        entity("Glass", f"  MeshRenderer {{ mesh Cube castShadows false materialAsset {asset('Materials/glass.material')} }}", "  Collider3D { size (1 1 1) }", pos=(3.1, 1.0, 6.1), scale=(1.7, 1.7, 0.03)),
        box("Glass Left", (2.2, 0.95, 6.1), (0.1, 1.9, 0.1), DARK, 0.6), box("Glass Right", (4, 0.95, 6.1), (0.1, 1.9, 0.1), DARK, 0.6), box("Glass Sill", (3.1, 0.12, 6.1), (1.7, 0.08, 0.1), DARK, 0.6),
        entity("Rain Sound", f"  AudioSource {{ clip {asset('Sounds/rain.wav')} volume 0 loop true }}"),
        entity("Thunder", f"  AudioSource {{ clip {asset('Sounds/thunder.wav')} volume 0.8 playOnStart false }}"),
        entity("Hud", "  UiCanvas { resolution (1280 720) order 0 }"),
        entity("Hint", rect((0, -46), (1100, 60), (0.5, 1)), '  UiText { text "" size 20 color (1 1 1 0.85) align Center verticalAlign Middle shadowColor (0 0 0 0.8) shadowOffset (1 1) }', parent="Hud"),
    ]
    for x in (-3.8, -1.7, 0.6, 3.8):
        things.append(box(f"Post {x}", (x, 1.45, 0.3), (0.16, 2.5, 0.16), DARK, 0.8))
    rng = random.Random(21)
    for i in range(9): # the stones of the yard, not quite level in color
        for k in range(5):
            shade = rng.uniform(0.8, 1.15)
            things.append(t.block(f"Stone {i} {k}", (-5.2 + i * 1.3, 0.0, 1.8 + k * 1.05), (1.24, 0.06, 0.99), tuple(c * shade for c in STONE), 0.85))
    for i in range(46): # pines on the hillside, in a ring that leaves the view open
        a, far = rng.uniform(math.radians(-150), math.radians(-30)), rng.uniform(13, 46)
        x, z, tall = math.cos(a) * far * 1.25, math.sin(a) * far, rng.uniform(4, 8)
        shade = rng.uniform(0.75, 1.3)
        things.append(entity(f"Trunk {i}", f"  MeshRenderer {{ mesh Cylinder material {{ baseColor {vec(*DARK)} roughness 1 }} }}", pos=(x, 0.6, z), scale=(0.3, 1.4, 0.3)))
        for n in range(3):
            wide = tall * (0.42 - n * 0.1)
            things.append(entity(f"Pine {i} {n}", f"  MeshRenderer {{ mesh Cone material {{ baseColor {vec(*(c * shade for c in PINE))} roughness 1 }} }}",
                                 pos=(x, 1 + tall * (0.2 + n * 0.24), z), scale=(wide, tall * 0.42, wide)))
    for i in range(14): # hills behind them
        a, far = math.radians(-165 + i * 11.5), rng.uniform(70, 78)
        wide = rng.uniform(38, 60)
        things.append(entity(f"Hill {i}", "  MeshRenderer { mesh Sphere material { baseColor (0.13 0.2 0.1) roughness 1 } }", pos=(math.cos(a) * far, -4, math.sin(a) * far), scale=(wide, rng.uniform(22, 44), wide * 0.8)))
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_lookout.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


def rain() -> bytes:
    """Four seconds of rain, looping: hiss without its lowest part, and many small drops."""
    rng, count, over = random.Random(3), int(RATE * 4), 4000
    hiss, a, b = [], 0.0, 0.0
    for _ in range(count + over):
        a += (rng.uniform(-1, 1) - a) * 0.45
        b += (a - b) * 0.04
        hiss.append(a - b)
    out = [hiss[i] if i >= over else hiss[i] * i / over + hiss[count + i] * (1 - i / over) for i in range(count)]
    for _ in range(700):
        start, f, loud = rng.randrange(count), rng.uniform(1800, 5200), rng.uniform(0.1, 0.7)
        for i in range(int(RATE * 0.006)):
            out[(start + i) % count] += loud * math.exp(-i / RATE * 700) * math.sin(2 * math.pi * f * i / RATE)
    return wav(out)


def mud() -> bytes:
    """A splash, in white: a blot with an uneven edge, and drops around it."""
    rng, size = random.Random(12), 128
    waves = [(rng.randrange(3, 12), rng.uniform(0, 6.28), rng.uniform(0.02, 0.07)) for _ in range(6)]
    drops = [(rng.uniform(0, 6.28), rng.uniform(0.5, 0.88), rng.uniform(0.03, 0.09)) for _ in range(16)]

    def pixel(x, y):
        u, v = (x + 0.5) / size * 2 - 1, (y + 0.5) / size * 2 - 1
        a = math.atan2(v, u)
        inside = 0.42 + sum(k * math.sin(n * a + by) for n, by, k in waves) - math.hypot(u, v)
        for at, far, r in drops:
            inside = max(inside, r - math.hypot(u - math.cos(at) * far, v - math.sin(at) * far))
        return 255, 255, 255, round(255 * min(1, max(0, inside * 24)))

    return kit.png(size, size, pixel)


def thunder() -> bytes:
    """A crack, then rolling that gets lower and fades over four seconds."""
    rng, a, b, out = random.Random(9), 0.0, 0.0, []
    for i in range(int(RATE * 4)):
        s = i / RATE
        n = rng.uniform(-1, 1)
        a += (n - a) * (0.02 + 0.2 * math.exp(-s * 5))
        b += (a - b) * 0.15
        roll = 0.55 + 0.45 * math.sin(2 * math.pi * (0.9 * s + 0.35 * math.sin(3.1 * s)))
        out.append((b * roll * math.exp(-s * 0.9) * 3 + a * math.exp(-s * 9)) * min(1, i / 60) * min(1, (4 - s) * 2))
    return wav(out)


def main() -> None:
    files = {
        "Scripts/walk.lua": WALK, "Scripts/follow.lua": FOLLOW, "Scripts/weather.lua": WEATHER, "Scripts/lamp.lua": LAMP, "Scripts/mud.lua": MUD, "Scenes/Main.scene": scene(),
        "Materials/lamp.material": "base_color = 1 0.85 0.6\nroughness = 1\nemissive = 1 0.7 0.35\nemissive_strength = 1.5\n",
        "Materials/glass.material": "base_color = 0.75 0.88 0.92\nroughness = 0.05\nrain_drops = 1\nblend = transparent\nopacity = 0.12\n",
        "Materials/window.material": "base_color = 0.05 0.05 0.05\nroughness = 0.1\nemissive = 1 0.6 0.25\nemissive_strength = 0.35\n",
        "Materials/mud.png": mud(),
        "Materials/mud.material": "base_color = 0.1 0.055 0.028\nbase_color_texture = Materials/mud.png\nroughness = 0.35\nblend = transparent\n",
        "Sounds/rain.wav": rain(), "Sounds/thunder.wav": thunder(),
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
    g.write("project.ayana", "# Ayana project settings (key = value)\nname = Lookout\nstart_scene = Scenes/Main.scene\n"
                             "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {g.OUT}")


if __name__ == "__main__":
    main()
