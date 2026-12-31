#!/usr/bin/env python3
"""Writes the Lamplight sample (TODO 5.6, D-357): a small 2D game about a lantern and what it casts. Ember carries the lantern, Gloam
walks on the shadows it throws, and both have to get to the gate before the oil runs out.

    python tools/samples/gen_lamplight.py

Writes the scene, the pictures (Sprites/*.png, drawn here) and the sounds of samples/Lamplight/. Its scripts and Gloam's shader are
written by hand. Run it again after changing something here; the output is the same every time.
"""

import hashlib
import io
import math
import os
import random
import struct
import wave
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_LAMPLIGHT_OUT") or os.path.join(ROOT, "samples", "Lamplight")

PIT = (-2.0, 3.5)       # from, to
CLIFF = 13.0            # where it starts
TOP = 3.375             # how high it is
LEFT, RIGHT = -16.0, 23.0
CRATE = 1.2


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("lamplight",) + parts).encode()).hexdigest()


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


# --- Pictures ---

def png(width: int, height: int, pixel) -> bytes:
    """A picture, pixel(x, y) -> (r, g, b, a), top row first."""
    rows = b"".join(b"\x00" + bytes(c for x in range(width) for c in pixel(x, y)) for y in range(height))
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def art(rows: list, colors: dict) -> bytes:
    return png(len(rows[0]), len(rows), lambda x, y: colors.get(rows[y][x], (0, 0, 0, 0)))


def shade(color, by: float):
    return tuple(max(0, min(255, int(c * by))) for c in color) + (255,)


def grain(x: int, y: int, seed: int) -> float:
    return random.Random(x * 7919 + y * 104729 + seed).random()


# Walkers, 16 x 24, four frames: stand, two steps, jump. B body, D its dark side, F face, E eye, L legs, S scarf.
UPPER = ["................", "......BBBB......", ".....BBBBBB.....", "....BBBBBBBB....", "....BBBFFFFB....", "....BBFFFFFF....", "....BBFFEFEF....",
         "....BBFFFFFF....", "....BBBFFFFB....", ".....SSSSSS.....", "....SSSSSSSS....", "....BBBBBBSS....", "...BBBBBBBBB....", "...DBBBBBBBBB...",
         "...DBBBBBBBBB...", "...DDBBBBBBBB...", "...DDBBBBBBBB...", "...DDDBBBBBBB...", "....DDDBBBBB....", ".....DDBBBB....."]
LEGS = [[".....LL..LL.....", ".....LL..LL.....", ".....LL..LL.....", ".....LLL.LLL...."],
        [".....LL..LL.....", "....LLL..LLL....", "....LL....LL....", "....LLL...LLL..."],
        [".....LL.LL......", "......LLLL......", "......LLL.......", "......LLLL......"],
        [".....LL..LLL....", "....LLL...LLL...", "....LL..........", "................"]]


def walker(colors: dict) -> bytes:
    frames = [UPPER + legs for legs in LEGS]
    return art(["".join(f[y] for f in frames) for y in range(24)], colors)


EMBER = walker({"B": (176, 84, 58, 255), "D": (128, 56, 48, 255), "F": (236, 190, 150, 255), "E": (40, 26, 30, 255), "L": (70, 52, 60, 255), "S": (232, 178, 74, 255)})
GLOAM = walker({"B": (22, 18, 40, 255), "D": (14, 12, 28, 255), "F": (16, 13, 32, 255), "E": (196, 226, 255, 255), "L": (18, 15, 34, 255), "S": (38, 30, 66, 255)})
LANTERN = art(["..GGGG..", ".G....G.", ".GGGGGG.", ".GYYYYG.", ".GYWWYG.", ".GYWWYG.", ".GYWWYG.", ".GYYYYG.", ".GGGGGG.", "GGGGGGGG"],
              {"G": (86, 74, 66, 255), "Y": (255, 196, 92, 255), "W": (255, 244, 206, 255)})
FLASK = art(["...CC...", "...CC...", "...GG...", "..G..G..", ".GOOOOG.", "GOOOOOOG", "GOOWOOOG", "GOOOOOOG", ".GOOOOG.", "..GGGG.."],
            {"C": (150, 104, 70, 255), "G": (170, 200, 210, 255), "O": (236, 162, 52, 255), "W": (255, 226, 150, 255)})
LEVER = art(["RR..........", "RRR.........", ".RSS........", "...SS.......", "....SS......", ".....SS.....", "......SS....", "..WWWWWWWW..", ".WWWWWWWWWW.", ".WWWWWWWWWW."],
            {"R": (214, 78, 62, 255), "S": (168, 168, 180, 255), "W": (112, 80, 56, 255)})
