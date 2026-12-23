#!/usr/bin/env python3
"""Writes the Highland sample (TODO 5.16, D-367): a landscape. The explorer from The Lost Gate walks a trail around a lake between mountains, on one Terrain
whose grass, rock, snow and gravel are painted on it. Their steps sound like what they walk on, and the camera stays above the ground.

    python tools/samples/gen_highland.py

Writes samples/Highland/: Terrain/valley.terrain and its pictures, Scenes/Main.scene, Scripts/, Sounds/, and copies Models/explorer.glb from
samples/LostGate and the font from samples/Sandbox. Run it again after changing something here; the output is the same every time.
"""

import math
import os
import random
import shutil
import struct
import zlib

import gen_atrium as g
import gen_threshold as t
from gen_atrium import SIZE, aim, look, num, vec
from gen_threshold import EXPLORER, asset, entity, rect, script, write

g.OUT = os.environ.get("AYANA_HIGHLAND_OUT") or os.path.join(g.ROOT, "samples", "Highland")

CHUNKS, SIDE, UP, DOWN = 4, 256.0, 80.0, 20.0  # as in the Terrain component: 64 squares a chunk, units along a side, above and below
POINTS = CHUNKS * 64 + 1

# The trail: a round, wide of the lake.
TRAIL = [(46, 4), (44, 20), (35, 34), (20, 45), (3, 50), (-15, 47), (-30, 38), (-41, 24), (-47, 7), (-46, -11), (-38, -28), (-25, -41), (-8, -48), (10, -47), (26, -39), (38, -26), (45, -11)]


