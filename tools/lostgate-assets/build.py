#!/usr/bin/env python3
"""Generates the Lost Gate sample's models, sounds, pictures and scene (TODO 2.12, D-256).

    python3 -m venv .venv && .venv/bin/pip install -r tools/lostgate-assets/requirements.txt
    .venv/bin/python tools/lostgate-assets/build.py --pack ~/Downloads/Polyland_Assets            # writes samples/LostGate/Assets
    .venv/bin/python tools/lostgate-assets/build.py --pack ~/Downloads/Polyland_Assets --out DIR  # elsewhere

The models come from the Polyland pack: single assets from glb/, and the ground, the water and where most things stand from
polyland_demo_scene.glb. The rest is worked out from fixed seeds: two runs write the same bytes. What it writes is committed, so
building Ayana needs neither the pack nor Python packages. The scripts in Assets/Scripts are written by hand and aren't touched.
"""

from __future__ import annotations

import argparse
import hashlib
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
import numpy as np  # noqa: E402

import glb  # noqa: E402
import models  # noqa: E402
import pictures  # noqa: E402
import sounds  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# Where one can walk: x and z from, to. Walls that aren't seen stand around it.
EDGE = (-11.0, 19.5, -32.0, 15.5)
START = (0.2, 10.5)
GATE = (10.5, -25.6)
# The way there, for keeping trees off it.
WAY = [(0.3, 16), (0.0, 6), (-0.2, -1), (0.5, -4.5), (4.0, -5.2), (12.5, -5.4), (13.2, -9), (12.5, -14), (11.0, -18), (10.4, -21), GATE]
SIDE_WAY = [(0.5, -4.5), (-1.5, -9), (-4.5, -15), (-6, -22)]


def guid(key: str) -> str:
    return hashlib.md5(("lostgate:" + key).encode()).hexdigest()


def write_if_changed(path: str, data: bytes) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if os.path.exists(path):
        with open(path, "rb") as f:
            if f.read() == data:
                return
    with open(path, "wb") as f:
        f.write(data)


def asset(out: str, rel: str, data: bytes) -> None:
    write_if_changed(os.path.join(out, rel), data)
    write_if_changed(os.path.join(out, rel + ".meta"), f"ayana-meta 1\nguid {guid(rel)}\n".encode())


# --- The scene file ---

def num(v: float) -> str:
    text = f"{v:.4f}".rstrip("0").rstrip(".")
    return "0" if text in ("-0", "") else text


def vec(*v) -> str:
    return "(" + " ".join(num(float(x)) for x in v) + ")"


def turn(yaw: float = 0.0, pitch: float = 0.0):
    """A rotation around Y, then X, in degrees: what the Inspector shows as (pitch, yaw, 0)."""
    cy, sy, cp, sp = math.cos(math.radians(yaw) / 2), math.sin(math.radians(yaw) / 2), math.cos(math.radians(pitch) / 2), math.sin(math.radians(pitch) / 2)
    return (cy * sp, sy * cp, -sy * sp, cy * cp)


class Scene:
    def __init__(self):
        self.blocks = []
        self.count = {}

    def add(self, name: str, at=(0, 0, 0), parent: str | None = None, rotation=(0, 0, 0, 1), scale=(1, 1, 1), tag="", active=True, layer=0, parts=()) -> str:
        n = self.count[name] = self.count.get(name, 0) + 1
        key = guid(f"entity:{name}:{n}")
        info = f'  EntityInfo {{ name "{name}"' + (f' tag "{tag}"' if tag else "") + ("" if active else " active false") + (f" layer {layer}" if layer else "") + " }"
        place = f"  Transform {{ position {vec(*at)}" + (f" rotation {vec(*rotation)}" if tuple(rotation) != (0, 0, 0, 1) else "") + (
            f" scale {vec(*scale)}" if tuple(scale) != (1, 1, 1) else "") + " }"
        self.blocks.append("\n".join([f"entity {key} {{"] + ([f"  parent {parent}"] if parent else []) + [info, place] + ["  " + p for p in parts] + ["}"]))
        return key

    def text(self) -> str:
        return 'ayana-scene 2\nname "Forest"\n\n' + "\n\n".join(self.blocks) + "\n"


