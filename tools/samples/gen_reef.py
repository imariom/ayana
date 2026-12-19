#!/usr/bin/env python3
"""Writes the Reef sample (TODO 4.24, D-299): sprites that bend. Kelp sways on chains of four bones; fish swim back and
forth, their bodies bending from head to tail, darting now and then, and tilting their heads the way they rise.

    python tools/samples/gen_reef.py

Writes samples/Reef/: Scenes/Main.scene, the clips and animators (Animations/), Scripts/fish.lua, and the pictures
(Sprites/*.png, drawn here pixel by pixel). Each Sprite Skin's mesh is a grid over its picture's opaque pixels, made
here so that this script stays the whole recipe; the editor's Make Mesh follows the outline instead. Run it again after
changing something here; the output is the same every time.
"""

import hashlib
import math
import os
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_REEF_OUT") or os.path.join(ROOT, "samples", "Reef")
PPU = 16  # pixels a unit


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("reef",) + parts).encode()).hexdigest()


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def png(width: int, height: int, pixel) -> bytes:
    rows = b"".join(b"\x00" + bytes(c for x in range(width) for c in pixel(x, y)) for y in range(height))
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


# --- Pictures ---

KELP_W, KELP_H = 16, 96
FISH_W, FISH_H = 48, 24
CLEAR = (0, 0, 0, 0)