def tiled(seed, cells, stretch=1):
    """Smooth noise from 0 to 1 that repeats after 1."""
    rng = random.Random(seed)
    down = max(1, cells // stretch)
    grid = [[rng.random() for _ in range(cells)] for _ in range(down)]

    def at(u, v):
        x, y = u * cells, v * down
        i, j = int(x), int(y)
        a, b = x - i, y - j
        a, b = a * a * (3 - 2 * a), b * b * (3 - 2 * b)
        i0, i1, j0, j1 = i % cells, (i + 1) % cells, j % down, (j + 1) % down
        return (grid[j0][i0] * (1 - a) + grid[j0][i1] * a) * (1 - b) + (grid[j1][i0] * (1 - a) + grid[j1][i1] * a) * b
    return at


def step(a, b, v):
    s = max(0.0, min(1.0, (v - a) / (b - a)))
    return s * s * (3 - 2 * s)


def mix(a, b, s):
    return a + (b - a) * s


# --- The ground (only +, -, *, / and roots: the same numbers on every system) ---

def from_trail(x, z):
    """How far the trail is, and how far around it that place on it is, from 0 to its number of points."""
    best, where = 1e9, 0.0
    for i, (ax, az) in enumerate(TRAIL):
        bx, bz = TRAIL[(i + 1) % len(TRAIL)]
        dx, dz = bx - ax, bz - az
        s = max(0.0, min(1.0, ((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz)))
        ex, ez = x - ax - dx * s, z - az - dz * s
        d = ex * ex + ez * ez
        if d < best:
            best, where = d, i + s
    return math.sqrt(best), where


def valley():
    """Heights in units, and each point's weights: grass, rock, snow, gravel."""
    octaves = [tiled(100 + i, 5 * 2 ** i) for i in range(6)]

    def wild(x, z):
        u, v, sum_, part, ridge_before = x / SIDE + 0.5, z / SIDE + 0.5, 0.0, 1.0, 1.0
        soft = 0.0
        for i, n in enumerate(octaves):
            value = n(min(u, 0.99999), min(v, 0.99999))
            ridge = 1 - abs(value * 2 - 1)
            sum_ += ridge * ridge * ridge_before * part
            soft += (value - 0.5) * part
            ridge_before = min(1.0, ridge * 1.3)
            part *= 0.48
        away = math.sqrt(x * x + z * z) + soft * 16
        mountain = step(52, 128, away)
        lake = 1 - step(16, 40, away)
        return 3.2 + soft * 3.4 - lake * 11 + mountain * (14 + sum_ * 42)
    level = [mix(wild(x, z), 3.4, 0.45) for x, z in TRAIL]
    heights, near = [], []
    for j in range(POINTS):
        for i in range(POINTS):
            x, z = (i / (POINTS - 1) - 0.5) * SIDE, (j / (POINTS - 1) - 0.5) * SIDE
            h, d = wild(x, z), 99.0
            if 20 < math.sqrt(x * x + z * z) < 64:
                d, where = from_trail(x, z)
                k = int(where)
                along = where - k
                flat = mix(level[k % len(level)], level[(k + 1) % len(level)], along * along * (3 - 2 * along))
                h = mix(flat, h, step(1.6, 8, d))
            heights.append(h)
            near.append(d)
    patchy, spots = tiled(7, 23), tiled(8, 61)
    layers = []
    for j in range(POINTS):
        for i in range(POINTS):
            def at(a, b):
                return heights[max(0, min(POINTS - 1, b)) * POINTS + max(0, min(POINTS - 1, a))]
            apart = SIDE / (POINTS - 1) * 2
            dx, dz, h = (at(i + 1, j) - at(i - 1, j)) / apart, (at(i, j + 1) - at(i, j - 1)) / apart, at(i, j)
            u, v = i / POINTS, j / POINTS
            uneven = patchy(u, v) - 0.5 + (spots(u, v) - 0.5) * 0.6
            steep = math.sqrt(dx * dx + dz * dz)
            rock = step(0.55, 0.85, steep + uneven * 0.3)
            snow = step(27, 35, h + uneven * 16) * (1 - step(1.1, 1.5, steep))
            gravel = max(1 - step(0.9, 2.1, near[j * POINTS + i] + uneven * 0.9), 1 - step(0.2, 1.1, h + uneven * 0.8))
            left, out = 1.0, [0.0] * 4
            for layer, much in ((3, gravel), (2, snow), (1, rock), (0, 1.0)):
                out[layer] = left * much
                left -= out[layer]
            whole = [int(w * 255 + 0.5) for w in out]
            whole[whole.index(max(whole))] += 255 - sum(whole)
            layers.append(whole)
    return heights, layers


def terrain_file(heights, layers) -> bytes:
    """As engine/assets/src/Terrain.cpp writes it."""
    steps, before = [], 0
    for h in heights:
        v = max(0, min(65535, int((h + DOWN) / (UP + DOWN) * 65535 + 0.5)))
        steps.append((v - before) & 0xFFFF)
        before = v
    planes = bytes(s & 0xFF for s in steps) + bytes(s >> 8 for s in steps) + b"".join(bytes(w[k] for w in layers) for k in range(4))
    return b"AYTERR1\n" + struct.pack("<I", CHUNKS) + zlib.compress(planes, 9)


def height_at(heights, x, z):
    u, v = (x / SIDE + 0.5) * (POINTS - 1), (z / SIDE + 0.5) * (POINTS - 1)
    i, j = int(u), int(v)
    a, b = u - i, v - j
    def h(p, q):
        return heights[q * POINTS + p]
    return mix(mix(h(i, j), h(i + 1, j), a), mix(h(i, j + 1), h(i + 1, j + 1), a), b)


# --- Pictures that repeat: a color, and how high each pixel is for its normal map ---

def picture(name, color, bumps):
    rows, h = bytearray(), []
    for y in range(SIZE):
        line = []
        for x in range(SIZE):
            c, high = color(x / SIZE, y / SIZE)
            rows += bytes(max(0, min(255, int(v * 255 + 0.5))) for v in c) + b"\xff"
            line.append(high * bumps)
        h.append(line)
    write(f"Assets/Terrain/{name}.png", g.png(SIZE, SIZE, bytes(rows)))
    g.write(f"Assets/Terrain/{name}.png.meta", f"ayana-meta 1\nguid {g.guid('asset', f'Terrain/{name}.png')}\n")
    write(f"Assets/Terrain/{name}_normal.png", g.png(SIZE, SIZE, g.heights_to_normals(h)))
    g.write(f"Assets/Terrain/{name}_normal.png.meta", f"ayana-meta 1\nguid {g.guid('asset', f'Terrain/{name}_normal.png')}\ntexture.kind normal_map\n")


def shade(dark, light, s):
    return tuple(mix(a, b, s) for a, b in zip(dark, light))


def pictures():
    a, b, c, d = tiled(1, 6), tiled(2, 40), tiled(3, 110, 4), tiled(4, 128)

    def grass(u, v):
        blades, clumps = c(u, v) * 0.6 + d(u, v) * 0.4, b(u, v)
        s = blades * 0.6 + clumps * 0.4
        dry = step(0.5, 0.85, a(u, v))
        return shade(shade((0.16, 0.22, 0.07), (0.42, 0.5, 0.2), s), shade((0.27, 0.25, 0.1), (0.58, 0.54, 0.28), s), dry * 0.55), s
    e, f, h = tiled(11, 5), tiled(12, 17), tiled(13, 52)

    def rock(u, v):
        beds = v * 7 + e(u, v) * 1.6 + f(u, v) * 0.5  # layers of stone, bent, each with an edge
        bed = beds - int(beds)
        ledge = step(0, 0.25, bed) * (1 - bed * 0.5)
        s = ledge * 0.4 + f(u, v) * 0.25 + h(u, v) * 0.2 + d(u, v) * 0.15
        return shade((0.2, 0.19, 0.19), (0.58, 0.56, 0.53), s * (0.75 + 0.25 * e(u, v))), s

    def snow(u, v):
        s = a(u, v) * 0.6 + b(u, v) * 0.3 + d(u, v) * 0.1
        return shade((0.8, 0.85, 0.93), (0.98, 0.99, 1.0), s), s
    rng = random.Random(21)
    stones = [(rng.random(), rng.random(), rng.uniform(0.012, 0.04), rng.random()) for _ in range(420)]
    cells = {}
    for n, (x, y, r, _) in enumerate(stones):
        for i in range(-1, 2):
            for j in range(-1, 2):
                cells.setdefault(((int(x * 16) + i) % 16, (int(y * 16) + j) % 16), []).append(n)

    def gravel(u, v):
        s, tone = 0.25 * d(u, v), 0.25
        for n in cells.get((int(u * 16), int(v * 16)), ()):
            x, y, r, light = stones[n]
            dx, dy = abs(u - x), abs(v - y)
            dx, dy = min(dx, 1 - dx), min(dy, 1 - dy)
            k = 1 - (dx * dx + dy * dy) / (r * r)
            if k > 0 and 0.3 + k * 0.7 > s:
                s, tone = 0.3 + k * 0.7, 0.35 + light * 0.6
        return shade((0.24, 0.19, 0.14), (0.68, 0.61, 0.52), tone * 0.7 + s * 0.3), s
    picture("grass", grass, 1.0)
    picture("rock", rock, 1.8)
    picture("snow", snow, 0.8)
    picture("gravel", gravel, 1.4)


WALK = """-- Walks the trail by itself, and once a round through the grass beside it, until you take over with WASD or the arrows. The steps ask the ground what they're on.
properties = { speed = 3.2 }

local trail = { %s }
local tone = { Grass = 0.75, Rock = 1.25, Snow = 0.55, Gravel = 1 }
local at, step, mine, ground, on, seen, view = 2, 0, false, nil, "", nil, nil -- it starts at the first

function on_start(self)
    ground, view = scene.find("Valley"), scene.find("Main Camera")
end

local function keys()
    local x, z = 0, 0
    if input.down("d") or input.down("right") then x = x + 1 end
    if input.down("a") or input.down("left") then x = x - 1 end
    if input.down("s") or input.down("down") then z = z + 1 end
    if input.down("w") or input.down("up") then z = z - 1 end
    if x == 0 and z == 0 then return nil end
    local ahead = view.forward -- as the camera sees it
    local way = vector.normalize(vec(ahead.x, 0, ahead.z))
    return vec(-way.z * x - way.x * z, 0, way.x * x - way.z * z)
end

local function onward(self)
    local to = trail[at] - self.position
    if to.x * to.x + to.z * to.z < 1 then at = at %% #trail + 1 end
    return vec(to.x, 0, to.z)
end

function on_update(self, dt)
    local way = keys()
    if way then mine = true end
    if not mine then way = onward(self) end
    local body = self.CharacterController3D
    way = if way then vector.normalize(way) else vec(0, 0, 0)
    body.velocity = vec(way.x * properties.speed, body.velocity.y, way.z * properties.speed)
    local moving = way.x ~= 0 or way.z ~= 0
    local clip = if moving then "Walk" else "Idle"
    if self.Animator3D.clip ~= clip then self:play_clip(clip) end
    if not moving then return end
    self:look_at(self.position - way)
    step = step - dt
    if step > 0 then return end
    step = 0.36
    on = ground:terrain_layer(self.position)
    if on ~= seen then
        print("On " .. on)
        seen = on
    end
    self.AudioSource.pitch = (tone[on] or 1) * (0.92 + math.random() * 0.16)
    self:play_sound()
end
"""

FOLLOW = """-- The camera behind the explorer, never under the ground.
properties = { back = 7.5, up = 3 }

local who, ground, turn

function on_start(self)
    who, ground = scene.find("Explorer"), scene.find("Valley")
    turn = -who.forward
end

function on_late_update(self, dt)
    -- The model walks backwards to where it looks, so its own forward points to the camera.
    turn = vector.normalize(turn + (-who.forward - turn) * math.min(1, dt * 1.2))
    local at = who.position - turn * properties.back + vec(0, properties.up, 0)
    local floor = ground:terrain_point(at)
    if floor and at.y < floor.y + 1.2 then at = vec(at.x, floor.y + 1.2, at.z) end
    self.position = self.position + (at - self.position) * math.min(1, dt * 4)
    self:look_at(who.position + vec(0, 1.9, 0) + turn * 2)
end
"""

LAYERS = (("Grass", "grass", 5, 0.95), ("Rock", "rock", 9, 0.8), ("Snow", "snow", 8, 0.55), ("Gravel", "gravel", 3, 0.9))


# What grows there (D-368): name, shape, color, tip color, layer, to a square unit, height, variation, how far it's drawn, whether it leans with the ground.
PLANTS = (("Grass", "Grass", (0.24, 0.4, 0.1), (0.52, 0.66, 0.22), "Grass", 8, 0.42, 0.5, 90, 1),
          ("Tall Grass", "Grass", (0.33, 0.42, 0.14), (0.78, 0.72, 0.36), "Grass", 0.35, 0.8, 0.4, 85, 0),
          ("Daisies", "Flower", (0.26, 0.42, 0.14), (0.97, 0.96, 0.9), "Grass", 0.4, 0.4, 0.3, 60, 0),
          ("Poppies", "Flower", (0.26, 0.42, 0.14), (0.86, 0.16, 0.09), "Grass", 0.16, 0.5, 0.3, 60, 0))


def foliage() -> str:
    kinds = " ".join(f'{{ name "{n}" shape {shape} color {vec(*c)} tipColor {vec(*t)} growsOn "{on}" density {num(d)} size {num(h)} variation {num(v)} distance {num(far)}{" leans true" if leans else ""} }}'
                     for n, shape, c, t, on, d, h, v, far, leans in PLANTS)
    return f"  Foliage {{ kinds [ {kinds} ] wind (4 0 1.5) gusts 0.6 }}"


def scene(heights, layers) -> str:
    def layer(name, file, size, rough):
        return (f'{{ name "{name}" texture {asset(f"Terrain/{file}.png")} normalMap {asset(f"Terrain/{file}_normal.png")} size {num(size)} roughness {num(rough)} }}')
    start = TRAIL[0]
    y = height_at(heights, *start)
    things = [
        entity("Main Camera", "  CameraComponent { mode Perspective fovYDegrees 55 farPlane 600 bloomStrength 0.25 }", script("follow"), pos=(start[0] + 3, y + 4, start[1] - 7), rot=look(180, -10)),
        entity("Valley", f"  Terrain3D {{ asset {asset('Terrain/valley.terrain')} size {vec(SIDE, SIDE)} height {num(UP)} depth {num(DOWN)} layers [ {' '.join(layer(*l) for l in LAYERS)} ] blend 0.3 variation 0.16 }}",
               "  Collider3D { shape Terrain friction 0.8 }", foliage()),
        entity("Explorer", f"  MeshRenderer {{ model {asset('Models/explorer.glb')} material {{ baseColor (1 1 1) }} }}", '  Animator3D { clip "Walk" }',
               "  Collider3D { shape Capsule radius 0.27 height 1.3 offset (0 0.65 0) friction 0 }", "  CharacterController3D { maxSlope 48 }",
               f"  AudioSource {{ clip {asset('Sounds/step.wav')} volume 0.5 space Position3D nearDistance 6 farDistance 40 playOnStart false }}", script("walk"),
               pos=(start[0], y + 0.1, start[1])),
        entity("Lake", "  Water3D { size (100 100) resolution 64 material { baseColor (0.05 0.16 0.2) roughness 0.04 metallic 0 } opacity 0.86 }", pos=(0, 0, 0)),
        entity("Sun", "  Light { color (1 0.9 0.74) intensity 3.2 shadowDistance 130 }", rot=aim((-0.45, -0.75, 0.5))),
        entity("Sky", "  Environment3D { skyTop (0.16 0.36 0.68) skyHorizon (0.7 0.79 0.87) clouds 0.42 ambientSky (0.42 0.52 0.68) ambientGround (0.26 0.25 0.2) ambientStrength 0.9 fogColor (0.68 0.77 0.87) fogDensity 0.0022 sunGlow 0.6 }"),
        entity("Post Processing", "  PostProcessing3D { ambientOcclusion 0.8 contrast 1.06 saturation 1.08 vignette 0.18 }"),
        entity("Hud", "  UiCanvas { resolution (1280 720) order 0 }"),
        entity("Hint", rect((0, -36), (1100, 40), (0.5, 1)), '  UiText { text "WASD or the arrows: walk yourself" size 20 color (1 1 1 0.85) align Center verticalAlign Middle shadowColor (0 0 0 0.8) shadowOffset (1 1) }',
               parent="Hud"),
    ]
    rng, n = random.Random(5), 0
    while n < 80:  # pines on the grass, clear of the trail
        x, z = rng.uniform(-88, 88), rng.uniform(-88, 88)
        i, j = int((x / SIDE + 0.5) * (POINTS - 1)), int((z / SIDE + 0.5) * (POINTS - 1))
        if layers[j * POINTS + i][0] < 200 or from_trail(x, z)[0] < 4:
            continue
        tall, green, floor = rng.uniform(3.5, 7), rng.uniform(0.8, 1.25), height_at(heights, x, z)
        parts = [("Trunk", "Cylinder", 0.12, (0.05, 0.24, 0.05), (0.2, 0.13, 0.08))] + [
            (f"Boughs {k}", "Cone", 0.32 + k * 0.22, (0.4 - k * 0.1, 0.42, 0.4 - k * 0.1), tuple(c * green * (0.85 + k * 0.12) for c in (0.05, 0.11, 0.055))) for k in range(3)]
        for part, mesh, up, size, color in parts:
            things.append(entity(f"Pine {n} {part}", f"  MeshRenderer {{ mesh {mesh} material {{ baseColor {vec(*color)} roughness 1 metallic 0 }} }}",
                                 pos=(x, floor + tall * up, z), scale=tuple(s * tall for s in size)))
        n += 1
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_highland.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


def main() -> None:
    heights, layers = valley()
    pictures()
    files = {
        "Terrain/valley.terrain": terrain_file(heights, layers), "Scenes/Main.scene": scene(heights, layers), "Scripts/follow.lua": FOLLOW,
        "Scripts/walk.lua": WALK % ", ".join(f"vec({x}, 0, {z})" for x, z in TRAIL[:2] + [(52, 30)] + TRAIL[2:]),
        "Sounds/step.wav": t.rush(6, 0.16, 0.06, 0.45, lambda at: min(1, at * 20) * (1 - at) ** 3),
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
    g.write("project.ayana", "# Ayana project settings (key = value)\nname = Highland\nstart_scene = Scenes/Main.scene\n"
                             "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {g.OUT}")


if __name__ == "__main__":
    main()