def model(name: str, part: str = "") -> str:
    path = f"Models/{name}.glb"
    return f'MeshRenderer {{ model @{guid(path)} "{path}"' + (f' part "{part}"' if part else "") + " material { baseColor (1 1 1) } }"


def script(name: str, key: str, **fields) -> str:
    rows = []
    for k, v in fields.items():
        kind, number, flag, text, vector = "Number", 0, "false", "", (0, 0, 0)
        if isinstance(v, bool):
            kind, flag = "Bool", "true" if v else "false"
        elif isinstance(v, (int, float)):
            number = v
        elif isinstance(v, str):
            kind, text = "String", v
        else:
            kind, vector = "Vector", v
        rows.append(f'{{ name "{k}" type {kind} number {num(number)} flag {flag} text "{text}" vector {vec(*vector)} }}')
    return f'Scripts {{ entries [ {{ id {guid("script:" + key)} language CSharp path "" className "{name}" enabled true properties [ {" ".join(rows)} ] }} ] }}'


def sound(name: str, volume: float, near: float = 0.0, far: float = 0.0, loop=True, start=True, group="Effects") -> str:
    path = f"Audio/{name}.wav"
    space = f" space Position3D nearDistance {num(near)} farDistance {num(far)}" if far else ""
    return f'AudioSource {{ clip @{guid(path)} "{path}" volume {num(volume)} loop {"true" if loop else "false"} playOnStart {"true" if start else "false"} group {group}{space} }}'


# --- The interface, on 1920 x 1080 ---

PALE, GOLD, SOFT = "(1 0.945 0.85 1)", "(1 0.78 0.38 1)", "(0.86 0.8 0.74 1)"


class Ui:
    def __init__(self, scene: Scene, root: str):
        self.scene, self.root = scene, root

    def add(self, name: str, size, at=(0, 0), anchor=(0.5, 0.5), pivot=None, parent=None, active=True, fill=False, parts=()) -> str:
        low, high = ((0, 0), (1, 1)) if fill else (anchor, anchor)
        rect = f"UiRect {{ anchorMin {vec(*low)} anchorMax {vec(*high)} pivot {vec(*(pivot or anchor))} position {vec(*at)} size {vec(*size)} }}"
        return self.scene.add(name, parent=parent or self.root, active=active, parts=[rect, *parts])


def image(name: str, color=(1, 1, 1, 1), more: str = "") -> str:
    path = f"Textures/{name}.png"
    return f'UiImage {{ texture @{guid(path)} "{path}" color {vec(*color)} smooth true {more} }}'


def label(text: str, size: float, color: str = PALE, align="Left", vertical="Middle", more: str = "") -> str:
    return f'UiText {{ text "{text}" size {num(size)} color {color} align {align} verticalAlign {vertical} smooth true shadow true shadowColor (0 0 0 0.55) shadowOffset (0 2) {more} }}'


SLICED = "mode Sliced border (24 24 24 24)"


