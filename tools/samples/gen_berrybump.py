#!/usr/bin/env python3
"""Writes the project of samples/BerryBump (TODO 9.7, D-455): a small game for two on one screen, which splits when the second player joins.

    gen_berrybump.py

It writes samples/BerryBump/project/. The scripts are written by hand, in samples/BerryBump/lua, csharp and cpp; scenes hold "{{script Name}}" where
tests/gameplay/run_parity.py and tools/samples/export_sample.py put those of one language.
"""

import math
import os

import gen_highland as h
import gen_threshold as t
from gen_atrium import SIZE, aim
from gen_atrium import png as whole_png
from gen_dustrelay import notes
from gen_highland import tiled
from gltf import Model, ball, grid
from kit import Sample, num, rect, turn, vec, words

s = Sample("BerryBump")
s.out = os.path.join(s.out, "project")
CORAL, TEAL, INK, CREAM = (0.93, 0.36, 0.28), (0.1, 0.55, 0.58), (0.1, 0.09, 0.14, 0.82), (1, 0.95, 0.84, 1)
UP = (0, 1, 0)
STARTS = {"One": (-5.5, 0, 4.5), "Two": (5.5, 0, 4.5)}
BASKETS = {"One": (-8.2, 0, 3.2), "Two": (8.2, 0, 3.2)}
# Where berries grow: the same for both sides.
BUSHES = [(-3.2, 7.6), (3.2, 7.6), (-4.6, -0.6), (4.6, -0.6), (-8.6, -2.8), (8.6, -2.8), (-4.4, -6.8), (4.4, -6.8), (0, -9)]
TREES = [(-2.6, -10.9, 1.1), (3.7, -10.5, 0.95), (-6.8, -8, 1.2), (7.2, -7.8, 1.05), (-10.6, 0.2, 0.8), (10.7, 0.4, 0.9)]
STONES = [(-2, 10.2, 0.5), (6.4, 9, 0.7), (-7, 9, 0.55), (10.3, -4.6, 0.8), (-10.4, -4.4, 0.6), (1.8, -10.6, 0.6), (0.9, 10.6, 0.35)]


def smooth(a, b, v):
    v = max(0.0, min(1.0, (v - a) / (b - a)))
    return v * v * (3 - 2 * v)


def ground(x, z):
    """How high the island is there."""
    r, a = math.hypot(x, z), math.atan2(x, z)
    shore = 12 + 0.5 * math.sin(3 * a + 1) + 0.35 * math.sin(5 * a)
    return 1.4 * (1 - smooth(1.2, 3.6, r)) - 3.2 * smooth(shore, shore + 5, r)


# --- Models ---

def island() -> str:
    m = Model()
    for name, first, last, rows in (("Grass", 0.0, 11.3, 40), ("Sand", 11.3, 19.0, 16)):
        points, uv = [], []
        for j in range(rows + 1):
            for i in range(97):
                a = 2 * math.pi * i / 96
                edge = 0.35 * math.sin(7 * a) + 0.25 * math.sin(4 * a + 2)  # where the grass ends
                r = first + (last - first) * j / rows
                r += edge * (j / rows if first == 0 else 1 - j / rows)
                x, z = r * math.sin(a), r * math.cos(a)
                points.append((x, ground(x, z), z))
                uv.append((x / 3, z / 3))
        m.part(name, m.material(name, (1, 1, 1), 0.95, f"../Textures/{name.lower()}.png"), points, grid(96, rows), uv=uv)
    return m.text()


def tree() -> str:
    m = Model()
    bark, leaf = m.material("Bark", (0.36, 0.23, 0.14), 0.9), m.material("Leaves", (0.2, 0.42, 0.14), 0.85)
    points = []
    for j in range(9):
        y = j / 8
        for i in range(13):
            a, r = 2 * math.pi * i / 12, 0.2 - 0.09 * y + 0.12 * (1 - y) ** 4
            points.append((r * math.sin(a) + 0.25 * y * y, 1 - (1 - y) * 1.0 - 0.1 + y * 1.1, r * math.cos(a)))
    points.reverse()
    m.part("Trunk", bark, points, [f for k in range(0, len(grid(12, 8)), 3) for f in grid(12, 8)[k:k + 3]])
    for i, (x, y, z, r) in enumerate(((0.25, 2.5, 0, 0.95), (-0.45, 2.1, 0.3, 0.65), (0.85, 2.15, 0.25, 0.6), (0.3, 2.05, -0.55, 0.62), (0.2, 2, 0.6, 0.55))):
        m.part(f"Leaves {i + 1}", leaf, *lumpy((r, r * 0.85, r), (x, y, z), i))
    return m.text()