MARKER = art(["WWWWWWW", ".WWWWW.", "..WWW..", "...W..."], {"W": (255, 226, 150, 255)})


def crate(x, y):
    edge = x < 2 or y < 2 or x > 16 or y > 16
    beam = abs(x - y) < 2
    base = (150, 104, 66) if edge or beam else (112, 76, 52)
    return shade(base, 0.9 + 0.2 * grain(x, y, 3) - (0.25 if (x in (0, 18) or y in (0, 18)) else 0))


def ground(width: int, height: int, seed: int):
    """Stone with a line of moss along its top."""
    def pixel(x, y):
        deep = max(0.45, 1.0 - y / 90.0)
        row = (y + 2) // 8
        joint = (y + 2) % 8 == 0 or (x + (row % 2) * 7 + int(grain(0, row, seed) * 4)) % 14 == 0
        if y < 2 + int(grain(x // 2, 0, seed) * 3):
            return shade((92, 128, 92), 0.85 + 0.3 * grain(x, y, seed))
        return shade((104, 98, 112), deep * ((0.62 if joint else 0.95) + 0.12 * grain(x, y, seed)))
    return png(width, height, pixel)


def planks(width: int):
    return png(width, 6, lambda x, y: shade((150, 110, 74), (0.6 if x % 8 == 0 or y == 5 else 1.0) * (0.9 + 0.2 * grain(x, y, 8))))


def ridge(seed: int, rough: float):
    """Hills with pointed trees on them. It repeats sideways."""
    rng = random.Random(seed)
    waves = [(rng.randint(1, 5), rng.uniform(0, 6.3), rng.uniform(4, 15)) for _ in range(4)]
    line = [66 + sum(a * math.sin(x / 320 * 2 * math.pi * k + p) for k, p, a in waves) for x in range(320)]
    for _ in range(int(46 * rough)):
        at, tall = rng.randint(0, 319), rng.uniform(8, 22) * rough
        base = line[at]
        for dx in range(-5, 6):
            line[(at + dx) % 320] = min(line[(at + dx) % 320], base - tall * (1 - abs(dx) / 5.5))
    return png(320, 150, lambda x, y: (255, 255, 255, 255 if y >= line[x] else 0))


def moon(x, y):
    d = math.hypot(x - 19.5, y - 19.5)
    spots = any(math.hypot(x - a, y - b) < r for a, b, r in ((13, 15, 4), (24, 25, 5), (26, 12, 3)))
    return shade((232, 236, 250), 0.88 if spots else 1.0) if d < 19 else (0, 0, 0, 0)


def leaves(x, y):
    """What the moonlight falls through: gaps between branches, as wide rays."""
    gap = max(0.0, math.sin(x * 0.42) * 0.6 + math.sin(x * 0.17 + 1.0) * 0.6)
    v = int(255 * min(1.0, gap))
    return (v, v, v, 255)


def gate(x, y):
    # An arch of stone around a door of light.
    inside = 5 < x < 26 and y > 8 + 10 * (1 - math.sqrt(max(0.0, 1 - ((x - 15.5) / 10.5) ** 2)))
    arch = y > 1 + 12 * (1 - math.sqrt(max(0.0, 1 - ((x - 15.5) / 15.8) ** 2)))
    if inside:
        return shade((255, 206, 122), 0.55 + 0.4 * y / 47)
    return shade((126, 120, 140), 0.8 + 0.3 * grain(x // 3, y // 3, 4)) if arch else (0, 0, 0, 0)


# --- Sounds ---

def tone(notes: list, seconds: float, soft: float = 0.35) -> bytes:
    rate, out = 22050, bytearray()
    count = int(rate * seconds)
    for i in range(count):
        t = i / rate
        at = min(int(t / seconds * len(notes)), len(notes) - 1)
        fade = min(1.0, i / 120) * (1 - t / seconds) ** 1.5
        out += struct.pack("<h", int(32767 * soft * fade * (math.sin(2 * math.pi * notes[at] * t) + 0.3 * math.sin(4 * math.pi * notes[at] * t)) / 1.3))
    data = io.BytesIO()
    with wave.open(data, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(bytes(out))
    return data.getvalue()


SOUNDS = {"jump": ([330, 440], 0.14), "switch": ([520, 390], 0.12), "lever": ([150, 110, 150], 0.3), "oil": ([520, 660, 780], 0.3),
          "win": ([392, 494, 587, 784, 784], 1.2)}


# --- The scene ---

def asset(path: str) -> str:
    return f'@{guid("asset", path)} "{path}"'


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), turn=0.0, tag="", layer=0, active=True, parent="") -> str:
    a = math.radians(turn) / 2
    info = f'  EntityInfo {{ name "{name}"' + (f' tag "{tag}"' if tag else "") + (f" layer {layer}" if layer else "") + ("" if active else " active false") + " }"
    lines = [f"entity {guid(name)} {{"] + ([f"  parent {guid(parent)}"] if parent else []) + [info]
    return "\n".join(lines + [f"  Transform {{ position {vec(*pos)} rotation {vec(0, 0, math.sin(a), math.cos(a))} scale {vec(*scale)} }}", *components, "}"])


def sprite(name: str, order: int, layer="", color=(1, 1, 1, 1), ppu=16.0, extra="") -> str:
    return (f'  SpriteRenderer {{ texture {asset(f"Sprites/{name}.png")} color {vec(*color)}' + (f' sortingLayer "{layer}"' if layer else "")
            + f" order {order} pixelsPerUnit {num(ppu)}{' ' + extra if extra else ''} }}")


def script(name: str, path: str, **values) -> str:
    def value(v) -> str:
        return f"type Bool flag {str(v).lower()}" if isinstance(v, bool) else f"type Number number {num(v)}" if isinstance(v, (int, float)) else f'type String text "{v}"'
    set_to = " ".join(f'{{ name "{k}" {value(v)} }}' for k, v in values.items())
    return (f'  Scripts {{ entries [ {{ id {guid("script", name)} language Lua path {asset(path)} className "" enabled true properties [ {set_to} ] }} ] }}')


def box(width: float, height: float, more="") -> str:
    return f"  Collider2D {{ shape Box size {vec(width, height)}{' ' + more if more else ''} }}"


BLOCKS = {"ground_a": (LEFT, PIT[0], 0.0), "ground_b": (PIT[1], CLIFF, 0.0), "cliff": (CLIFF, RIGHT, TOP)}  # from, to, top
DEEP = -6.0  # where they end


def block(name: str) -> str:
    x0, x1, top = BLOCKS[name]
    return entity(name.replace("_", " ").title(), sprite(name, 0), box(x1 - x0, top - DEEP), "  ShadowCaster2D { }",
                  pos=((x0 + x1) / 2, (top + DEEP) / 2, 0), tag="Ground")


def rect(pos=(0, 0), size=(0, 0), low=(0.5, 0.5), high=None, pivot=(0.5, 0.5)) -> str:
    return (f"  UiRect {{ anchorMin {vec(*low)} anchorMax {vec(*(high or low))} pivot {vec(*pivot)} position {vec(*pos)} size {vec(*size)} }}")


def text(words: str, size: float, align="Center") -> str:
    return (f'  UiText {{ text "{words}" size {num(size)} color (0.98 0.95 0.86 1) align {align} verticalAlign Middle wrap true '
            "shadowColor (0.03 0.03 0.08 0.9) shadowOffset (1 1) }")


def scene() -> str:
    walk = "  RigidBody2D {{ }}\n  CharacterController2D {{ pushForce {} }}"
    capsule = "  Collider2D { shape Capsule size (0.6 1.2) friction 0 }"
    crate_parts = [sprite("crate", 2, ppu=19 / CRATE), box(CRATE, CRATE, "density 0.6"), "  RigidBody2D { }", "  ShadowCaster2D { }"]
    things = [
        entity("Game", script("Game", "Scripts/game.lua")),
        entity("Camera", "  CameraComponent { mode Orthographic2D viewHeight 10 pixelsPerUnit 16 pixelPerfect false ambientColor (0.13 0.15 0.32) bloomStrength 0.35 bloomSpread 0.7 }",
               f"  CameraFollow2D {{ target {guid('Ember')} offset (1.5 1.6) smoothing (0.25 0.3) useBounds true boundsMin {vec(LEFT, -4)} boundsMax {vec(RIGHT, 12)} }}",
               pos=(-9, 2.2, 0)),
        entity("Night", "  PostProcessing3D { exposure 0.1 contrast 1.08 saturation 1.1 toneCurve Soft vignette 0.55 vignetteSoftness 0.8 grain 0.12 }"),
        # A drizzle, which the lantern lights (D-447). Its hour is noon: the camera's ambient light is the night already.
        entity("Weather", "  Weather { hour 12 kind Rain strength 0.6 wind (4 0 0) }"),
        # Far away, from back to front. Haze lies in front of each.
        entity("Sky", sprite("white", 0, "Sky", (0.5, 0.58, 0.95, 1), ppu=4), "  Parallax2D { scroll (0 0) }", pos=(0, 2, 0), scale=(60, 40, 1)),
        entity("Moon", sprite("moon", 1, "Sky", ppu=18, extra="emissive 1"), "  Parallax2D { scroll (0.03 0.1) }", pos=(-6, 5.4, 0)),
        entity("Far Hills", sprite("ridge_far", 0, "Far", (0.42, 0.48, 0.74, 1), ppu=14), "  Parallax2D { scroll (0.15 0.6) repeatX true }", pos=(0, 1.6, 0)),
        entity("Middle Hills", sprite("ridge_middle", 0, "Middle", (0.3, 0.36, 0.56, 1), ppu=14), "  Parallax2D { scroll (0.35 0.8) repeatX true }", pos=(0, 0.4, 0)),
        entity("Near Trees", sprite("ridge_near", 0, "Near", (0.18, 0.22, 0.36, 1), ppu=14), "  Parallax2D { scroll (0.6 0.95) repeatX true }", pos=(0, -1.0, 0)),
        entity("Haze", '  Haze2D { color (0.42 0.5 0.8) sortingLayer "Default" order -10 everyLayer true amount 0.22 lit 0.4 }'),
        entity("Mist", '  Haze2D { color (0.6 0.68 0.9) sortingLayer "Default" order 20 amount 0.55 thins 2.6 patches 0.8 patchSize 3.5 drift (0.35 0) }', pos=(0, -2.4, 0)),
        # Moonlight between the branches, falling into the pit's side and onto the cliff.
        *[entity(f"Moonlight {i + 1}", f'  Light2D {{ color (0.6 0.72 1) intensity 0.55 radius 13 falloff 0.9 angle 26 edge 0.6 pattern {asset("Sprites/leaves.png")} beam 0.3 beamLayer "Default" beamOrder -5 }}',
                 pos=(x, 10.5, 0), turn=-112) for i, x in enumerate((-9, 5.5, 21))],
        *[block(name) for name in BLOCKS],
        entity("Left Wall", box(1, 30), pos=(LEFT - 0.5, 5, 0)), entity("Right Wall", box(1, 30), pos=(RIGHT + 0.5, 5, 0)),
        # What the levers move.
        entity("Bridge", sprite("bridge", 1), box(PIT[1] - PIT[0], 0.36), "  RigidBody2D { type Kinematic }",
               script("Bridge", "Scripts/mover.lua", lever="Bridge Lever", rise=4), pos=((PIT[0] + PIT[1]) / 2, -4.18, 0), tag="Ground"),
        entity("Lift", sprite("lift", 1), box(1.75, 0.36, "oneWay true"), "  RigidBody2D { type Kinematic }",
               script("Lift", "Scripts/mover.lua", lever="Lift Lever", rise=TOP + 0.05, speed=1.6, comes_back=True), pos=(CLIFF - 0.95, -0.21, 0)),
        entity("Bridge Lever", sprite("lever", 1), script("Bridge Lever", "Scripts/lever.lua"), pos=(4.5, 0.31, 0)),
        entity("Lift Lever", sprite("lever", 1), script("Lift Lever", "Scripts/lever.lua"), pos=(15.6, TOP + 0.31, 0)),
        entity("Gate", sprite("gate", 1, extra=f'emissive 0.6 material "engine:Glow"'), "  Light2D { color (1 0.8 0.45) intensity 0.7 radius 4 }", pos=(20.5, TOP + 1.48, 0)),
        entity("Flask 1", sprite("flask", 3, extra="emissive 0.5"), script("Flask 1", "Scripts/flask.lua"), pos=(9.8, 0.7, 0)),
        entity("Flask 2", sprite("flask", 3, extra="emissive 0.5"), script("Flask 2", "Scripts/flask.lua"), pos=(-13.5, 0.7, 0)),
        # The crates, whose shadows are ground for Gloam.
        *[entity(f"Crate {i + 1}", *crate_parts, f'  SolidShadow2D {{ light {guid("Lantern")} layer "Shadows" length 8.5 }}', script(f"Crate {i + 1}", "Scripts/crate.lua"),
                 pos=(x, CRATE / 2, 0), tag="Crate") for i, x in enumerate((-4.6, 6.4))],
        entity("Ember", sprite("ember", 5, ppu=20, extra="columns 4"), capsule, walk.format(20), script("Ember", "Scripts/walker.lua"), pos=(-10, 0.61, 0), tag="Player", layer=3),
        entity("Gloam", sprite("gloam", 6, ppu=20, extra=f'columns 4 material {asset("Shaders/shade.material")}'), capsule, walk.format(0), script("Gloam", "Scripts/walker.lua"),
               pos=(-11.5, 0.61, 0), tag="Player", layer=2),
        entity("Lantern", sprite("lantern", 7, ppu=20, extra="emissive 1 brightness 1.6"),
               "  Light2D { color (1 0.72 0.38) intensity 1.6 radius 17 falloff 3.2 shadows true softness 0.12 shadowStrength 0.92 }", script("Lantern", "Scripts/lantern.lua"), pos=(-9.7, 1.46, 0)),
        entity("Marker", sprite("marker", 30, ppu=24, extra="emissive 1"), pos=(-10, 1.7, 0)),
        # On the screen.
        entity("Hud", "  UiCanvas { resolution (640 360) order 0 }"),
        entity("Oil Back", rect((16, 16), (150, 10), (0, 0), pivot=(0, 0)), "  UiImage { color (0.06 0.07 0.14 0.85) }", parent="Hud"),
        entity("Oil", rect((2, 2), (-4, -4), (0, 0), (1, 1), (0, 0)), f"  UiProgressBar {{ value 1 fill {guid('Oil Fill')} }}", parent="Oil Back"),
        entity("Oil Fill", rect((0, 0), (0, 0), (0, 0), (1, 1)), "  UiImage { color (1 0.74 0.3 1) }", parent="Oil"),
        entity("Hint", rect((0, -20), (560, 34), (0.5, 1), pivot=(0.5, 1)), text("", 13), parent="Hud"),
        entity("End Panel", rect((0, 0), (360, 110)), "  UiImage { color (0.06 0.07 0.14 0.9) }", parent="Hud", active=False),
        entity("End Text", rect((0, 0), (-20, -20), (0, 0), (1, 1)), text("", 18), parent="End Panel"),
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_lamplight.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


PROJECT = """# Ayana project settings (key = value)
name = Lamplight
start_scene = Scenes/Main.scene
engine_version = 0.1.0
targets = macOS, Windows, Linux
layer.0 = Default
layer.1 = Shadows
layer.2 = Shade
layer.3 = People
collides.0 = 0xfffd
collides.1 = 0x0004
collides.2 = 0xfff7
collides.3 = 0xfff9
sorting_layer.Sky = order
sorting_layer.Far = order
sorting_layer.Middle = order
sorting_layer.Near = order
sorting_layer.Default = order
"""


def write(path: str, data) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "wb") as fh:
        fh.write(data if isinstance(data, bytes) else data.encode("utf-8"))


def meta(path: str) -> None:
    write("Assets/" + path + ".meta", f"ayana-meta 1\nguid {guid('asset', path)}\n")


def main() -> None:
    pictures = {"ember": EMBER, "gloam": GLOAM, "lantern": LANTERN, "flask": FLASK, "lever": LEVER, "marker": MARKER, "crate": png(19, 19, crate),
                "bridge": planks(int((PIT[1] - PIT[0]) * 16)), "lift": planks(28), "moon": png(40, 40, moon), "leaves": png(64, 4, leaves), "gate": png(32, 48, gate),
                "white": png(4, 4, lambda x, y: (255, 255, 255, 255)), "ridge_far": ridge(3, 0.25), "ridge_middle": ridge(8, 0.6), "ridge_near": ridge(5, 1.0)}
    for i, (name, (x0, x1, top)) in enumerate(BLOCKS.items()):
        pictures[name] = ground(int((x1 - x0) * 16), int((top - DEEP) * 16), i)
    files = {f"Sprites/{name}.png": data for name, data in pictures.items()}
    files |= {f"Audio/{name}.wav": tone(*sound) for name, sound in SOUNDS.items()}
    files["Scenes/Main.scene"] = scene()
    for font in ("Inter-Regular.ttf", "Inter-OFL.txt"):
        with open(os.path.join(ROOT, "samples", "Sandbox", "Assets", "Fonts", font), "rb") as fh:
            files[f"Fonts/{font}"] = fh.read()
    for path, data in files.items():
        write("Assets/" + path, data)
        meta(path)
    for name in ("game", "walker", "lantern", "lever", "mover", "crate", "flask"):
        meta(f"Scripts/{name}.lua")
    meta("Shaders/shade.shader")
    meta("Shaders/shade.material")
    write("project.ayana", PROJECT)
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