def interface(scene: Scene, game: str) -> None:
    root = scene.add("Interface", parts=["UiCanvas { resolution (1920 1080) scaleMode ScaleWithScreen match 1 }"])
    ui = Ui(scene, root)
    hud = ui.add("HUD", (0, 0), fill=True, active=False)

    ui.add("Lantern Icon", (112, 112), (36, 30), (0, 0), parent=hud, parts=[image("lantern")])
    track = ui.add("Oil Track", (330, 30), (160, 71), (0, 0), parent=hud, parts=[image("bar", (0.12, 0.09, 0.12, 0.8), "mode Sliced border (12 12 12 12)")])
    fill = ui.add("Oil Fill", (-8, -8), fill=True, pivot=(0.5, 0.5), parent=track, parts=[image("bar", (1, 0.62, 0.18, 1), "mode Sliced border (12 12 12 12)")])
    scene.blocks[-2] = scene.blocks[-2][:-1] + f"  UiProgressBar {{ value 1 min 0 max 1 fill {fill} }}\n}}"
    badge = ui.add("Star Badge", (84, 84), (50, 156), (0, 0), parent=hud, parts=[image("star")])
    for i in range(5):
        ui.add(f"Star {i + 1}", (38, 38), (106 + i * 44, 23), (0, 0), parent=badge, parts=[image("pip", (0.2, 0.16, 0.2, 0.85))])

    card = ui.add("Quest", (520, 132), (-36, 30), (1, 0), parent=hud, parts=[image("panel", more=SLICED)])
    ui.add("Quest Title", (-64, 46), (32, 22), (0, 0), parent=card, parts=[label("Into the Ancient Ruins", 33, GOLD)])
    ui.add("Quest Text", (-64, 40), (32, 72), (0, 0), parent=card, parts=[label("Find the Lost Gate", 26)])
    for name in ("Quest Title", "Quest Text"):  # as wide as the card
        i = next(i for i, b in enumerate(scene.blocks) if f'name "{name}"' in b)
        scene.blocks[i] = scene.blocks[i].replace("anchorMax (0 0)", "anchorMax (1 0)")

    ring = ui.add("Compass", (220, 220), (40, -36), (0, 1), parent=hud, parts=[image("compass")])
    for letter in "NESW":
        ui.add(f"Compass {letter}", (40, 40), (0, 0), parent=ring, parts=[label(letter, 30 if letter == "N" else 22, GOLD if letter == "N" else SOFT, "Center")])
    ui.add("Compass Gate", (34, 34), (0, 0), parent=ring, parts=[image("mark")])

    note = ui.add("Note", (820, 84), (0, -60), (0.5, 1), parent=hud, active=False, parts=[image("panel", more=SLICED)])
    ui.add("Note Text", (-60, 0), fill=True, pivot=(0.5, 0.5), parent=note, parts=[label("", 27, align="Center")])

    def press(name: str, text: str, at, parent: str, method: str) -> str:
        b = ui.add(name, (340, 72), at, parent=parent, parts=[
            image("button", more="mode Sliced border (30 30 30 30)"),
            "UiButton { normalColor (0.24 0.18 0.2 0.95) hoverColor (0.82 0.46 0.14 1) pressedColor (0.6 0.32 0.1 1) focusedColor (0.82 0.46 0.14 1) "
            f'hoverScale 1.04 focusedScale 1.04 onClick {{ target {game} method "{method}" }} }}'])
        ui.add(name + " Label", (0, 0), fill=True, pivot=(0.5, 0.5), parent=b, parts=[label(text, 28, align="Center")])
        return b

    title = ui.add("Title Screen", (0, 0), fill=True, parts=[image("vignette")])
    ui.add("Title Star", (110, 110), (0, -285), parent=title, parts=[image("pip", (1, 0.78, 0.38, 1))])
    ui.add("Title", (1400, 130), (0, -150), parent=title, parts=[label("THE LOST GATE", 104, align="Center", more="letterSpacing 10")])
    ui.add("Subtitle", (1200, 50), (0, -56), parent=title, parts=[label("Five star shards light the way into the ancient ruins", 30, SOFT, "Center")])
    start = press("Start", "Start", (0, 70), title, "StartGame")
    i = next(i for i, b in enumerate(scene.blocks) if 'name "Interface"' in b)
    scene.blocks[i] = scene.blocks[i].replace("match 1 }", f"match 1 firstSelected {start} }}")
    ui.add("Controls", (1300, 40), (0, -70), (0.5, 1), parent=title, parts=[
        label("Move: W A S D or left stick     Look: mouse or right stick     Jump: Space or A     Run: Shift or RT     Menu: Esc", 22, SOFT, "Center")])

    pause = ui.add("Pause Menu", (0, 0), fill=True, active=False, parts=[image("vignette")])
    ui.add("Pause Title", (900, 90), (0, -200), parent=pause, parts=[label("Paused", 64, align="Center")])
    for i, (name, text, method) in enumerate((("Resume", "Resume", "Resume"), ("Start Over", "Start over", "StartOver"), ("Quit", "Quit", "QuitGame"))):
        press(name, text, (0, -50 + i * 92), pause, method)

    win = ui.add("Win Menu", (0, 0), fill=True, active=False, parts=[image("vignette")])
    ui.add("Win Star", (130, 130), (0, -265), parent=win, parts=[image("pip", (1, 0.78, 0.38, 1))])
    ui.add("Win Title", (1400, 110), (0, -125), parent=win, parts=[label("You found the Lost Gate", 78, align="Center")])
    ui.add("Win Text", (1200, 50), (0, -30), parent=win, parts=[label("", 30, SOFT, "Center")])
    press("Play Again", "Play again", (0, 90), win, "StartOver")
    press("Leave", "Quit", (0, 182), win, "QuitGame")