def lumpy(size, at, seed, much=0.09):
    points, faces = ball(size, (0, 0, 0), 20, 14)
    out = []
    for x, y, z in points:
        k = 1 + much * (math.sin(5.1 * x / size[0] + seed) * math.sin(4.3 * y / size[1] + 2 * seed) + math.sin(6.7 * z / size[2] + 1.3 * seed) * 0.6)
        out.append((at[0] + x * k, at[1] + y * k, at[2] + z * k))
    return out, faces


def bush() -> str:
    m = Model()
    leaf = m.material("Leaves", (0.16, 0.36, 0.15), 0.85)
    for i, (x, z, r) in enumerate(((0, 0, 0.42), (-0.34, 0.1, 0.3), (0.34, 0.06, 0.32), (0.05, 0.3, 0.3), (-0.05, -0.3, 0.3))):
        m.part(f"Leaves {i + 1}", leaf, *lumpy((r, r, r), (x, r * 0.62, z), i + 3))
    return m.text()


def stone() -> str:
    m = Model()
    m.part("Stone", m.material("Stone", (0.48, 0.47, 0.45), 0.9), *lumpy((1, 0.72, 0.85), (0, 0.3, 0), 2, 0.12))
    return m.text()


def basket(color) -> str:
    m = Model()
    straw, band = m.material("Straw", (0.66, 0.47, 0.24), 0.9), m.material("Band", color, 0.6)
    profile = [(0.0, 0.06), (0.86, 0.06), (1.0, 0.5), (1.06, 0.56), (1.12, 0.5), (0.96, 0.0)]

    def round_(profile):
        return [(r * math.sin(a), y, r * math.cos(a)) for r, y in profile for a in (2 * math.pi * i / 32 for i in range(33))]
    m.part("Basket", straw, round_(profile), grid(32, len(profile) - 1))
    m.part("Band", band, round_([(1.1, 0.42), (1.14, 0.38), (1.1, 0.24), (1.05, 0.2)]), grid(32, 3))
    return m.text()


