#!/usr/bin/env python3
"""Generates the Emberwood sample's art, sounds, map and scene (D-087, D-089). This file lays out the village and
makes the sounds; the art is in palette, ground, characters, scenery, fx and ui.

    python3 -m venv .venv && .venv/bin/pip install -r tools/emberwood-assets/requirements.txt
    .venv/bin/python tools/emberwood-assets/build.py                # writes samples/emberwood/Assets
    .venv/bin/python tools/emberwood-assets/build.py --out DIR      # elsewhere (the determinism test)

Everything is derived from fixed seeds: two runs write identical bytes. The generated files are committed
(building Ayana doesn't need Python packages) and are CC0. The C# scripts in Assets/Scripts are written by
hand and are not touched.
"""

from __future__ import annotations

import argparse
import hashlib
import io
import math
import os
import random
import struct
import sys
import wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
from PIL import Image  # noqa: E402

import characters  # noqa: E402
import fx  # noqa: E402
import scenery  # noqa: E402
import ui  # noqa: E402
from ground import Ground, water_glints  # noqa: E402
from palette import c  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MAP_W, MAP_H = 48, 32
SPAWN = (24.0, 12.0)
SHRINE = (24.0, 27.0)
SHARDS = [(6.5, 24.5), (41.5, 23.5), (40.5, 5.5)]
CHEST = (8.5, 6.5)


def guid(key: str) -> str:
    return hashlib.md5(("emberwood:" + key).encode()).hexdigest()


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


def png(img) -> bytes:
    buf = io.BytesIO()
    img.save(buf, "PNG", optimize=False, compress_level=9)
    return buf.getvalue()


# --- Sounds -------------------------------------------------------------------------------------------------

RATE = 22050