# --- The forest ---

def capsule(radius: float, height: float) -> str:
    return f"Collider3D {{ shape Capsule radius {num(radius)} height {num(height)} offset {vec(0, height / 2, 0)} }}"


SOLID = {
    "tree_maple_red": capsule(0.42, 5), "tree_maple_orange": capsule(0.4, 5), "tree_maple_yellow": capsule(0.4, 5), "tree_maple_large": capsule(0.75, 7),
    "tree_young": capsule(0.25, 3), "pine_tall": capsule(0.45, 5), "pine_medium": capsule(0.4, 4), "pine_small": capsule(0.35, 2.4),
    "signpost": capsule(0.14, 2.4), "lantern_post": capsule(0.16, 3), "autumn_shrub": "",
    "boulder_large": "Collider3D { shape Convex }", "boulder_medium": "Collider3D { shape Convex }", "boulder_tall": "Collider3D { shape Convex }",
    "rock_cluster": "Collider3D { shape Mesh }", "bridge_stone_arch": "Collider3D { shape Mesh }", "ruins_gate": "Collider3D { shape Mesh }",
    "ruins_wall": "Collider3D { shape Mesh }", "ruins_column": "Collider3D { shape Convex }", "bridge_steps": "Collider3D { shape Mesh friction 0.8 }",
}
GROUPS = {"Trees": ("tree", "pine"), "Rocks": ("boulder", "rock", "river"), "Undergrowth": ("grass", "flowers", "mushroom", "autumn", "leaf", "fallen"),
          "Places": ("signpost", "fence", "lantern", "bridge", "ruins", "stone", "waterfall")}
SCENERY = 1  # the collision layer of what the camera may look through: trees, posts and fences


def apart(x: float, z: float, line) -> float:
    best = 1e9
    for (x0, z0), (x1, z1) in zip(line, line[1:]):
        dx, dz = x1 - x0, z1 - z0
        t = min(1, max(0, ((x - x0) * dx + (z - z0) * dz) / (dx * dx + dz * dz)))
        best = min(best, math.hypot(x - x0 - t * dx, z - z0 - t * dz))
    return best


def stream_x(z: float) -> float:
    y = -z
    return 8.0 + 0.12 * (y - 5) + (0.07 * (y - 12) ** 2 if y > 12 else 0.0)