def pip(color) -> str:
    """One of the two: an egg of a creature, 1 high, looking along +Z. Morph targets: Blink, Smile and Open for its face, and Squash and Stretch for all of it."""
    m = Model()
    skin, white, dark = m.material("Skin", color, 0.55), m.material("White", (0.92, 0.92, 0.9), 0.25), m.material("Dark", (0.03, 0.025, 0.035), 0.3)
    inside, leaf = m.material("Mouth", (0.35, 0.03, 0.05), 0.5), m.material("Leaf", (0.25, 0.5, 0.14), 0.6)

    def part(name, material, points, faces, **face):
        shapes = {**face, "Squash": [(x * 1.28, y * 0.58, z * 1.28) for x, y, z in points], "Stretch": [(x * 0.82, y * 1.32, z * 0.82) for x, y, z in points]}
        m.part(name, material, points, faces, shapes)

    def wide(y):  # how wide it is at a height: an egg
        v = (y - 0.5) / 0.5
        return 0.5 * math.sqrt(max(0.0, 1 - v * v)) * (1 - 0.13 * v)

    def front(x, y, off=0.0):
        return (x, y, math.sqrt(max(0.0, wide(y) ** 2 - x * x)) + off)
    rows, columns = 28, 40
    heights = [0.5 + 0.5 * math.cos(math.pi * j / rows) for j in range(rows + 1)]
    part("Body", skin, [(wide(y) * math.sin(a), y, wide(y) * math.cos(a)) for y in heights for a in (2 * math.pi * i / columns + math.pi for i in range(columns + 1))], grid(columns, rows))

    def disc(cx, cy, w, high, off, smile=0.0):
        points = []
        for j in range(7):
            for i in range(25):
                a, r = -2 * math.pi * i / 24, 1 - j / 6
                points.append(front(cx + w * r * math.cos(a), cy + high * r * math.sin(a) + smile * ((r * math.cos(a)) ** 2 - 0.4), off))
        return points
    for side, word in ((-1, "Right"), (1, "Left")):
        eye = (side * 0.165, 0.69, 0.335)
        part(f"{word} Eye", white, *ball((0.105, 0.115, 0.1), eye))
        part(f"{word} Pupil", dark, *ball((0.05, 0.058, 0.04), (eye[0] * 0.97, eye[1], eye[2] + 0.067), 16, 12))
        up, faces = ball((0.131, 0.141, 0.126), eye, 24, 10, math.pi / 2, -1.4)
        part(f"{word} Lid", skin, up, faces, Blink=ball((0.131, 0.141, 0.126), eye, 24, 10, math.pi / 2, 0.7)[0])
        part(f"{word} Cheek", m.material(f"{word} Cheek", tuple(min(1, c * 0.6 + d) for c, d in zip(color, (0.42, 0.12, 0.14))), 0.7), disc(side * 0.29, 0.53, 0.05, 0.035, 0.006), grid(24, 6))
        part(f"{word} Foot", skin, *ball((0.12, 0.07, 0.16), (side * 0.19, 0.05, 0.08), 16, 10))
    part("Mouth", inside, disc(0, 0.5, 0.1, 0.014, 0.008, 0.035), grid(24, 6), Smile=disc(0, 0.5, 0.135, 0.022, 0.008, 0.075), Open=disc(0, 0.485, 0.062, 0.07, 0.008))
    part("Stem", leaf, [(0.022 * math.sin(a) + 0.02 * y, 0.98 + 0.16 * y, 0.022 * math.cos(a)) for y in (1, 0) for a in (2 * math.pi * i / 8 for i in range(9))], grid(8, 1))
    for side in (-1, 1):
        points, faces = ball((0.13, 0.018, 0.06), (0, 0, 0), 16, 10)
        part("Left Leaf" if side > 0 else "Right Leaf", leaf, [(0.02 + side * 0.11 + x, 1.15 + y + side * (x + side * 0.11) * 0.45, z) for x, y, z in points], faces)
    return m.text()


# --- The scene ---

def script(*names) -> str:
    return "  Scripts {\n    entries [\n" + "\n".join("{{script " + n + "}}" for n in names) + "\n    ]\n  }"


def model(name) -> str:
    return f"  MeshRenderer {{ model {s.asset(f'Models/{name}.gltf')} material {{ baseColor (1 1 1) }} }}"


def mesh(kind, material) -> str:
    return f"  MeshRenderer {{ mesh {kind} materialAsset {s.asset(f'Materials/{material}.material')} }}"


def berry(name, at, size=0.36, kind="berry", parent="", active=True):
    return s.entity(name, mesh("Sphere", kind), pos=at, scale=(size, size * 0.94, size), parent=parent, active=active)