def wav(samples: list) -> bytes:
    buf = io.BytesIO()
    with wave.open(buf, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", max(-32767, min(32767, int(s * 32767)))) for s in samples))
    return buf.getvalue()


def tone(freqs, dur, vol=0.3, decay=6.0, shape="sine", slide=1.0):
    n = int(RATE * dur)
    out = []
    phase = [0.0] * len(freqs)
    for i in range(n):
        t = i / RATE
        env = math.exp(-decay * t) * min(1.0, i / 80)
        s = 0.0
        for k, f in enumerate(freqs):
            phase[k] += f * (slide ** (t / dur)) / RATE
            v = math.sin(2 * math.pi * phase[k])
            if shape == "square":
                v = 0.6 if v > 0 else -0.6
            s += v
        out.append(s / len(freqs) * env * vol)
    return out


def noise(dur, vol=0.3, decay=12.0, smooth=0.5, seed=1):
    rng = random.Random(seed)
    n = int(RATE * dur)
    out, last = [], 0.0
    for i in range(n):
        t = i / RATE
        last = last * smooth + (rng.random() * 2 - 1) * (1 - smooth)
        out.append(last * math.exp(-decay * t) * min(1.0, i / 60) * vol * 2)
    return out


def mix(*tracks):
    n = max(len(t) for t in tracks)
    return [sum(t[i] if i < len(t) else 0.0 for t in tracks) for i in range(n)]


def after(delay, track):
    return [0.0] * int(RATE * delay) + track


def ambience():
    """A seamless 8 s night loop: soft wind and crickets."""
    rng = random.Random(42)
    n = RATE * 8
    out, last = [], 0.0
    for i in range(n):
        t = i / RATE
        last = last * 0.985 + (rng.random() * 2 - 1) * 0.015
        wind = last * (0.55 + 0.45 * math.sin(2 * math.pi * t / 8)) * 0.55
        chirp = 0.0
        beat = (t * 1.5) % 1.0
        if beat < 0.22 and int(t * 1.5) % 3 != 2:
            chirp = math.sin(2 * math.pi * 4100 * t) * (1 if (t * 55) % 1 < 0.5 else 0) * 0.025
        out.append(wind + chirp)
    fade = RATE // 4  # cross-fade the tail into the head so the loop has no click
    for i in range(fade):
        k = i / fade
        out[i] = out[i] * k + out[n - fade + i] * (1 - k)
    return out[: n - fade]


SOUNDS = {
    "slash": lambda: noise(0.16, 0.35, 22, 0.35, 2),
    "hit": lambda: mix(noise(0.12, 0.4, 26, 0.7, 3), tone([140], 0.12, 0.35, 18)),
    "hurt": lambda: tone([320, 250], 0.28, 0.35, 9, "square", 0.6),
    "howl": lambda: tone([392, 395], 0.7, 0.18, 2.2, "sine", 1.35),
    "pickup": lambda: mix(tone([784], 0.12, 0.3, 14), after(0.08, tone([1175], 0.24, 0.3, 10))),
    "chest": lambda: mix(noise(0.1, 0.25, 30, 0.6, 5), after(0.08, tone([523, 659], 0.35, 0.25, 7))),
    "shrine": lambda: mix(tone([392], 1.6, 0.2, 1.8), after(0.18, tone([523], 1.5, 0.2, 1.8)),
                          after(0.36, tone([659, 784], 1.5, 0.2, 1.7))),
    "ambience": ambience,
}


# --- The map -----------------------------------------------------------------------------------------------

def walkable_mask():
    walk = [[False] * MAP_W for _ in range(MAP_H)]

    def ellipse(cx, cy, rx, ry):
        for y in range(MAP_H):
            for x in range(MAP_W):
                if ((x + 0.5 - cx) / rx) ** 2 + ((y + 0.5 - cy) / ry) ** 2 <= 1.0:
                    walk[y][x] = True

    def corridor(points, radius=1.6):
        for (x0, y0), (x1, y1) in zip(points, points[1:]):
            steps = int(max(abs(x1 - x0), abs(y1 - y0)) * 3) + 1
            for s in range(steps + 1):
                ellipse(x0 + (x1 - x0) * s / steps, y0 + (y1 - y0) * s / steps, radius, radius)

    ellipse(24, 14, 13.5, 8.5)                              # the village
    ellipse(SHRINE[0], SHRINE[1] - 0.5, 4.5, 3.2)           # the shrine clearing
    for sx, sy in SHARDS:
        ellipse(sx, sy, 3.6, 3.0)
    ellipse(CHEST[0], CHEST[1], 2.8, 2.4)
    corridor([(24, 19), (24, 27)])
    corridor([(14, 17), (9, 21), (6.5, 24.5)])
    corridor([(34, 17), (39, 20), (41.5, 23.5)])
    corridor([(34, 11), (38, 7), (40.5, 5.5)])
    corridor([(14, 11), (8.5, 6.5)])
    for x in range(MAP_W):
        walk[0][x] = walk[MAP_H - 1][x] = False
    for y in range(MAP_H):
        walk[y][0] = walk[y][MAP_W - 1] = False
    return walk


POND = (30.5, 8.5, 2.9, 1.9)  # center and radii, in tiles
PLAZA = [(24.0, 14.0, 5.0, 3.3), (21.4, 12.9, 3.1, 2.3), (27.0, 15.2, 3.0, 2.2), (24.1, 26.4, 3.0, 1.9)]
PATHS = [  # (points, half width): winding, but never leaving the walkable ground
    ([(24.0, 6.4), (23.6, 9.0), (24.3, 11.4), (24.0, 14.0), (24.4, 17.2), (23.7, 20.0), (24.3, 23.0), (24.0, 25.6)], 1.05),
    ([(23.0, 14.4), (19.0, 15.2), (15.0, 15.0), (11.8, 18.4), (9.4, 21.0), (6.8, 23.6)], 0.8),
    ([(25.0, 14.6), (29.6, 14.4), (33.2, 15.2), (36.6, 18.0), (39.2, 20.0), (41.0, 22.6)], 0.8),
    ([(33.0, 15.0), (33.8, 11.6), (36.4, 9.0), (38.2, 7.2), (39.8, 6.0)], 0.7),
    ([(23.2, 12.4), (20.0, 12.3), (16.0, 12.7), (12.6, 11.0), (9.4, 7.2)], 0.7),
]


def collision_cells(walk):
    """The pond, and the forest cells that touch walkable ground (and the border): enough to fence the play
    area in without thousands of shapes."""
    pond = {(x, y) for y in range(7, 10) for x in range(28, 33) if ((x + 0.5 - 30.5) / 2.6) ** 2 + ((y + 0.5 - 8.5) / 1.7) ** 2 <= 1}
    bounds = {cell: 0 for cell in pond}
    for y in range(MAP_H):
        for x in range(MAP_W):
            if walk[y][x]:
                continue
            near = any(0 <= x + dx < MAP_W and 0 <= y + dy < MAP_H and walk[y + dy][x + dx]
                       for dx in (-1, 0, 1) for dy in (-1, 0, 1))
            if near or x in (0, MAP_W - 1) or y in (0, MAP_H - 1):
                bounds[(x, y)] = 0
    return bounds, pond


# --- The scene ---------------------------------------------------------------------------------------------

def num(v) -> str:
    if isinstance(v, bool):
        return "true" if v else "false"
    f = float(v)
    return str(int(f)) if f.is_integer() else f"{f:.4f}".rstrip("0").rstrip(".")


def ref(rel: str) -> str:
    return f'@{guid(rel)} "{rel}"'


def value(v) -> str:
    if isinstance(v, dict):  # a nested struct
        return "{ " + " ".join(f"{k} {value(x)}" for k, x in v.items()) + " }"
    if isinstance(v, list) and v and isinstance(v[0], dict):  # a list of structs
        return "[ " + " ".join(value(x) for x in v) + " ]"
    if isinstance(v, (tuple, list)):
        return "(" + " ".join(num(x) for x in v) + ")"
    if isinstance(v, str):
        return v  # an enum name or an asset reference
    return num(v)


def quoted(text: str) -> str:
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def entity_ref(name: str) -> str:
    return guid("entity/" + name)


def component(name: str, fields: dict) -> str:
    """A component block; fields left out keep the engine's defaults."""
    return "\n".join([f"  {name} {{", *[f"    {k} {value(v)}" for k, v in fields.items()], "  }"])


# --- Effects (D-088) -----------------------------------------------------------------------------------------

NIGHT = (0.55, 0.57, 0.8)  # the ambient light (sRGB)
FIRE_LIGHT = (1.0, 0.66, 0.34)
SPIRIT_LIGHT = (0.36, 0.72, 1.0)
# 2D shadows (polish 5.7, D-147): the village's fires and lamps cast them from what stands on the ground.
SHADOWS = {"shadows": True, "softness": 0.45, "shadowStrength": 1}
CASTER = component("ShadowCaster2D", {"enabled": True, "useCollider": True})  # the box at its feet


def trunk_caster(w: int, h: int) -> str:
    """A tree's shadow comes from its trunk: a circle at its foot."""
    return component("ShadowCaster2D", {"enabled": True, "useCollider": False, "shape": "Circle",
                                        "radius": max(0.2, w / 32 * 0.18), "offset": (0, -h / 32 + 0.2)})


def standing(y: float, foot: float, above: int = 0) -> dict:
    """Drawn among what stands on the ground (D-214): the Standing layer sorts by Y. `y` is the object's, `foot` where it
    stands; `above` puts parts of one thing over each other, by less than anything else could stand between."""
    return {"sortingLayer": quoted("Standing"), "order": 0, "ySortOffset": round(foot - y - above * 0.01, 4)}


def effect(order: int) -> dict:
    """Over everything that stands."""
    return {"sortingLayer": quoted("Effects"), "order": order}


def flames(drawn, width, size, rate, height, seed=1):
    """Tongues of fire: additive, so where they overlap they burn white-hot, and the bloom spreads it."""
    return {"rate": rate, "maxParticles": 48, "seed": seed, "prewarm": True, "spawnArea": (width, 0.1),
            "lifetime": (0.35, 0.65), "speed": (height * 0.6, height), "direction": 90, "spread": 18,
            "gravity": (0, 0.9), "drag": 1.4, "texture": ref("Textures/fx_flame.png"), "columns": 4,
            "startColor": (1.0, 0.5, 0.12, 0.6), "endColor": (0.85, 0.12, 0.05, 0.0), "startSize": size,
            "endSize": size * 0.5, "blend": "Additive", "emissive": 1, "brightness": 1.3} | drawn


def sparks(drawn, rate, area, seed=2):
    """Embers that drift up from a fire."""
    return {"rate": rate, "maxParticles": 24, "seed": seed, "prewarm": True, "space": "World",
            "spawnArea": (area, 0.2), "lifetime": (0.7, 1.7), "speed": (0.5, 1.4), "direction": 90, "spread": 55,
            "gravity": (0.15, 0.25), "drag": 0.7, "startColor": (1.0, 0.85, 0.4, 1.0),
            "endColor": (1.0, 0.3, 0.08, 0.0), "startSize": 0.0625, "endSize": 0.0625, "blend": "Additive",
            "emissive": 1, "brightness": 2.4} | drawn


def smoke(drawn, rate, size):
    return {"rate": rate, "maxParticles": 24, "seed": 3, "prewarm": True, "space": "World", "spawnArea": (0.25, 0.1),
            "lifetime": (1.8, 2.8), "speed": (0.35, 0.65), "direction": 82, "spread": 22, "drag": 0.15,
            "texture": ref("Textures/fx_soft.png"), "startColor": (0.42, 0.38, 0.5, 0.2),
            "endColor": (0.3, 0.3, 0.42, 0.0), "startSize": size, "endSize": size * 2.6, "emissive": 0.35} | drawn


def fireflies(area, seed):
    return {"rate": 1.1, "maxParticles": 12, "seed": seed, "prewarm": True, "space": "World", "spawnArea": area,
            "lifetime": (2.5, 5.0), "speed": (0.08, 0.32), "spread": 360, "gravity": (0, 0.03),
            "startColor": (0.92, 1.0, 0.45, 1.0), "endColor": (0.6, 1.0, 0.3, 0.0), "startSize": 0.075,
            "endSize": 0.05, "blend": "Additive", "emissive": 1, "brightness": 2.6} | effect(2)


def motes(drawn, color, area, rate, rise, brightness=2.0):
    """Little lights rising from something magical."""
    return {"rate": rate, "maxParticles": 40, "seed": 5, "prewarm": True, "space": "World", "spawnArea": area,
            "lifetime": (0.8, 1.7), "speed": (rise * 0.5, rise), "direction": 90, "spread": 25,
            "startColor": (*color, 0.9), "endColor": (*color, 0.0), "startSize": 0.1, "endSize": 0.0625,
            "blend": "Additive", "emissive": 1, "brightness": brightness} | drawn


def burst(color, end, speed, size, brightness, gravity=(0, -3.0)):
    """Emits nothing by itself: scripts move it and call Emit()."""
    return {"rate": 0, "maxParticles": 96, "seed": 9, "space": "World", "lifetime": (0.18, 0.5), "speed": speed,
            "spread": 360, "gravity": gravity, "drag": 3.0, "startColor": (*color, 1.0), "endColor": (*end, 0.0),
            "startSize": size, "endSize": size * 0.5, "blend": "Additive", "emissive": 1, "brightness": brightness} | effect(3)


class Scene:
    def __init__(self):
        self.blocks = []
        self.names = set()

    def add(self, name, pos=(0, 0), tag="", active=True, scale=(1, 1), sprite=None, collider=None, body=None,
            script=None, extra="", parent=None, light=None, particles=None):
        """`pos` is local when there's a `parent`."""
        assert name not in self.names, name
        self.names.add(name)
        lines = [f"entity {guid('entity/' + name)} {{"]
        if parent:
            assert parent in self.names, parent
            lines.append(f"  parent {guid('entity/' + parent)}")
        lines += ["  EntityInfo {", f'    name "{name}"', f'    tag "{tag}"',
                 f"    active {num(active)}", "    layer 0", "  }", "  Transform {",
                 f"    position ({num(pos[0])} {num(pos[1])} 0)", "    rotation (0 0 0 1)",
                 f"    scale ({num(scale[0])} {num(scale[1])} 1)", "  }"]
        if sprite:
            s = {"columns": 1, "rows": 1, "firstFrame": 0, "frameCount": 1, "fps": 0, "order": 0,
                 "color": (1, 1, 1, 1), "flipX": False} | sprite
            lines += ["  SpriteRenderer {", "    enabled true", f"    texture {ref(s['texture'])}",
                      f"    blend {s.get('blend', 'Alpha')}", f"    emissive {num(s.get('emissive', 0))}",
                      f"    brightness {num(s.get('brightness', 1))}",
                      f"    columns {s['columns']}", f"    rows {s['rows']}", f"    firstFrame {s['firstFrame']}",
                      f"    frameCount {s['frameCount']}", f"    fps {num(s['fps'])}",
                      "    color (" + " ".join(num(v) for v in s["color"]) + ")", f"    order {s['order']}",
                      *[f"    {k} {value(s[k])}" for k in ("sortingLayer", "ySortOffset") if k in s],
                      f"    flipX {num(s['flipX'])}", "    pixelsPerUnit 16", "  }"]
        if body:
            lines += ["  RigidBody2D {", "    enabled true", f"    type {body}", "    gravityScale 0",
                      "    linearDamping 0", "    fixedRotation true", "  }"]
        if collider:
            k = {"shape": "Box", "size": (1, 1), "radius": 0.5, "offset": (0, 0), "sensor": False} | collider
            lines += ["  Collider2D {", "    enabled true", f"    shape {k['shape']}",
                      f"    size ({num(k['size'][0])} {num(k['size'][1])})", f"    radius {num(k['radius'])}",
                      f"    offset ({num(k['offset'][0])} {num(k['offset'][1])})", "    friction 0",
                      "    restitution 0", "    density 1", f"    sensor {num(k['sensor'])}", "  }"]
        if script:
            lines.append(scripts(name, script))
        if light:
            lines.append(component("Light2D", {"enabled": True, "intensity": 1, "radius": 4, "falloff": 2} | light))
        if particles:
            lines.append(component("ParticleEmitter2D", {"enabled": True, "emitting": True} | particles))
        if extra:
            lines.append(extra)
        lines.append("}")
        self.blocks.append("\n".join(lines))

    def text(self) -> str:
        head = "# Ayana scene (docs/DECISIONS.md D-034). Generated by tools/emberwood-assets/build.py.\n"
        return head + 'ayana-scene 2\nname "Village"\n\n' + "\n\n".join(self.blocks) + "\n"


def tile_layer(name, order, cells, collision):
    flat = []
    row = []
    for (x, y), tile in sorted(cells.items(), key=lambda kv: (kv[0][1], kv[0][0])):
        row.append(f"{x} {y} {tile}")
        if len(row) == 16:
            flat.append("          " + "  ".join(row))
            row = []
    if row:
        flat.append("          " + "  ".join(row))
    return "\n".join(["      {", f'        name "{name}"', f"        order {order}", "        visible true",
                      f"        collision {num(collision)}", "        cells [", *flat, "        ]", "      }"])


def number_property(name: str, v: float) -> str:
    return "\n".join(["          {", f'            name "{name}"', "            type Number",
                      f"            number {num(v)}", "            flag false", '            text ""',
                      "            vector (0 0 0)", "          }"])


def scripts(entity: str, cls: str, properties: list = []) -> str:
    """A Scripts list holding one C# script, as the engine writes it (D-095). `properties`: number_property()s."""
    values = ["        properties []"] if not properties else ["        properties [", *properties, "        ]"]
    return "\n".join(["  Scripts {", "    entries [", "      {", f"        id {guid('script/' + entity)}",
                      "        language CSharp", '        path ""', f'        className "{cls}"',
                      "        enabled true", *values, "      }", "    ]", "  }"])


# Where each house's chimney top and ground-floor windows are, in image pixels from the left and top.
HOUSES = {"house_violet": (73, 10), "house_slate": (21, 6)}
# Tree variants: image width and height.
TREES = {"pine_a": (56, 84), "pine_b": (44, 66), "pine_c": (32, 48), "pine_far": (44, 66), "pine_far_small": (32, 48),
         "pine_d": (48, 72), "pine_far_tall": (52, 78)}


def build_scene(rng, textures) -> str:
    walk = walkable_mask()
    bounds, pond = collision_cells(walk)
    ground = Ground(MAP_W, MAP_H, walk, PATHS, PLAZA, POND)
    shadows = []  # baked into the ground under everything that doesn't move
    s = Scene()
    s.add("Ground", pos=(MAP_W / 2, MAP_H / 2), tag="Ground", sprite={"texture": "Textures/ground.png", "order": -20})
    glints, pond_x, pond_y = water_glints(ground)
    textures["pond_ripples"] = glints
    s.add("Pond Ripples", pos=(pond_x, pond_y),
          sprite={"texture": "Textures/pond_ripples.png", "columns": 4, "frameCount": 4, "fps": 3, "order": -18,
                  "emissive": 0.12})
    # The pond mirrors what stands beyond it (D-147): the oval inside the shore, over the painted water and under
    # the glints; the ground and the blob shadows (orders below -4) aren't reflected.
    s.add("Pond", pos=(POND[0], POND[1]), extra=component("Water2D", {
        "enabled": True, "shape": "Ellipse", "size": ((POND[2] - 0.3) * 2, (POND[3] - 0.3) * 2),
        "tint": (0.55, 0.72, 0.95, 1), "strength": 0.6, "fade": 0.18, "rippleAmplitude": 0.035,
        "rippleWavelength": 0.45, "rippleSpeed": 0.4, "order": -19, "reflectFromOrder": -4}))
    tilemap = "\n".join(["  Tilemap {", "    enabled true", f"    tileset {ref('Textures/collision.png')}",
                         "    columns 1", "    rows 1", "    layers [", tile_layer("Bounds", -19, bounds, True),
                         "    ]", "    activeLayer 0", "  }"])
    s.add("Collision", extra=tilemap)

    s.add("Game", script="GameManager", extra="\n".join(
        ["  AudioSource {", "    enabled true", f"    clip {ref('Audio/ambience.wav')}", "    volume 0.55",
         "    pitch 1", "    loop true", "    playOnStart true", "  }"]))
    s.add("Main Camera", pos=SPAWN, tag="MainCamera", extra="\n".join(
        ["  CameraComponent {", "    enabled true", "    mode Orthographic2D", "    viewHeight 15",
         "    pixelsPerUnit 16", "    pixelPerfect true", f"    ambientColor {value(NIGHT)}",
         "    bloomStrength 0.85", "    bloomSpread 0.68", "  }",
         component("CameraFollow2D", {"enabled": True, "target": guid("entity/Player"), "smoothing": (0.125, 0.125),
                                      "useBounds": True, "boundsMin": (0, 0), "boundsMax": (MAP_W, MAP_H)})]))

    def prop(name, texture, x, foot, columns=1, shadow=None, **kw):
        """A standing sprite whose feet are at (x, foot) in world units; its size comes from the image."""
        img = textures[texture]
        w, h = img.width // columns, img.height
        sprite = {"texture": f"Textures/{texture}.png", "columns": columns} | standing(foot + h / 32, foot)
        sprite |= kw.pop("sprite", {})
        s.add(name, pos=(x, foot + h / 32), sprite=sprite, **kw)
        if shadow is None:
            shadow = (w / 32 * 0.82, min(0.6, w / 90), 0.42)
        if shadow:
            shadows.append((x + 0.18, foot + 0.14, shadow[0], shadow[1], shadow[2]))
        return h

    def solid(w, h, sprite_h, lift=0.0, dx=0.0):
        """A box at the sprite's feet, so characters can pass behind its upper part."""
        return {"shape": "Box", "size": (w, h), "offset": (dx, -sprite_h / 32 + h / 2 + lift)}

    def glass(name, texture, x, foot, h, brightness=1.35):
        """The emissive overlay of a prop's lit panes."""
        s.add(name, pos=(x, foot + h / 32),
              sprite={"texture": f"Textures/{texture}.png", "emissive": 1, "brightness": brightness}
              | standing(foot + h / 32, foot, 1))

    # Houses: windows that stay lit, light spilling out of them, and smoking chimneys.
    for i, (x, foot, tex) in enumerate([(15.5, 17.0, "house_violet"), (32.5, 17.5, "house_slate"),
                                        (17.0, 6.8, "house_slate")], 1):
        h = prop(f"House {i}", tex, x, foot, shadow=(3.1, 0.75, 0.5), collider=solid(4.5, 1.9, 96, 0.15), extra=CASTER)
        glass(f"Window Light {i}", tex + "_windows", x, foot, h)
        s.add(f"Window Glow {i}", pos=(x, foot + 0.6), script="Flicker",
              light={"color": FIRE_LIGHT, "intensity": 1.15, "radius": 4.2, "falloff": 2.2})
        cx, cy = HOUSES[tex]
        s.add(f"Chimney Smoke {i}", pos=(x + (cx - 48) / 16, foot + (96 - cy) / 16),
              particles=smoke(standing(foot + (96 - cy) / 16, foot, 2), 2.0, 0.34))

    prop("Well", "well", 29.0, 14.4, shadow=(1.5, 0.55, 0.45), collider=solid(2.1, 0.9, 54, 0.15), extra=CASTER)
    fire = (19.5, 11.6)
    prop("Campfire", "campfire", fire[0], fire[1], shadow=False, collider=solid(1.3, 0.7, 24, 0.15))
    s.add("Campfire Coals", pos=(fire[0], fire[1] + 0.75),
          sprite={"texture": "Textures/campfire_coals.png", "emissive": 1, "brightness": 1.8}
          | standing(0.75, 0, 1))
    s.add("Campfire Fire", pos=(fire[0], fire[1] + 1.2),
          sprite={"texture": "Textures/fire_large.png", "columns": 8, "frameCount": 8, "fps": 12,
                  "emissive": 1, "brightness": 1.3} | standing(1.2, 0, 2))
    s.add("Campfire Flames", pos=(fire[0], fire[1] + 0.9), particles=flames(standing(0.9, 0, 3), 0.55, 0.4, 16, 2.1))
    s.add("Campfire Sparks", pos=(fire[0], fire[1] + 1.3), particles=sparks(standing(1.3, 0, 4), 8, 0.4))
    s.add("Campfire Smoke", pos=(fire[0], fire[1] + 2.3), particles=smoke(standing(2.3, 0, 5), 2.6, 0.4))
    s.add("Campfire Glow", pos=(fire[0], fire[1] + 0.8), script="Flicker",
          light={"color": FIRE_LIGHT, "intensity": 2.3, "radius": 7.0, "falloff": 2.0} | SHADOWS)
    for i, (x, y) in enumerate([(22.0, 19.2), (26.0, 19.2), (22.2, 23.0), (25.9, 23.0), (12.6, 12.6), (35.4, 12.6)], 1):
        prop(f"Torch {i}", "torch", x, y, shadow=(0.3, 0.18, 0.4),
             collider={"shape": "Box", "size": (0.3, 0.3), "offset": (0, -0.7)})
        s.add(f"Torch Fire {i}", pos=(x, y + 1.5),
              sprite={"texture": "Textures/fire_small.png", "columns": 8, "frameCount": 8, "fps": 11 + i % 3,
                      "emissive": 1, "brightness": 1.35} | standing(1.5, 0, 1))
        s.add(f"Torch Flame {i}", pos=(x, y + 1.4), particles=flames(standing(1.4, 0, 2), 0.14, 0.24, 9, 1.4, 20 + i))
        s.add(f"Torch Sparks {i}", pos=(x, y + 1.7), particles=sparks(standing(1.7, 0, 3), 2.2, 0.15, 40 + i))
        s.add(f"Torch Glow {i}", pos=(x, y + 1.35), script="Flicker",
              light={"color": FIRE_LIGHT, "intensity": 1.7, "radius": 4.6, "falloff": 2.0} | SHADOWS)
    for i, (x, y) in enumerate([(20.7, 16.9), (27.4, 11.6), (30.9, 16.0), (20.9, 8.7)], 1):
        h = prop(f"Lamp {i}", "lamp_post", x, y, shadow=(0.4, 0.2, 0.4),
                 collider=solid(0.35, 0.3, 44, 0.1, -0.18))
        glass(f"Lamp Glass {i}", "lamp_post_glass", x, y, h, 1.7)
        s.add(f"Lamp Glow {i}", pos=(x + 0.3, y + 1.6), script="Flicker",
              light={"color": (1.0, 0.74, 0.42), "intensity": 1.3, "radius": 3.8, "falloff": 2.0} | SHADOWS)

    # Fences, with gaps where the paths pass.
    n = 0
    for x in list(range(26, 33)) + list(range(10, 13)) + [17, 18, 29, 30]:
        n += 1
        foot = 15.6 if x < 13 else 10.9 if x >= 26 and n <= 7 else (18.9 if x < 20 else 18.4)
        prop(f"Fence {n}", "fence", x + 0.5, foot, shadow=(0.55, 0.18, 0.3), collider=solid(1.0, 0.35, 18, 0.1),
             extra=CASTER)

    # The odds and ends of a lived-in village.
    clutter = [  # texture, x, foot, collider width
        ("barrel", 18.8, 17.5, 0.8), ("barrel", 19.5, 17.0, 0.8), ("crate", 12.4, 17.0, 0.9),
        ("crate", 29.2, 17.4, 0.9), ("barrel", 28.6, 17.9, 0.8), ("cart", 34.9, 12.5, 2.2),
        ("barrel", 20.4, 7.3, 0.8), ("crate", 13.6, 7.9, 0.9), ("log_pile", 13.0, 9.1, 1.6),
        ("bench", 19.1, 9.8, 1.8), ("stump", 21.3, 10.4, 0.8), ("crate", 36.2, 12.2, 0.9),
        ("stump", 10.6, 20.0, 0.8), ("log_pile", 37.4, 18.0, 1.6),
    ]
    for i, (tex, x, foot, w) in enumerate(clutter, 1):
        prop(f"Clutter {i}", tex, x, foot, collider=solid(w, 0.45, textures[tex].height, 0.1), extra=CASTER)

    # The shrine and its (dark until lit) glow.
    prop("Shrine", "shrine", SHRINE[0], SHRINE[1], columns=2, script="Shrine", shadow=(2.0, 0.55, 0.45),
         collider=solid(2.6, 1.0, 62, 0.15))
    s.add("Shrine Glow", pos=(SHRINE[0], SHRINE[1] + 2.4), active=False, script="Flicker",
          light={"color": SPIRIT_LIGHT, "intensity": 2.6, "radius": 8.5, "falloff": 1.8},
          particles=motes(standing(2.4, 0, 1), (0.45, 0.92, 1.0), (1.8, 1.4), 22, 2.0, 2.2))

    # Pickups and the chest.
    for i, (x, y) in enumerate(SHARDS, 1):
        s.add(f"Ember Shard {i}", pos=(x, y), tag="Ember", script="EmberShard",
              sprite={"texture": "Textures/shard.png", "columns": 4, "frameCount": 4, "fps": 6,
                      "emissive": 1, "brightness": 1.35} | standing(0, -0.5),
              collider={"shape": "Circle", "radius": 0.55, "sensor": True})
        shadows.append((x, y - 0.65, 0.4, 0.18, 0.4))
        s.add(f"Shard Glow {i}", pos=(x, y), script="Flicker",
              light={"color": (1.0, 0.7, 0.3), "intensity": 1.4, "radius": 3.0, "falloff": 2.0},
              particles=motes(standing(0, -0.5, 1), (1.0, 0.62, 0.2), (0.6, 0.5), 6, 0.8))
    prop("Chest", "chest", CHEST[0], CHEST[1] - 0.4, columns=2, script="Chest",
         collider=solid(1.3, 0.6, 22, 0.1), extra=CASTER)

    # The hero and the wolves, each with a shadow of its own.
    px_, py_ = SPAWN
    s.add("Player", pos=SPAWN, tag="Player", script="PlayerController", body="Dynamic",
          sprite={"texture": "Textures/hero.png", "columns": 7, "rows": 3} | standing(0, -0.65),
          collider={"shape": "Circle", "radius": 0.34, "offset": (0, -0.38)}, extra=CASTER)
    s.add("Hero Shadow", parent="Player", pos=(0, -0.64), sprite={"texture": "Textures/shadow_hero.png", "order": -5})
    s.add("Lantern", parent="Player", pos=(0, 0.1),
          light={"color": (1.0, 0.82, 0.62), "intensity": 0.55, "radius": 3.6, "falloff": 1.6})
    s.add("Slash", pos=(px_, py_), active=False,
          sprite={"texture": "Textures/slash.png", "columns": 3, "blend": "Additive", "emissive": 1,
                  "brightness": 1.7} | effect(1))
    # Bursts the scripts move into place and Emit().
    s.add("Hit Sparks", particles=burst((1.0, 0.92, 0.65), (1.0, 0.35, 0.1), (3.0, 7.5), 0.09, 2.6))
    s.add("Wolf Burst", particles=burst((0.65, 0.92, 1.0), (0.2, 0.35, 1.0), (1.0, 4.5), 0.13, 2.4, (0, 1.5)))
    wolves = [(7.5, 23.0), (5.5, 25.8), (42.5, 22.0), (40.0, 25.2), (41.5, 6.6), (38.6, 4.6), (24.0, 22.5)]
    for i, (x, y) in enumerate(wolves, 1):
        s.add(f"Wolf {i}", pos=(x, y), tag="Enemy", script="WolfAI", body="Dynamic",
              sprite={"texture": "Textures/wolf.png", "columns": 6, "emissive": 0.55} | standing(0, -0.6),
              collider={"shape": "Circle", "radius": 0.38, "offset": (0, -0.38)}, extra=CASTER)
        s.add(f"Wolf Shadow {i}", parent=f"Wolf {i}", pos=(0, -0.52),
              sprite={"texture": "Textures/shadow_wolf.png", "order": -5})
        # Its health bar: game UI in the world (D-126), a canvas over the wolf with a progress bar.
        s.add(f"Wolf Health {i}", parent=f"Wolf {i}", pos=(0.1, 1.15), active=False,
              extra=component("UiCanvas", {"resolution": (20, 5), "renderMode": "World", "pixelsPerUnit": 16} | effect(4)))
        s.add(f"Wolf Health Track {i}", parent=f"Wolf Health {i}", extra="\n".join([
            ui_rect((0, 0), (1, 1), (0.5, 0.5), size=(0, 0)),
            component("UiImage", {"color": color("ink")}),
            component("UiProgressBar", {"value": 2, "min": 0, "max": 2, "fill": entity_ref(f"Wolf Health Fill {i}")})]))
        s.add(f"Wolf Health Fill {i}", parent=f"Wolf Health Track {i}", extra="\n".join([
            ui_rect((0, 0), (1, 1), (0.5, 0.5), size=(-4, -2)),
            component("UiImage", {"color": color("red2")})]))
        # Its spectral light and the wisps that trail behind it.
        s.add(f"Wolf Spirit {i}", parent=f"Wolf {i}", pos=(0, 0),
              light={"color": SPIRIT_LIGHT, "intensity": 1.15, "radius": 2.4, "falloff": 1.8},
              particles={"rate": 13, "maxParticles": 24, "seed": 60 + i, "space": "World", "spawnArea": (1.9, 0.35),
                         "lifetime": (0.35, 0.8), "speed": (0.3, 0.8), "direction": 90, "spread": 35,
                         "texture": ref("Textures/fx_soft.png"), "startColor": (0.28, 0.7, 1.0, 0.55),
                         "endColor": (0.15, 0.25, 0.9, 0.0), "startSize": 0.28, "endSize": 0.08,
                         "blend": "Additive", "emissive": 1, "brightness": 1.5} | effect(0))

    # The forest: tall firs near the paths, darker ones behind them, rows staggered so crowns overlap.
    def distance_to_walk(x, y, limit=4):
        for d in range(1, limit):
            if any(0 <= x + dx < MAP_W and 0 <= y + dy < MAP_H and walk[y + dy][x + dx]
                   for dx in range(-d, d + 1) for dy in range(-d, d + 1)):
                return d
        return limit

    trees = 0
    for y in range(MAP_H - 1, -1, -1):
        for x in range(MAP_W):
            if walk[y][x] or (x + (y % 2)) % 2:
                continue
            if any(((x + 0.5 + dx - POND[0]) / (POND[2] + 0.7)) ** 2 + ((y + 0.5 + dy - POND[1]) / (POND[3] + 0.7)) ** 2 < 1
                   for dx in (-1, 0, 1) for dy in (0, 1, 2)):
                continue
            if 13.5 <= x + 0.5 <= 20.5 and 5.5 <= y + 0.5 <= 8.5:
                continue  # the third house stands here
            depth = distance_to_walk(x, y)
            south_of_open = any(0 <= y + k < MAP_H and walk[y + k][x] for k in (1, 2, 3))
            if depth >= 3:
                variant = rng.choice(["pine_far", "pine_far", "pine_far_small", "pine_far_tall", "pine_d"])
            elif south_of_open:  # in front of the play area: smaller, so they hide less
                variant = rng.choice(["pine_b", "pine_c", "pine_c", "pine_c"])
            else:
                variant = rng.choice(["pine_a", "pine_a", "pine_b", "pine_c", "pine_d"])
            # Scattered widely and mirrored at random, so the rows don't show.
            jx, jy = rng.uniform(-0.6, 0.6), rng.uniform(-0.1 if depth > 1 else 0.0, 0.75)
            flip = rng.random() < 0.5
            trees += 1
            foot = y + 0.1 + jy
            w, h = TREES[variant]
            script, extra = None, ""
            tx = x + 0.5 + jx
            cy = int(foot + h / 32)
            covers = any(0 <= int(tx) + dx < MAP_W and 0 <= cy + dy < MAP_H and walk[cy + dy][int(tx) + dx]
                         for dx in (-1, 0, 1) for dy in (-1, 0, 1))
            if covers:  # its crown can cover the hero: it turns see-through then
                extra = scripts(f"Tree {trees}", "CanopyFade", [number_property("HalfWidth", w / 32 * 0.7),
                                                                number_property("HalfHeight", h / 32)])
            if depth <= 2:  # near the lights: its trunk casts a shadow (D-147)
                extra = "\n".join(x for x in (extra, trunk_caster(w, h)) if x)
            prop(f"Tree {trees}", variant, tx, foot, tag="Tree", shadow=(w / 32 * 0.8, 0.45, 0.35), extra=extra,
                 sprite={"flipX": flip})

    # Undergrowth along the forest's edge, then bushes, rocks and mushrooms on the open grass.
    edge = 0
    for y in range(2, MAP_H - 2):
        for x in range(2, MAP_W - 2):
            if walk[y][x] or distance_to_walk(x, y) != 1 or rng.random() > 0.3:
                continue
            if ((x + 0.5 - POND[0]) / 4.0) ** 2 + ((y + 0.5 - POND[1]) / 3.0) ** 2 < 1:
                continue
            edge += 1
            tex = rng.choice(["bush_a", "bush_b", "bush_a", "bush_berry"])
            prop(f"Undergrowth {edge}", tex, x + 0.5 + rng.uniform(-0.3, 0.3), y + rng.uniform(0.0, 0.4),
                 shadow=(0.7, 0.25, 0.3))
    occupied = [SPAWN, SHRINE, CHEST, fire, (29, 15), (15.5, 18), (32.5, 18.5), (17, 8)] + SHARDS
    occupied += [(x, y) for _, x, y, _ in clutter]
    count = 0
    for _ in range(4000):  # a fixed number of tries: up to 36 fit
        if count == 36:
            break
        x, y = rng.randrange(2, MAP_W - 2), rng.randrange(2, MAP_H - 2)
        if (not walk[y][x] or ground.path_distance(x + 0.5, y + 0.5) < 0.9
                or ground.plaza_distance(x + 0.5, y + 0.5) < 0.9 or ground.ellipse_distance(x + 0.5, y + 0.5, POND) < 1.0
                or 22 <= x <= 25 or any(abs(x - ox) < 2 and abs(y - oy) < 2 for ox, oy in occupied)):
            continue
        count += 1
        occupied.append((x, y))
        if count % 4 == 0:
            prop(f"Rock {count}", "rock", x + 0.5, y + 0.2, collider=solid(0.9, 0.45, 15, 0.05), extra=CASTER)
        elif count % 4 == 1:
            prop(f"Mushrooms {count}", f"mushrooms_{'a' if count % 8 == 1 else 'b'}", x + 0.5, y + 0.3,
                 shadow=(0.45, 0.16, 0.3))
        else:
            prop(f"Bush {count}", rng.choice(["bush_a", "bush_b", "bush_berry"]), x + 0.5, y + 0.2,
                 shadow=(0.75, 0.28, 0.35))

    for i, (x, y, w, h) in enumerate([(28.0, 8.8, 8, 4), (14.0, 12.0, 6, 5), (34.0, 15.0, 7, 5), (20.0, 20.0, 5, 4),
                                      (10.0, 22.0, 7, 5), (39.0, 20.0, 7, 5), (37.0, 7.0, 7, 4), (24.0, 26.0, 7, 3)], 1):
        s.add(f"Fireflies {i}", pos=(x, y), particles=fireflies((w, h), 80 + i))

    textures["ground"] = ground.paint(shadows)

    build_ui(s)
    return s.text()


# --- The game UI (polish 3.11, D-112) -------------------------------------------------------------------------

UI_RES = (480, 270)  # canvas units: 1920 x 1080 shows them 4x, crisp


def color(name: str, a: float = 1.0) -> tuple:
    r, g, b = c(name)[:3]
    return (round(r / 255, 3), round(g / 255, 3), round(b / 255, 3), a)


def ui_rect(anchor_min=(0.5, 0.5), anchor_max=None, pivot=None, pos=(0, 0), size=(100, 100)) -> str:
    return component("UiRect", {"anchorMin": anchor_min, "anchorMax": anchor_max or anchor_min,
                                "pivot": pivot or anchor_min, "position": pos, "size": size})


def panel_image(tex="ui_panel", tint=(1, 1, 1, 1)) -> str:
    border = 6 if tex == "ui_panel" else 5
    return component("UiImage", {"texture": ref(f"Textures/{tex}.png"), "color": tint, "mode": "Sliced",
                                 "border": (border, border, border, border)})


def ui_text(text, size, col=(1, 1, 1, 1), align="Center", valign="Middle", shadow=True) -> str:
    fields = {"text": quoted(text), "size": size, "color": col, "align": align, "verticalAlign": valign}
    if shadow:
        fields |= {"shadowColor": (0.03, 0.02, 0.08, 0.85), "shadowOffset": (1, 1)}
    return component("UiText", fields)


def ui_button(s, name, parent, label, method, rect):
    """A wood plate that brightens under the pointer and glows warm when the keyboard or gamepad is on it."""
    s.add(name, parent=parent, extra="\n".join([
        rect, panel_image("ui_button"),
        component("UiButton", {"normalColor": (1, 1, 1, 1), "hoverColor": (1, 0.93, 0.82, 1),
                               "pressedColor": (0.75, 0.68, 0.64, 1), "focusedColor": (1, 0.84, 0.55, 1),
                               "onClick": {"target": entity_ref("Game"), "method": quoted(method)}})]))
    s.add(f"{name} Label", parent=name, extra="\n".join([
        ui_rect((0, 0), (1, 1), (0.5, 0.5), size=(0, -2)), ui_text(label, 11, color("white"))]))


def canvas_root(s, name, order, active=True, first=None):
    fields = {"resolution": UI_RES, "scaleMode": "WholeSteps", "order": order}
    if first:
        fields["firstSelected"] = entity_ref(first)
    s.add(name, active=active, extra=component("UiCanvas", fields))


def appear(rise=16, duration=0.28):
    """A UI Tween (D-124): slides up a little and fades in each time the element shows."""
    return component("UiTween", {"start": "OnShow", "tracks": [
        {"property": "Move", "from": (0, rise), "to": (0, 0), "duration": duration, "ease": "Out"},
        {"property": "Fade", "fromAlpha": 0, "toAlpha": 1, "duration": duration, "ease": "Out"}]})


def shade(s, name, parent, alpha):
    s.add(name, parent=parent, extra="\n".join([ui_rect((0, 0), (1, 1), (0.5, 0.5), size=(0, 0)),
                                               component("UiImage", {"color": (0.02, 0.015, 0.06, alpha)})]))


def build_ui(s):
    """Canvases come last in the scene, so they draw over the world. Entity references (a canvas's first
    selected button) are written before the entity exists, which the scene format allows."""
    # The HUD: hearts and ember slots in a framed column in the top-left corner; a banner at the top and a
    # prompt at the bottom, which GameManager fills in and shows for a while.
    canvas_root(s, "HUD", 0)
    s.add("Hud Panel", parent="HUD", extra="\n".join([
        ui_rect((0, 0), pos=(6, 6), size=(10, 10)), panel_image(),
        component("UiLayout", {"mode": "Column", "spacing": 3, "padding": (7, 7, 7, 7), "align": "Start",
                               "fitContent": True})]))
    for row, (sheet_name, count, size) in {"Hearts": ("hearts", 5, (13, 11)), "Embers": ("slots", 3, (13, 16))}.items():
        s.add(row, parent="Hud Panel", extra="\n".join([
            ui_rect((0, 0), size=(10, 10)),
            component("UiLayout", {"mode": "Row", "spacing": 2, "align": "Center", "fitContent": True})]))
        for i in range(1, count + 1):
            name = f"Heart {i}" if row == "Hearts" else f"Ember Slot {i}"
            s.add(name, parent=row, extra="\n".join([
                ui_rect(size=size), component("UiImage", {"texture": ref(f"Textures/{sheet_name}.png"),
                                                          "columns": 2, "frame": 0})]))
    s.add("Banner", parent="HUD", active=False, extra="\n".join([
        ui_rect((0.5, 0), pos=(0, 18), size=(300, 56)), panel_image(), appear(-10)]))
    s.add("Banner Title", parent="Banner", extra="\n".join([
        ui_rect((0, 0), (1, 0), (0.5, 0), pos=(0, 9), size=(-20, 20)), ui_text("Emberwood", 16, color("fire4"))]))
    s.add("Banner Text", parent="Banner", extra="\n".join([
        ui_rect((0, 0), (1, 0), (0.5, 0), pos=(0, 30), size=(-20, 16)), ui_text("", 9.5, color("white"))]))
    s.add("Prompt", parent="HUD", active=False, extra="\n".join([
        ui_rect((0.5, 1), pos=(0, -12), size=(230, 24)), panel_image(), appear(8)]))
    s.add("Prompt Text", parent="Prompt", extra="\n".join([
        ui_rect((0, 0), (1, 1), (0.5, 0.5), size=(-16, 0)), ui_text("", 9.5, color("white"))]))

    # The title screen, over the village at night until Start is pressed.
    canvas_root(s, "Title Screen", 10, first="Start")
    shade(s, "Title Shade", "Title Screen", 0.62)
    s.add("Title", parent="Title Screen", extra="\n".join([
        ui_rect(pos=(0, -58), size=(420, 48)), ui_text("Emberwood", 40, color("fire4"))]))
    s.add("Subtitle", parent="Title Screen", extra="\n".join([
        ui_rect(pos=(0, -24), size=(420, 20)), ui_text("First Night", 14, color("spirit4"))]))
    s.add("How To Play", parent="Title Screen", extra="\n".join([
        ui_rect(pos=(0, 10), size=(420, 30)),
        ui_text("Move with WASD or the arrows, swing your sword with Space.\n"
                "Find the three ember shards and light the shrine.", 9, color("white", 0.9))]))
    ui_button(s, "Start", "Title Screen", "Start", "StartGame", ui_rect(pos=(0, 56), size=(96, 26)))

    # The pause menu (Escape) and the end of the game.
    canvas_root(s, "Pause Menu", 20, active=False, first="Resume")
    shade(s, "Pause Shade", "Pause Menu", 0.5)
    s.add("Pause Panel", parent="Pause Menu", extra="\n".join([
        ui_rect(size=(150, 10)), panel_image(), appear(),
        component("UiLayout", {"mode": "Column", "spacing": 6, "padding": (12, 10, 12, 12), "align": "Stretch",
                               "fitContent": True})]))
    s.add("Paused", parent="Pause Panel", extra="\n".join([ui_rect(size=(0, 22)), ui_text("Paused", 16, color("fire4"))]))
    ui_button(s, "Resume", "Pause Panel", "Resume", "Resume", ui_rect(size=(0, 24)))
    ui_button(s, "Restart", "Pause Panel", "Start Over", "StartOver", ui_rect(size=(0, 24)))

    canvas_root(s, "Win Menu", 20, active=False, first="Play Again")
    shade(s, "Win Shade", "Win Menu", 0.35)
    s.add("Win Panel", parent="Win Menu", extra="\n".join([
        ui_rect(pos=(0, -40), size=(250, 10)), panel_image(), appear(24, 0.4),
        component("UiLayout", {"mode": "Column", "spacing": 5, "padding": (12, 10, 12, 12), "align": "Center",
                               "fitContent": True})]))
    s.add("Win Title", parent="Win Panel", extra="\n".join([
        ui_rect(size=(226, 22)), ui_text("The shrine burns again!", 16, color("spirit4"))]))
    s.add("Win Text", parent="Win Panel", extra="\n".join([
        ui_rect(size=(226, 16)), ui_text("Emberwood is safe for the night.", 10, color("fire4"))]))
    ui_button(s, "Play Again", "Win Panel", "Play Again", "StartOver", ui_rect(size=(110, 24)))


def textures_for_the_village() -> dict:
    textures = {
        "hero": characters.hero_sheet(), "wolf": characters.wolf_sheet(),
        "shadow_hero": characters.shadow(18, 8), "shadow_wolf": characters.shadow(32, 10),
        "pine_a": scenery.pine(3, 56, 84, 6), "pine_b": scenery.pine(8, 44, 66, 5), "pine_c": scenery.pine(5, 32, 48, 4),
        "pine_far": scenery.pine(12, 44, 66, 5, 0.42), "pine_far_small": scenery.pine(9, 32, 48, 4, 0.42),
        "pine_d": scenery.pine(21, 48, 72, 7, 0.12), "pine_far_tall": scenery.pine(27, 52, 78, 6, 0.55),
        "bush_a": scenery.bush(11), "bush_b": scenery.bush(12), "bush_berry": scenery.bush(13, 24, 18, "red3"),
        "rock": scenery.rock(1), "mushrooms_a": scenery.mushrooms(1), "mushrooms_b": scenery.mushrooms(2),
        "barrel": scenery.barrel(), "crate": scenery.crate(), "stump": scenery.stump(), "log_pile": scenery.log_pile(),
        "bench": scenery.bench(), "cart": scenery.cart(), "well": scenery.well(), "fence": scenery.fence(),
        "campfire": scenery.campfire(), "campfire_coals": scenery.campfire_coals(), "torch": scenery.torch(),
        "chest": scenery.chest_sheet(), "shard": scenery.shard_sheet(), "shrine": scenery.shrine_sheet(),
        "slash": fx.slash_sheet(), "fire_large": fx.flame_core(16, 22), "fire_small": fx.flame_core(10, 14),
        "fx_flame": fx.flame_particles(), "fx_soft": fx.soft_particles(),
        "hearts": ui.hearts_sheet(), "slots": ui.slot_sheet(), "ui_panel": ui.panel(24, 24), "ui_button": ui.button(),
        "collision": Image.new("RGBA", (16, 16), (0, 0, 0, 0)),  # the Bounds layer's tile: invisible
    }
    textures["house_violet"], textures["house_violet_windows"] = scenery.house_gable(21, "violet")
    textures["house_slate"], textures["house_slate_windows"] = scenery.house_wide(22, "slate")
    textures["lamp_post"], textures["lamp_post_glass"] = scenery.lamp_post()
    return textures


def build(out: str) -> None:
    rng = random.Random(36)
    textures = textures_for_the_village()
    scene = build_scene(rng, textures)  # also paints the ground, with the shadows of what stands on it
    for name, img in textures.items():
        asset(out, f"Textures/{name}.png", png(img))
    for name, make in SOUNDS.items():
        asset(out, f"Audio/{name}.wav", wav(make()))
    asset(out, "Scenes/Village.scene", scene.encode())
    # Textures an earlier version made and this one doesn't.
    folder = os.path.join(out, "Textures")
    for file in sorted(os.listdir(folder)):
        if file.split(".")[0] not in textures:
            os.remove(os.path.join(folder, file))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", default=os.path.join(ROOT, "samples", "emberwood", "Assets"))
    build(ap.parse_args().out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