def forest(pack: str) -> tuple[Scene, dict[str, bytes]]:
    demo = glb.read(os.path.join(pack, "polyland_demo_scene.glb"))
    before = models.Ground(models.terrain_of(demo))
    # The demo's path up to the ruins isn't one to walk: a bank crosses it. This one climbs evenly.
    terrain = models.graded(models.terrain_of(demo), [(13.0, before.at(13.0, -11.0), -11.0), (12.4, 1.3, -14.0), (11.3, 2.5, -17.5), (10.5, 3.85, -20.5), (10.4, 5.0, -23.2)], 1.25)
    ground = models.Ground(terrain)
    files = {"terrain": glb.write([glb.Node("terrain", [terrain])]), "water": models.water_of(demo), "hills": models.hills((2.0, -6.0), 35.0),
             "explorer": models.explorer(pack), "leaves": models.leaves(pack), "slab": models.slab(), "bridge_steps": models.steps(7, 0.255, 0.42, 2.3), "star": models.star(), "portal": models.portal(),
             "lantern": models.lantern(pack), **{n: models.plain(pack, n) for n in models.PLAIN}}
    scene = Scene()
    rng = np.random.default_rng(8)

    game = scene.add("Game", parts=[script("LostGate", "game"), sound("forest", 0.5)])
    scene.add("Sun", (0, 12, 0), rotation=turn(*SUN), parts=["Light { color (1 0.72 0.42) intensity 5.2 shadowDistance 70 }"])
    scene.add("Sky", (0, 14, 0), parts=["Environment3D { skyTop (0.16 0.42 0.82) skyHorizon (0.82 0.8 0.72) skyGround (0.5 0.42 0.36) clouds 0.36 cloudColor (1 0.92 0.82) "
                                         "ambientSky (0.56 0.62 0.78) ambientGround (0.5 0.39 0.31) ambientStrength 1.25 fogColor (0.82 0.68 0.53) fogDensity 0.0075 "
                                         "fogStart 7 fogFloor 0 fogFalloff 0.09 sunGlow 0.5 sunShafts 0.7 }"])
    scene.add("Camera", (START[0], 3.4, START[1] + 4.5), rotation=turn(0, -12),
              parts=["CameraComponent { mode Perspective fovYDegrees 52 farPlane 260 bloomStrength 0.3 bloomSpread 0.75 }", "AudioListener {}", script("FollowCamera", "camera")])

    # The explorer, in parts that its script moves.
    y = ground.at(*START)
    hero = scene.add("Explorer", (START[0], y + 0.1, START[1]), tag="Player", parts=[
        "Collider3D { shape Capsule radius 0.27 height 1.3 offset (0 0.65 0) friction 0 }",
        "CharacterController3D { maxSlope 52 stepHeight 0.36 gravityScale 1.9 }", script("Explorer", "explorer")])
    figure = scene.add("Figure", parent=hero)
    body = scene.add("Body", parent=figure, parts=[model("explorer", "Body")])
    where = {n.name: n.at for n in glb_parts(files["explorer"])}
    for part in ("Head", "Scarf", "Arm Left", "Arm Right"):
        key = scene.add(part, where[part], parent=body, parts=[model("explorer", part)])
        if part == "Arm Right":
            hand = np.array([0.335, 0.49, -0.045]) - np.array(where[part])
            hold = scene.add("Lantern", hand, parent=key, parts=[model("lantern")])
            scene.add("Lantern Light", (0, -0.22, -0.1), parent=hold, parts=["Light { kind Point color (1 0.58 0.22) intensity 3.2 range 7 shadowStart 0.2 }"])
    for part in ("Leg Left", "Leg Right"):
        scene.add(part, where[part], parent=figure, parts=[model("explorer", part)])

    scene.add("Ground", parts=[model("terrain"), "Collider3D { shape Mesh friction 0.8 }"])
    scene.add("Hills", parts=[model("hills")])
    water = scene.add("Stream", parts=[model("water"), script("StreamWater", "stream")])
    for i, z in enumerate((6.0, -3.0, -11.0)):
        scene.add(f"Stream Sound {i + 1}", (stream_x(z), -0.4, z), parent=water, parts=[sound("stream", 0.9 if i == 2 else 0.5, 2.5, 15)])

    groups = {g: scene.add(g) for g in GROUPS}

    def stand(name: str, at, rotation, size: float) -> None:
        group = next(g for g, starts in GROUPS.items() if name.startswith(starts))
        parts = [model(name)] + ([SOLID[name]] if SOLID.get(name) else [])
        layer = SCENERY if name.startswith(("tree", "pine", "signpost", "lantern", "fence")) else 0
        if name.startswith("fence"):
            p = np.concatenate([t.position.reshape(-1, 3) for t in fence])
            low, high = p.min(axis=0), p.max(axis=0)
            parts.append(f"Collider3D {{ size {vec(*(high - low + [0, 0.6, 0.05]))} offset {vec(*((low + high) / 2))} }}")
        title = name.replace("_", " ").title()
        key = scene.add(title, at, parent=groups[group], rotation=rotation, scale=(size,) * 3, layer=layer, parts=parts)
        if name == "signpost":  # its boards: the camera goes in front of them
            scene.add("Boards", (0.35, 1.85, 0), parent=key, parts=["Collider3D { size (2 1.1 0.2) }"])

    fence = glb.read(os.path.join(pack, "glb", "fence_section.glb"))[0].triangles
    trees = []
    for n in demo:
        if n.mesh in ("terrain", "water", "character_explorer", "hand_lantern_small"):
            continue
        size = float(np.linalg.norm(n.matrix[:3, 0]))
        yaw = math.degrees(math.atan2(n.matrix[0, 2], n.matrix[2, 2]))
        at = n.at
        if n.mesh == "stone_stairs":
            continue  # under the new path
        if n.mesh not in ("bridge_stone_arch", "ruins_gate", "waterfall", "river_stones"):
            at = (at[0], at[1] + ground.at(at[0], at[2]) - before.at(at[0], at[2]), at[2])
        if n.mesh.startswith(("tree", "pine")):
            trees.append((at[0], at[2]))
        if n.mesh == "boulder_large" and abs(at[0] - 5.2) < 0.1:  # it stood in the ferry's way
            at, size = (3.9, ground.at(3.9, 8.0) - 0.15, 8.0), 0.55
        stand(n.mesh, at, turn(yaw), round(size, 3))

    # Up to the bridge's deck, from both banks.
    for x, yaw in ((4.5 - 7 * 0.42, 0), (12.02 + 7 * 0.42, 180)):
        stand("bridge_steps", (x, ground.at(x, -5.3) - 0.02, -5.3), turn(yaw), 1.0)

    # More trees, where the explorer can't go, thicker towards the back.
    kinds = ["tree_maple_red", "tree_maple_orange", "tree_maple_yellow", "pine_tall", "pine_medium", "tree_maple_orange", "pine_tall"]
    tries = 0
    while len(trees) < 33 + 62 and tries < 20000:
        tries += 1
        x, z = rng.uniform(-31, 35), rng.uniform(-39, 27)
        inside = EDGE[0] - 1.5 < x < EDGE[1] + 1.5 and EDGE[2] - 1.5 < z < EDGE[3] + 1.5
        if inside or min(apart(x, z, WAY), apart(x, z, SIDE_WAY)) < 5 or abs(x - stream_x(z)) < 4 or min(math.hypot(x - a, z - b) for a, b in trees) < 4.2:
            continue
        trees.append((x, z))
        stand(kinds[rng.integers(len(kinds))], (x, ground.at(x, z) - 0.12, z), turn(rng.uniform(0, 360)), round(rng.uniform(0.9, 1.35), 2))

    # Walls that aren't seen.
    walls = scene.add("Edges")
    x0, x1, z0, z1 = EDGE
    for name, at, size in (("West", (x0 - 0.5, 8, (z0 + z1) / 2), (1, 30, z1 - z0 + 2)), ("East", (x1 + 0.5, 8, (z0 + z1) / 2), (1, 30, z1 - z0 + 2)),
                           ("North", ((x0 + x1) / 2, 8, z0 - 0.5), (x1 - x0 + 2, 30, 1)), ("South", ((x0 + x1) / 2, 8, z1 + 0.5), (x1 - x0 + 2, 30, 1))):
        scene.add(name, at, parent=walls, layer=SCENERY, parts=[f"Collider3D {{ size {vec(*size)} friction 0 }}"])

    # What there is to find: a lantern post every so often, floating stones, the shards, and the gate.
    def post(x: float, z: float, yaw: float, build: bool) -> None:
        y = ground.at(x, z)
        if build:
            stand("lantern_post", (x, y - 0.05, z), turn(yaw), 1.0)
        lit = scene.add("Lantern Stop", (x, y + 1.2, z), parts=["Collider3D { shape Sphere radius 2.2 sensor true }", script("LanternPost", f"post{x}")])
        hang = np.array([math.cos(math.radians(yaw)) * 0.62, 1.0, -math.sin(math.radians(yaw)) * 0.62])
        scene.add("Post Light", hang, parent=lit, parts=["Light { kind Point color (1 0.6 0.25) intensity 5 range 8 shadowStart 0.4 }"])

    post(-1.9, 8.6, 20, True)
    post(3.6, -3.4, math.degrees(0.25) * -1, False)  # the demo's, by the bridge
    post(14.9, -12.2, 160, True)
    post(8.4, -22.3, 0, True)

    def slab(name: str, start, to, seconds: float, wait: float) -> None:
        scene.add(name, start, parts=[model("slab"), "Collider3D { size (2.4 0.45 2.4) offset (0 0.225 0) friction 0.8 }", "RigidBody3D { type Kinematic }",
                                      script("MovingStone", name, To=np.array(to) - np.array(start), Seconds=seconds, Wait=wait)])

    slab("Stone Ferry", (stream_x(4.0), 0.0, 4.0), (stream_x(11.5), 0.0, 11.5), 4.5, 1.4)
    tower = (16.6, -8.6)
    base = ground.at(*tower)
    slab("Stone Lift", (tower[0], base - 0.35, tower[1]), (tower[0], base + 3.6, tower[1]), 3.2, 1.6)

    def shard(i: int, x: float, y: float, z: float) -> None:
        key = scene.add(f"Star Shard {i}", (x, y, z), tag="Star", parts=[model("star"), "Collider3D { shape Sphere radius 0.55 sensor true }", script("StarShard", f"star{i}")])
        scene.add("Shard Light", (0, 0, 0), parent=key, parts=["Light { kind Point color (1 0.75 0.3) intensity 2.5 range 4 shadows false }"])

    shard(1, 0.0, ground.at(0.0, 1.0) + 0.95, 1.0)
    shard(2, stream_x(11.5), 1.55, 11.5)
    shard(3, -4.5, ground.at(-4.5, -15.0) + 0.95, -15.0)
    shard(4, 8.04, 2.45, -5.3)
    shard(5, tower[0], base + 5.2, tower[1])

    gate = next(n for n in demo if n.mesh == "ruins_gate")
    yaw = math.degrees(math.atan2(gate.matrix[0, 2], gate.matrix[2, 2]))
    way_in = scene.add("Gate", (gate.at[0], gate.at[1] + 0.1, gate.at[2]), rotation=turn(yaw), parts=[
        "Collider3D { size (2.2 3 0.8) offset (0 1.5 0) sensor true }", script("Gate", "gate"), sound("rumble", 1.0, 4, 40, loop=False, start=False)])
    scene.add("Portal", (0, 0, 0), parent=way_in, scale=(1.25, 1.2, 1), active=False, parts=[model("portal")])
    scene.add("Portal Light", (0, 1.7, 1.2), parent=way_in, active=False, parts=["Light { kind Point color (0.35 0.75 1) intensity 14 range 12 shadows false }"])

    falling = scene.add("Falling Leaves", parts=[script("FallingLeaves", "leaves")])
    for i in range(54):
        scene.add(f"Leaf {i + 1}", (0, -20, 0), parent=falling, scale=(1.5,) * 3, parts=[model("leaves", f"Leaf {i % 6 + 1}")])
    interface(scene, game)
    return scene, files