def scene():
    camera = "  CameraComponent {{ fovYDegrees 52 farPlane 160 {}}}"
    down = turn((1, 0, 0), -38)
    yield s.entity("Garden", script("Garden"))
    yield s.entity("Camera One", camera.format(""), "  AudioListener { }", pos=(-5.5, 7.2, 13), rot=down)
    yield s.entity("Camera Two", camera.format("screenPosition (0.5 0) screenSize (0.5 1) "), pos=(5.5, 7.2, 13), rot=down, active=False)
    yield s.entity("Sun", "  Light { kind Directional color (1 0.93 0.8) intensity 3.1 shadows true }", rot=aim((-0.5, -0.9, -0.55)))
    yield s.entity("Sky", "  Environment3D { skyTop (0.2 0.5 0.82) skyHorizon (0.78 0.88 0.92) ambientSky (0.5 0.6 0.72) ambientGround (0.38 0.36 0.28) fogColor (0.76 0.87 0.92) fogDensity 0.004 clouds 0.4 sunGlow 0.5 }")
    yield s.entity("Post Processing", "  PostProcessing3D { ambientOcclusion 0.7 contrast 1.04 saturation 1.08 vignette 0.12 }")
    yield s.entity("Island", model("island"), f"  Collider3D {{ shape Mesh model {s.asset('Models/island.gltf')} }}")
    yield s.entity("Sea", "  Water3D { size (90 90) resolution 96 waveSpeed 3 damping 0.4 push 1.4 material { baseColor (0.05 0.34 0.4) roughness 0.07 } opacity 0.72 foam 0.85 foamWidth 0.7 }", pos=(0, -0.75, 0))
    yield s.entity("Waves", f"  AudioSource {{ clip {s.asset('Sounds/sea.wav')} playOnStart true loop true volume 0.25 }}")
    for i, (x, z) in enumerate(BUSHES, 1):
        yield s.entity(f"Bush {i}", model("bush"), pos=(x, ground(x, z), z), rot=turn(UP, i * 77), scale=(1.25, 1.1, 1.25))
        yield berry(f"Berry {i}", (x, ground(x, z) + 0.8, z), 0.42)
    yield berry("Golden Berry", (0, ground(0, 0) + 0.5, 0), 0.5, "gold", active=False)
    for i in range(1, 11):
        yield berry(f"Loose Berry {i}", (0, -5, 0), active=False)
    for i, (x, z, k) in enumerate(TREES, 1):
        yield s.entity(f"Tree {i}", model("tree"), "  Collider3D { shape Capsule radius 0.24 height 2 offset (0.05 0.9 0) friction 0 }", pos=(x, ground(x, z), z), rot=turn(UP, i * 61), scale=(k, k, k))
    for i, (x, z, k) in enumerate(STONES, 1):
        yield s.entity(f"Stone {i}", model("stone"), "  Collider3D { shape Sphere radius 0.85 offset (0 0.15 0) friction 0 }", pos=(x, ground(x, z), z), rot=turn(UP, i * 97), scale=(k, k, k))
    for who in ("One", "Two"):
        x, _, z = BASKETS[who]
        yield s.entity(f"Basket {who}", model(f"basket_{who.lower()}"), pos=(x, ground(x, z), z))
        for i in range(12):  # what was brought home
            a = i * 2.4
            r = 0.22 * math.sqrt(i)
            yield berry(f"Basket {who} {i + 1}", (r * math.sin(a), 0.2 + 0.3 * (1 - r), r * math.cos(a)), 0.34, parent=f"Basket {who}", active=False)
        x, y, z = STARTS[who]
        name = f"Pip {who}"
        yield s.entity(name, "  Collider3D { shape Capsule radius 0.42 height 1 offset (0 0.5 0) friction 0 }", "  CharacterController3D { gravityScale 2.2 maxSlope 55 }", script("Pip"), pos=(x, y, z), tag="Player", active=who == "One")
        yield s.entity(f"{name} Look", model(f"pip_{who.lower()}"), "  MorphTargets { }", parent=name, scale=(1.2, 1.2, 1.2))
        for i in range(5):
            yield berry(f"{name} Berry {i + 1}", (0.03 * (-1) ** i, 1.48 + 0.27 * i, 0), 0.32, parent=name, active=False)
    yield from interface()


