#!/usr/bin/env python3
"""Generates the Emberwood sample's art, sounds, map and scene (D-087).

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
import art  # noqa: E402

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


def ground_layers(walk, rng):
    path = [[False] * MAP_W for _ in range(MAP_H)]

    def line(points, radius):
        for (x0, y0), (x1, y1) in zip(points, points[1:]):
            steps = int(max(abs(x1 - x0), abs(y1 - y0)) * 3) + 1
            for s in range(steps + 1):
                cx, cy = x0 + (x1 - x0) * s / steps, y0 + (y1 - y0) * s / steps
                for y in range(MAP_H):
                    for x in range(MAP_W):
                        if (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2 <= radius ** 2 and walk[y][x]:
                            path[y][x] = True

    line([(24, 7), (24, 14), (24, 25)], 1.2)
    line([(24, 14), (15, 15), (9, 21), (6.5, 23.5)], 0.9)
    line([(24, 14), (33, 15), (39, 20), (41, 22.5)], 0.9)
    line([(33, 13), (38, 7.5), (39.5, 6)], 0.8)
    line([(24, 12), (14, 11), (9.5, 7)], 0.8)
    pond = {(x, y) for y in range(7, 10) for x in range(28, 33) if ((x + 0.5 - 30.5) / 2.6) ** 2 + ((y + 0.5 - 8.5) / 1.7) ** 2 <= 1}
    cobble = {(x, y) for y in range(11, 18) for x in range(19, 30) if ((x + 0.5 - 24) / 5.2) ** 2 + ((y + 0.5 - 14) / 3.4) ** 2 <= 1}
    cobble |= {(x, y) for y in range(25, 29) for x in range(22, 27) if walk[y][x]}

    base, bounds = {}, {}
    for y in range(MAP_H):
        for x in range(MAP_W):
            if (x, y) in pond:
                base[(x, y)] = 8 if (x + y) % 2 else 9
                bounds[(x, y)] = 11
            elif (x, y) in cobble:
                base[(x, y)] = 5 if rng.random() < 0.85 else 6
            elif path[y][x]:
                mask = 0
                for bit, (dx, dy) in enumerate(((0, 1), (1, 0), (0, -1), (-1, 0))):
                    nx, ny = x + dx, y + dy
                    inside = 0 <= nx < MAP_W and 0 <= ny < MAP_H
                    if not (inside and (path[ny][nx] or (nx, ny) in cobble)):
                        mask |= 1 << bit
                base[(x, y)] = 16 + mask
            elif walk[y][x]:
                base[(x, y)] = rng.choices([0, 1, 2, 3], weights=[52, 30, 6, 12])[0]
            else:
                base[(x, y)] = 7 if rng.random() < 0.8 else 10
                # Collision on the forest cells that touch walkable ground (and the border): enough to fence
                # the play area in without thousands of shapes.
                near = any(0 <= x + dx < MAP_W and 0 <= y + dy < MAP_H and walk[y + dy][x + dx]
                           for dx in (-1, 0, 1) for dy in (-1, 0, 1))
                if near or x in (0, MAP_W - 1) or y in (0, MAP_H - 1):
                    bounds[(x, y)] = 11
    return base, bounds, path, pond


# --- The scene ---------------------------------------------------------------------------------------------

def num(v) -> str:
    if isinstance(v, bool):
        return "true" if v else "false"
    f = float(v)
    return str(int(f)) if f.is_integer() else f"{f:.4f}".rstrip("0").rstrip(".")


def ref(rel: str) -> str:
    return f'@{guid(rel)} "{rel}"'


class Scene:
    def __init__(self):
        self.blocks = []
        self.names = set()

    def add(self, name, pos=(0, 0), tag="", active=True, scale=(1, 1), sprite=None, collider=None, body=None,
            script=None, extra=""):
        assert name not in self.names, name
        self.names.add(name)
        lines = [f"entity {guid('entity/' + name)} {{", "  EntityInfo {", f'    name "{name}"', f'    tag "{tag}"',
                 f"    active {num(active)}", "    layer 0", "  }", "  Transform {",
                 f"    position ({num(pos[0])} {num(pos[1])} 0)", "    rotation (0 0 0 1)",
                 f"    scale ({num(scale[0])} {num(scale[1])} 1)", "  }"]
        if sprite:
            s = {"columns": 1, "rows": 1, "firstFrame": 0, "frameCount": 1, "fps": 0, "order": 0,
                 "color": (1, 1, 1, 1), "flipX": False} | sprite
            lines += ["  SpriteRenderer {", "    enabled true", f"    texture {ref(s['texture'])}",
                      f"    columns {s['columns']}", f"    rows {s['rows']}", f"    firstFrame {s['firstFrame']}",
                      f"    frameCount {s['frameCount']}", f"    fps {num(s['fps'])}",
                      "    color (" + " ".join(num(v) for v in s["color"]) + ")", f"    order {s['order']}",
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
            lines += ["  CSharpScript {", f'    className "{script}"', "    enabled true", "    properties []", "  }"]
        if extra:
            lines.append(extra)
        lines.append("}")
        self.blocks.append("\n".join(lines))

    def text(self) -> str:
        head = "# Ayana scene (docs/DECISIONS.md D-034). Generated by tools/emberwood-assets/build.py.\n"
        return head + 'ayana-scene 2\nname "Village"\n\n' + "\n\n".join(self.blocks) + "\n"


def sort_order(foot_y: float) -> int:
    """Higher on screen is further away: it draws first. Scripts use the same formula (World.Order)."""
    return 1000 - int(round(foot_y * 10))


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


def build_scene(rng) -> str:
    walk = walkable_mask()
    base, bounds, path, pond = ground_layers(walk, rng)
    s = Scene()
    tilemap = "\n".join(["  Tilemap {", "    enabled true", f"    tileset {ref('Textures/tiles.png')}",
                         "    columns 8", "    rows 4", "    layers [", tile_layer("Ground", -20, base, False),
                         tile_layer("Bounds", -19, bounds, True), "    ]", "    activeLayer 0", "  }"])
    s.add("Ground", tag="Ground", extra=tilemap)

    s.add("Game", script="GameManager", extra="\n".join(
        ["  AudioSource {", "    enabled true", f"    clip {ref('Audio/ambience.wav')}", "    volume 0.55",
         "    pitch 1", "    loop true", "    playOnStart true", "  }"]))
    s.add("Main Camera", pos=SPAWN, tag="MainCamera", script="CameraFollow", extra="\n".join(
        ["  CameraComponent {", "    enabled true", "    mode Orthographic2D", "    viewHeight 15",
         "    pixelsPerUnit 16", "    pixelPerfect true", "  }"]))

    def prop(name, texture, x, foot, w, h, order_offset=0, columns=1, **kw):
        """A standing sprite w x h pixels whose feet are at (x, foot) in world units."""
        sprite = {"texture": texture, "columns": columns, "order": sort_order(foot) + order_offset}
        sprite |= kw.pop("sprite", {})
        s.add(name, pos=(x, foot + h / 32), sprite=sprite, **kw)

    def solid(w, h, sprite_h, lift=0.0):
        """A box at the sprite's feet, so characters can pass behind its upper part."""
        return {"shape": "Box", "size": (w, h), "offset": (0, -sprite_h / 32 + h / 2 + lift)}

    # Village.
    for i, (x, foot, tex) in enumerate([(15.5, 17.0, "house_violet"), (32.5, 17.5, "house_slate"),
                                        (16.0, 9.0, "house_slate")], 1):
        prop(f"House {i}", f"Textures/{tex}.png", x, foot, 80, 72, collider=solid(4.2, 1.9, 72, 0.1))
        s.add(f"Window Glow {i}", pos=(x, foot + 0.5),
              sprite={"texture": "Textures/glow_warm.png", "order": 1500}, scale=(1.4, 0.8), script="Flicker")
    prop("Well", "Textures/well.png", 29.0, 14.6, 32, 40, collider=solid(1.6, 0.8, 40, 0.1))
    prop("Campfire", "Textures/campfire.png", 19.5, 11.6, 24, 24, columns=4,
         sprite={"frameCount": 4, "fps": 8}, collider=solid(1.0, 0.6, 24, 0.1))
    s.add("Campfire Glow", pos=(19.5, 12.1), sprite={"texture": "Textures/glow_warm.png", "order": 1501},
          scale=(1.9, 1.5), script="Flicker")
    for i, (x, y) in enumerate([(22.2, 19.2), (25.8, 19.2), (22.4, 23.0), (25.6, 23.0), (12.6, 12.6), (35.4, 12.6)], 1):
        prop(f"Torch {i}", "Textures/torch.png", x, y, 12, 28, columns=4,
             sprite={"frameCount": 4, "fps": 9, "firstFrame": 0},
             collider={"shape": "Box", "size": (0.3, 0.3), "offset": (0, -0.7)})
        s.add(f"Torch Glow {i}", pos=(x, y + 1.35), sprite={"texture": "Textures/glow_warm.png", "order": 1502 + i},
              script="Flicker")
    n = 0
    for x in range(26, 34):
        n += 1
        prop(f"Fence {n}", "Textures/fence.png", x + 0.5, 10.2, 16, 16, collider=solid(1.0, 0.35, 16, 0.1))
    for x in range(10, 14):
        n += 1
        prop(f"Fence {n}", "Textures/fence.png", x + 0.5, 15.6, 16, 16, collider=solid(1.0, 0.35, 16, 0.1))

    # The shrine and its (dark until lit) glow.
    prop("Shrine", "Textures/shrine.png", SHRINE[0], SHRINE[1], 40, 48, columns=2, script="Shrine",
         collider=solid(1.8, 0.9, 48, 0.1))
    s.add("Shrine Glow", pos=(SHRINE[0], SHRINE[1] + 1.6), active=False,
          sprite={"texture": "Textures/glow_cyan.png", "order": 1600}, scale=(2.4, 2.4), script="Flicker")

    # Pickups and the chest.
    for i, (x, y) in enumerate(SHARDS, 1):
        s.add(f"Ember Shard {i}", pos=(x, y), tag="Ember", script="EmberShard",
              sprite={"texture": "Textures/shard.png", "columns": 4, "frameCount": 4, "fps": 6,
                      "order": sort_order(y - 0.5)},
              collider={"shape": "Circle", "radius": 0.55, "sensor": True})
        s.add(f"Shard Glow {i}", pos=(x, y), sprite={"texture": "Textures/glow_warm.png", "order": 1520 + i},
              scale=(0.7, 0.7), script="Flicker")
    prop("Chest", "Textures/chest.png", CHEST[0], CHEST[1] - 0.4, 20, 20, columns=2, script="Chest",
         collider=solid(1.0, 0.55, 20, 0.1))

    # The hero and the wolves.
    px_, py_ = SPAWN
    s.add("Player", pos=SPAWN, tag="Player", script="PlayerController", body="Dynamic",
          sprite={"texture": "Textures/hero.png", "columns": 7, "rows": 3, "order": sort_order(py_ - 0.6)},
          collider={"shape": "Circle", "radius": 0.34, "offset": (0, -0.38)})
    s.add("Slash", pos=(px_, py_), active=False,
          sprite={"texture": "Textures/slash.png", "columns": 3, "order": 1400}, scale=(1.15, 1.15))
    wolves = [(7.5, 23.0), (5.5, 25.8), (42.5, 22.0), (40.0, 25.2), (41.5, 6.6), (38.6, 4.6), (24.0, 22.5)]
    for i, (x, y) in enumerate(wolves, 1):
        s.add(f"Wolf {i}", pos=(x, y), tag="Enemy", script="WolfAI", body="Dynamic",
              sprite={"texture": "Textures/wolf.png", "columns": 6, "order": sort_order(y - 0.6)},
              collider={"shape": "Circle", "radius": 0.38, "offset": (0, -0.38)})

    # Forest: trees on the non-walkable cells, in staggered rows; ones near the paths fade when you're behind.
    trees = 0
    for y in range(MAP_H - 1, -1, -1):
        for x in range(MAP_W):
            if walk[y][x] or (x + (y % 2)) % 2 or any((x + dx, y + dy) in pond for dx in (-1, 0, 1) for dy in (0, 1, 2)):
                continue
            below_walkable = any(0 <= y - k < MAP_H and walk[y - k][x] for k in (1, 2))
            jx, jy = rng.uniform(-0.25, 0.25), rng.uniform(0.0, 0.35)
            trees += 1
            variant = rng.choice(["pine_a", "pine_a", "pine_b"])
            foot = y + 0.1 + jy
            prop(f"Tree {trees}", f"Textures/{variant}.png", x + 0.5 + jx, foot, 32, 48, tag="Tree")
    # Trees just south of walkable ground get the fade script: their crowns cover the hero.
    faded = 0
    text_blocks = s.blocks
    for i, block in enumerate(text_blocks):
        if '    tag "Tree"' not in block:
            continue
        pos_line = next(l for l in block.splitlines() if l.strip().startswith("position"))
        tx, ty = [float(v) for v in pos_line.split("(")[1].split()[:2]]
        cx, cy = int(tx), int(ty)
        covers = any(0 <= cx + dx < MAP_W and 0 <= cy + dy < MAP_H and walk[cy + dy][cx + dx]
                     for dx in (-1, 0, 1) for dy in (0, 1))
        if covers:
            faded += 1
            text_blocks[i] = block[:-1] + '  CSharpScript {\n    className "CanopyFade"\n    enabled true\n    properties []\n  }\n}'

    # Bushes, rocks and a few details on the walkable grass.
    occupied = [SPAWN, SHRINE, CHEST, (19.5, 12), (29, 15), (15.5, 18), (32.5, 18.5), (16, 10)] + SHARDS
    count = 0
    for _ in range(4000):  # a fixed number of tries: up to 34 fit
        if count == 34:
            break
        x, y = rng.randrange(2, MAP_W - 2), rng.randrange(2, MAP_H - 2)
        if not walk[y][x] or path[y][x] or (x, y) in pond or base[(x, y)] in (5, 6) or any(abs(x - ox) < 2 and abs(y - oy) < 2 for ox, oy in occupied):
            continue
        count += 1
        occupied.append((x, y))
        if count % 4 == 0:
            prop(f"Rock {count}", "Textures/rock.png", x + 0.5, y + 0.2, 16, 12, collider=solid(0.8, 0.45, 12, 0.05))
        else:
            prop(f"Bush {count}", f"Textures/bush_{'a' if count % 2 else 'b'}.png", x + 0.5, y + 0.2, 16, 14)

    # The HUD: sprites the Hud script keeps in the camera's corners.
    for i in range(1, 6):
        s.add(f"Heart {i}", sprite={"texture": "Textures/hearts.png", "columns": 2, "order": 5000})
    for i in range(1, 4):
        s.add(f"Ember Slot {i}", sprite={"texture": "Textures/slots.png", "columns": 2, "order": 5000})
    for name in ("Banner Title", "Banner Chest", "Banner Shrine", "Banner Win", "Banner Fallen"):
        s.add(name, active=name == "Banner Title", sprite={"texture": f"Textures/{name.lower().replace(' ', '_')}.png",
                                                         "order": 6000})
    return s.text()