def kelp(x, y):
    """A stalk that wanders a little, with leaves off it on alternate sides."""
    up = KELP_H - 1 - y  # from the bottom
    middle = 7.5 + math.sin(up * 0.12) * 1.2
    if abs(x - middle) <= 1.2:
        return (40, 120, 60, 255) if (up // 3) % 2 else (48, 136, 68, 255)
    k = up // 12
    side = 1 if k % 2 else -1
    along = (up % 12) / 12.0
    reach = 5.5 * math.sin(along * math.pi)  # a leaf: widest in its middle
    d = (x - middle) * side
    if up > 6 and 1.0 < d <= 1.2 + reach:
        return (70, 170, 80, 255) if d < reach * 0.6 else (96, 196, 96, 255)
    return CLEAR


def fish(x, y):
    """Its head to the right: a round body, a forked tail on the left, a fin on top, an eye."""
    cx, cy = 29.0, 12.0
    dx, dy = (x + 0.5 - cx) / 16.0, (y + 0.5 - cy) / 8.5
    body = dx * dx + dy * dy <= 1.0
    tail_x = x + 0.5
    tail = 3 <= tail_x <= 15 and abs(y + 0.5 - cy) <= (15 - tail_x) * 0.75 + 1.0 and abs(y + 0.5 - cy) >= (15 - tail_x) * 0.35 - 1.5
    fin = 24 <= x <= 33 and 1 <= y <= 4 and (y - 1) >= (x - 24) * 0.33
    if (x - 39) ** 2 + (y - 10) ** 2 <= 2.2:
        return (20, 24, 40, 255)  # the eye
    if body:
        stripe = int((x - 18) / 5) % 2 == 0 and 18 < x < 38
        return (255, 248, 236, 255) if stripe else (250, 128, 40, 255)
    if tail or fin:
        return (232, 96, 28, 255)
    return CLEAR


def water(x, y):
    t = y / 63.0
    return (int(20 + 40 * (1 - t)), int(70 + 90 * (1 - t)), int(110 + 90 * (1 - t)), 255)


def sand(x, y):
    grain = ((x * 7 + y * 13) % 5 == 0)
    if y < 2:
        return (226, 206, 150, 255)
    return (196, 172, 116, 255) if grain else (212, 190, 132, 255)


# --- Meshes and weights ---

def grid_mesh(width, height, pixel, step=4):
    """Points at the corners of `step`-pixel cells that hold an opaque pixel, two triangles a cell (counter-clockwise,
    +Y up), in the sprite's units from its middle."""
    cells = set()
    for cy in range(0, height, step):
        for cx in range(0, width, step):
            if any(pixel(x, y)[3] > 25 for y in range(cy, min(cy + step, height)) for x in range(cx, min(cx + step, width))):
                cells.add((cx // step, cy // step))
    index, points, triangles = {}, [], []

    def point(i, j):
        if (i, j) not in index:
            px, py = min(i * step, width), min(j * step, height)
            index[(i, j)] = len(points)
            points.append(((px / width - 0.5) * width / PPU, (0.5 - py / height) * height / PPU))
        return index[(i, j)]

    for (i, j) in sorted(cells, key=lambda c: (c[1], c[0])):
        a, b, c, d = point(i, j + 1), point(i + 1, j + 1), point(i + 1, j), point(i, j)  # bottom left, bottom right, top right, top left
        triangles += [a, b, c, a, c, d]
    return points, triangles


def bone_end(b):
    a = math.radians(b["angle"])
    return (b["start"][0] + math.cos(a) * b["length"], b["start"][1] + math.sin(a) * b["length"])


def auto_weights(points, bones):
    """As the editor's Auto Weights: each point follows the four nearest bones, more the nearer."""
    # Plain sums and products, not sum() or hypot(): newer Pythons work those out more exactly, which moves a last digit.
    lengths = 0.0
    for b in bones:
        lengths += b["length"]
    soft = 0.05 * lengths / len(bones)
    influences, weights = [], []
    for p in points:
        pairs = []
        for k, b in enumerate(bones):
            ax, ay = b["start"]
            bx, by = bone_end(b)
            abx, aby = bx - ax, by - ay
            l2 = abx * abx + aby * aby
            t = max(0.0, min(1.0, ((p[0] - ax) * abx + (p[1] - ay) * aby) / l2)) if l2 > 0 else 0.0
            dx, dy = p[0] - (ax + abx * t), p[1] - (ay + aby * t)
            d = math.sqrt(dx * dx + dy * dy) + soft
            pairs.append((k, 1.0 / (d * d * d * d)))
        pairs.sort(key=lambda q: (-q[1], q[0]))
        pairs = pairs[:4]
        total = 0.0
        for _, w in pairs:
            total += w
        for k in range(4):
            influences.append(pairs[k][0] if k < len(pairs) else 0)
            weights.append(pairs[k][1] / total if k < len(pairs) else (1.0 if k == 0 else 0.0))
    return influences, weights


def skin(bones, width, height, pixel) -> str:
    points, triangles = grid_mesh(width, height, pixel)
    influences, weights = auto_weights(points, bones)
    bone_text = " ".join(f'{{ name "{b["name"]}" parent {b["parent"]} start {vec(*b["start"])} angle {num(b["angle"])} length {num(b["length"])} }}'
                         for b in bones)
    return (f"  SpriteSkin {{ detail 4 bones [ {bone_text} ] points [ {' '.join(vec(*p) for p in points)} ] "
            f"triangles [ {' '.join(str(t) for t in triangles)} ] influences [ {' '.join(str(i) for i in influences)} ] "
            f"weights [ {' '.join(num(w) for w in weights)} ] }}")


# Kelp: four bones up the stalk, each hanging from the one below.
KELP_BONES = [{"name": n, "parent": k - 1, "start": (0.0, -3.0 + 1.5 * k), "angle": 90.0, "length": 1.5}
              for k, n in enumerate(("Base", "Middle", "Upper", "Tip"))]
# A fish: its body in the middle, the head ahead of it, the tail behind and its fin at the end.
FISH_BONES = [
    {"name": "Body", "parent": -1, "start": (-0.25, 0.0), "angle": 0.0, "length": 0.6},
    {"name": "Head", "parent": 0, "start": (0.35, 0.0), "angle": 0.0, "length": 1.0},
    {"name": "Tail", "parent": 0, "start": (-0.25, 0.0), "angle": 180.0, "length": 0.75},
    {"name": "Fin", "parent": 2, "start": (-1.0, 0.0), "angle": 180.0, "length": 0.5},
]


# --- Clips and animators ---

def wave(bone: str, amplitude: float, lag: float, seconds: float, keys: int) -> str:
    """A turn back and forth, `lag` of a turn behind the first bone."""
    out = []
    for k in range(keys + 1):
        t = seconds * k / keys
        out.append(f"{num(t)} {num(amplitude * math.sin(2 * math.pi * (t / seconds - lag)))}")
    return f"turn = {bone} : " + ", ".join(out)


SWAY = "\n".join(["# Ayana animation clip (D-190)", "fps = 12", "loop = true", "seconds = 4"]
                 + [wave(b, a, lag, 4.0, 16) for b, a, lag in (("Base", 4, 0.0), ("Middle", 6, 0.08), ("Upper", 8, 0.16), ("Tip", 10, 0.24))]) + "\n"
SWIM = "\n".join(["# Ayana animation clip (D-190)", "fps = 12", "loop = true", "seconds = 1"]
                 + [wave(b, a, lag, 1.0, 8) for b, a, lag in (("Head", 4, 0.5), ("Tail", 16, 0.0), ("Fin", 24, 0.12))]
                 + ["stretch = Body : 0 1 1, 0.5 1.03 0.97, 1 1 1"]) + "\n"
KELP_ANIMATOR = "# Ayana animator (D-190)\nstate = Sway 1 Animations/sway.anim\nstart = Sway\n"
FISH_ANIMATOR = ("# Ayana animator (D-190)\nparam = speed float 1\nstate = Swim 1 Animations/swim.anim\nstate = Dart 2.6 Animations/swim.anim\n"
                 "start = Swim\ntransition = Swim -> Dart : speed > 2\ntransition = Dart -> Swim : speed < 2\n")

FISH = """-- A fish of the Reef (D-299): it swims across and back, darting now and then; its Animator 2D bends its body
-- faster as it goes faster, and turn_bone tilts its head the way it's rising.
local dir, t, dash = 1, 0, 0
local seed = 0

function on_start(self)
    seed = self.position.y
    dir = seed % 2 < 1 and 1 or -1
end

function on_update(self, dt)
    t = t + dt
    dash = dash - dt
    if dash <= 0 and math.sin(t * 0.43 + seed) > 0.995 then dash = 1.4 end
    local speed = dash > 0 and 4.5 or 1.3
    local rise = math.cos(t * 1.1 + seed) * 0.5
    local p = self.position + vec(dir * speed * dt, rise * dt, 0)
    if p.x > 15 then dir = -1 elseif p.x < -15 then dir = 1 end
    self.position = p
    self.flip_x = dir < 0
    self:set_anim_float("speed", speed)
    self:turn_bone("Head", rise * 20)
end
"""


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1)) -> str:
    return "\n".join([f"entity {guid(name)} {{", f'  EntityInfo {{ name "{name}" }}',
                      f"  Transform {{ position {vec(*pos)} rotation (0 0 0 1) scale {vec(*scale)} }}", *components, "}"])


def asset(path: str) -> str:
    return f'@{guid("asset", path)} "{path}"'


def sprite(path: str, order: int, extra: str = "") -> str:
    return f"  SpriteRenderer {{ texture {asset(path)} pixelsPerUnit {PPU} order {order}{extra} }}"


def scene() -> str:
    things = [
        entity("Camera", "  CameraComponent { mode Orthographic2D viewHeight 18 pixelsPerUnit 16 pixelPerfect false }", pos=(0, 0, 10)),
        entity("Water", sprite("Sprites/water.png", -10), pos=(0, 0, 0), scale=(140, 4.8, 1)),
        entity("Sand", sprite("Sprites/sand.png", 5), pos=(0, -8.6, 0), scale=(18, 2, 1)),
    ]
    kelp_skin = skin(KELP_BONES, KELP_W, KELP_H, kelp)
    for i, (x, speed, size) in enumerate(((-12, 0.8, 1.0), (-8.5, 1.1, 0.8), (-3, 0.95, 1.15), (4, 1.2, 0.9), (9.5, 0.85, 1.05), (13, 1.0, 0.75))):
        things.append(entity(f"Kelp {i}", sprite("Sprites/kelp.png", 1 + i % 2), kelp_skin,
                             f"  Animator2D {{ animator {asset('Animations/kelp.animator')} speed {num(speed)} }}",
                             pos=(x, -8 + 3 * size, 0), scale=(size, size, 1)))
    fish_skin = skin(FISH_BONES, FISH_W, FISH_H, fish)
    for i, (x, y) in enumerate(((-6, 3), (5, -1.5), (0, 5.5))):
        things.append(entity(f"Fish {i}", sprite("Sprites/fish.png", 3), fish_skin,
                             f"  Animator2D {{ animator {asset('Animations/fish.animator')} }}",
                             f'  Scripts {{ entries [ {{ id {guid("script", str(i))} language Lua path {asset("Scripts/fish.lua")} '
                             'className "" enabled true properties [ ] } ] }', pos=(x, y, 0)))
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_reef.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


def write(path: str, data) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "wb") as fh:
        fh.write(data if isinstance(data, bytes) else data.encode("utf-8"))


def meta(path: str) -> None:
    write("Assets/" + path + ".meta", f"ayana-meta 1\nguid {guid('asset', path)}\n")


def main() -> None:
    files = {
        "Scenes/Main.scene": scene(),
        "Scripts/fish.lua": FISH,
        "Animations/sway.anim": SWAY,
        "Animations/swim.anim": SWIM,
        "Animations/kelp.animator": KELP_ANIMATOR,
        "Animations/fish.animator": FISH_ANIMATOR,
        "Sprites/kelp.png": png(KELP_W, KELP_H, kelp),
        "Sprites/fish.png": png(FISH_W, FISH_H, fish),
        "Sprites/water.png": png(4, 64, water),
        "Sprites/sand.png": png(32, 8, sand),
    }
    for path, data in files.items():
        write("Assets/" + path, data)
        meta(path)
    write("project.ayana", "# Ayana project settings (key = value)\nname = Reef\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