def interface():
    whole = "  UiRect { anchorMin (0 0) anchorMax (1 1) pivot (0.5 0.5) position (0 0) size (0 0) }"
    top, quarter, three = (0.5, 0), (0.25, 0), (0.75, 0)

    def image(color) -> str:
        return f"  UiImage {{ color {vec(*color)} }}"
    yield s.entity("Interface", "  UiCanvas { resolution (1280 720) order 0 }")
    yield s.entity("Divider", "  UiRect { anchorMin (0.5 0) anchorMax (0.5 1) pivot (0.5 0.5) position (0 0) size (4 0) }", image((0.08, 0.07, 0.1, 1)), parent="Interface", active=False)
    yield s.entity("Time", rect((0, 14), (120, 50), top, top), image(INK), parent="Interface", active=False)
    yield s.entity("Time Text", whole, words("60", 32, "Center", CREAM), parent="Time")
    for name, anchor, color in (("Solo Score", top, CREAM), ("Score One", quarter, (*CORAL, 1)), ("Score Two", three, (0.45, 0.9, 0.9, 1))):
        yield s.entity(name, rect((0, 76 if name == "Solo Score" else 14), (360, 50), anchor, top), words("0", 38, "Center", color), parent="Interface", active=False)
    yield s.entity("Lobby", rect((0, -36), (720, 196), (0.5, 1), (0.5, 1)), image(INK), parent="Interface")
    yield s.entity("Title", rect((0, 16), (700, 50), top, top), words("Berry Bump", 40, "Center", CREAM), parent="Lobby")
    yield s.entity("About", rect((0, 68), (690, 56), top, top), words("Carry berries home to your basket, up to five at once.\nBump into the other one, and theirs fly.", 17), parent="Lobby")
    yield s.entity("Join", rect((0, 126), (690, 26), top, top), words("A second player: press Enter, or Start on a gamepad", 16, "Center", (0.45, 0.9, 0.9, 1)), parent="Lobby")
    yield s.entity("Begin", rect((0, 156), (690, 26), top, top), words("Jump to begin", 18, "Center", (1, 0.8, 0.4, 1)), parent="Lobby")


# --- Pictures ---

def picture(name, color) -> None:
    rows = bytearray()
    for y in range(SIZE):
        for x in range(SIZE):
            rows += bytes(max(0, min(255, int(v * 255 + 0.5))) for v in color(x / SIZE, y / SIZE)) + b"\xff"
    s.file(f"Textures/{name}.png", whole_png(SIZE, SIZE, bytes(rows)))


def main() -> None:
    soft, small, fine = tiled(71, 4), tiled(72, 18), tiled(73, 80)
    picture("grass", lambda u, v: h.shade((0.2, 0.36, 0.1), (0.5, 0.64, 0.24), soft(u, v) * 0.45 + small(u, v) * 0.3 + fine(u, v) * 0.25))
    picture("sand", lambda u, v: h.shade((0.66, 0.54, 0.36), (0.93, 0.84, 0.64), soft(u, v) * 0.4 + small(u, v) * 0.15 + fine(u, v) * 0.45))
    s.file("Materials/berry.material", "base_color = 0.62 0.05 0.2\nroughness = 0.22\nemissive = 0.5 0.02 0.12\nemissive_strength = 0.25\n")
    s.file("Materials/gold.material", "base_color = 1 0.68 0.16\nroughness = 0.2\nmetallic = 0.4\nemissive = 1 0.6 0.1\nemissive_strength = 0.6\n")
    for name, text in (("island", island()), ("tree", tree()), ("bush", bush()), ("stone", stone()), ("basket_one", basket(CORAL)), ("basket_two", basket(TEAL)),
                       ("pip_one", pip(CORAL)), ("pip_two", pip(TEAL))):
        s.file(f"Models/{name}.gltf", text)
    s.file("Sounds/sea.wav", t.rush(7, 6, 0.002, 0.03, lambda at: 0.6 + 0.4 * math.sin(6.2831853 * at)))
    s.file("Sounds/splash.wav", t.rush(8, 0.7, 0.05, 0.5, lambda at: (1 - at) ** 2))
    s.file("Sounds/pick.wav", notes((659.26, 987.77), 0.3, 0.05))
    s.file("Sounds/home.wav", notes((523.25, 659.26, 783.99), 0.5, 0.07))
    s.file("Sounds/jump.wav", notes((392, 523.25), 0.22, 0.04))
    s.file("Sounds/bump.wav", notes((196, 130.81), 0.35, 0.05))
    s.file("Sounds/end.wav", notes((392, 523.25, 659.26, 783.99, 1046.5), 1.8, 0.14))
    s.font()
    s.scene(*scene())
    s.project("action.jump = button: space, enter, pad_a\naction.bump = button: shift, pad_x\n")


if __name__ == "__main__":
    main()