BANNERS = {
    "banner_title": [("EMBERWOOD: FIRST NIGHT", "fire2"), ("MOVE: WASD   SWORD: SPACE", "white"),
                     ("FIND THE 3 EMBERS", "cyan")],
    "banner_chest": [("THE CHEST HEALS YOU", "fire3")],
    "banner_shrine": [("CARRY ALL 3 EMBERS HERE", "cyan")],
    "banner_win": [("THE SHRINE BURNS AGAIN!", "cyan"), ("EMBERWOOD IS SAFE", "fire3"), ("PRESS R TO PLAY AGAIN", "white")],
    "banner_fallen": [("YOU FELL...", "red"), ("BACK AT THE VILLAGE", "white")],
}


def build(out: str) -> None:
    rng = random.Random(36)
    textures = {
        "tiles": art.tileset(1), "hero": art.hero_sheet(), "wolf": art.wolf_sheet(), "pine_a": art.pine(3),
        "pine_b": art.pine(8), "bush_a": art.bush(11), "bush_b": art.bush(12), "rock": art.rock(),
        "house_violet": art.house(21, "violet"), "house_slate": art.house(22, "slate"), "well": art.well(),
        "fence": art.fence(), "campfire": art.campfire_sheet(), "torch": art.torch_sheet(),
        "chest": art.chest_sheet(), "shard": art.shard_sheet(), "shrine": art.shrine_sheet(),
        "slash": art.slash_sheet(), "glow_warm": art.glow("fire2", 64, 62), "glow_cyan": art.glow("cyan", 64, 78),
        "hearts": art.hearts_sheet(), "slots": art.slot_sheet(),
    }
    for name, lines in BANNERS.items():
        textures[name] = art.banner(lines)
    for name, img in textures.items():
        asset(out, f"Textures/{name}.png", png(img))
    for name, make in SOUNDS.items():
        asset(out, f"Audio/{name}.wav", wav(make()))
    asset(out, "Scenes/Village.scene", build_scene(rng).encode())


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", default=os.path.join(ROOT, "samples", "emberwood", "Assets"))
    build(ap.parse_args().out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