SUN = (157.0, -21.0)  # which way it shines: the yaw and the pitch. It stands low over the ruins, ahead and to the left


def glb_parts(data: bytes):
    import tempfile
    with tempfile.NamedTemporaryFile(suffix=".glb") as f:
        f.write(data)
        f.flush()
        return glb.read(f.name)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--pack", required=True, help="the Polyland pack's folder")
    parser.add_argument("--out", default=os.path.join(ROOT, "samples", "LostGate", "Assets"))
    args = parser.parse_args()
    pack = os.path.expanduser(args.pack)
    scene, files = forest(pack)
    for name, data in sorted(files.items()):
        asset(args.out, f"Models/{name}.glb", data)
    for name, make in sounds.SOUNDS.items():
        asset(args.out, f"Audio/{name}.wav", sounds.wav(make()))
    for name, make in pictures.PICTURES.items():
        asset(args.out, f"Textures/{name}.png", make())
    asset(args.out, "Scenes/Forest.scene", scene.text().encode())
    scripts = os.path.join(args.out, "Scripts")
    for name in sorted(os.listdir(scripts) if os.path.isdir(scripts) else []):
        if name.endswith(".cs"):
            write_if_changed(os.path.join(scripts, name + ".meta"), f"ayana-meta 1\nguid {guid('Scripts/' + name)}\n".encode())
    print(f"{len(scene.blocks)} objects, {sum(len(d) for d in files.values()) / 1e6:.1f} MB of models in {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
