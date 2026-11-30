"""Pixel art for Emberwood (D-087): every image is drawn here from code, snapped to the Ember36 palette and
deterministic (a seeded random.Random, no time or platform input). CC0."""

from __future__ import annotations

import math
import random
from PIL import Image, ImageDraw

# --- Ember36 -------------------------------------------------------------------------------------------------
P = {
    "ink": (14, 12, 26), "night": (24, 22, 44), "night2": (36, 32, 62), "dusk": (54, 44, 84), "violet": (82, 64, 116),
    "grass0": (22, 46, 44), "grass1": (30, 62, 52), "grass2": (42, 80, 60), "grass3": (62, 104, 66),
    "grass4": (96, 132, 76), "leaf0": (18, 38, 42), "leaf1": (28, 56, 54), "leaf2": (40, 78, 66),
    "dirt0": (58, 40, 44), "dirt1": (84, 58, 54), "dirt2": (112, 80, 66), "dirt3": (142, 106, 82),
    "stone0": (48, 48, 68), "stone1": (72, 72, 94), "stone2": (100, 98, 120), "stone3": (136, 132, 152),
    "wood0": (50, 32, 36), "wood1": (84, 52, 42), "wood2": (120, 76, 50),
    "fire0": (156, 46, 38), "fire1": (222, 96, 36), "fire2": (250, 162, 44), "fire3": (255, 224, 110),
    "water0": (24, 48, 82), "water1": (36, 76, 116), "water2": (70, 130, 160),
    "cyan": (110, 226, 240), "white": (236, 232, 226), "skin": (232, 176, 132), "red": (196, 48, 60),
    "cloak": (44, 58, 104),
}
CLEAR = (0, 0, 0, 0)


def c(name: str, a: int = 255):
    r, g, b = P[name]
    return (r, g, b, a)


def new(w: int, h: int) -> Image.Image:
    return Image.new("RGBA", (w, h), CLEAR)


def px(d: ImageDraw.ImageDraw, x: int, y: int, name: str) -> None:
    d.point((x, y), fill=c(name))


def outline(img: Image.Image, color: str = "ink") -> Image.Image:
    """A 1px dark outline around the opaque pixels (the sprites read against the night ground)."""
    src = img.load()
    out = img.copy()
    dst = out.load()
    w, h = img.size
    for y in range(h):
        for x in range(w):
            if src[x, y][3] == 0:
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    nx, ny = x + dx, y + dy
                    if 0 <= nx < w and 0 <= ny < h and src[nx, ny][3] == 255:
                        dst[x, y] = c(color)
                        break
    return out


def sheet(frames: list, columns: int) -> Image.Image:
    fw, fh = frames[0].size
    rows = (len(frames) + columns - 1) // columns
    out = new(fw * columns, fh * rows)
    for i, f in enumerate(frames):
        out.paste(f, ((i % columns) * fw, (i // columns) * fh), f)
    return out


# --- Tiles (16x16, 8 columns x 4 rows) ------------------------------------------------------------------------

def speckle(d, rng, base, specks, count):
    d.rectangle([0, 0, 15, 15], fill=c(base))
    for _ in range(count):
        px(d, rng.randrange(16), rng.randrange(16), rng.choice(specks))


def grass_tile(rng, kind: int) -> Image.Image:
    img = new(16, 16)
    d = ImageDraw.Draw(img)
    speckle(d, rng, "grass1", ["grass0", "grass2"], 26)
    for _ in range(4 if kind != 3 else 14):  # blades
        x, y = rng.randrange(1, 15), rng.randrange(3, 15)
        d.line([(x, y), (x, y - 2)], fill=c("grass2"))
        px(d, x + 1, y - 1, "grass3")
    if kind == 2:  # night flowers
        for _ in range(3):
            x, y = rng.randrange(2, 14), rng.randrange(2, 14)
            col = rng.choice(["violet", "fire3", "cyan", "white"])
            for dx, dy in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)):
                px(d, x + dx, y + dy, col)
            px(d, x, y, "fire2")
    return img


def path_tile(rng, mask: int) -> Image.Image:
    """Dirt path; mask bits (N=1, E=2, S=4, W=8) mark sides that border grass: a ragged grass fringe."""
    img = new(16, 16)
    d = ImageDraw.Draw(img)
    speckle(d, rng, "dirt1", ["dirt0", "dirt2"], 34)
    for _ in range(3):
        x, y = rng.randrange(2, 13), rng.randrange(2, 13)
        d.rectangle([x, y, x + 1, y], fill=c("dirt3"))
    for side in range(4):
        if not mask & (1 << side):
            continue
        for i in range(16):
            depth = rng.choice([2, 3, 3, 4])
            for k in range(depth):
                x, y = [(i, k), (15 - k, i), (i, 15 - k), (k, i)][side]
                px(d, x, y, "grass1" if k < depth - 1 else "grass2")
    return img


def cobble_tile(rng, kind: int) -> Image.Image:
    img = new(16, 16)
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, 15, 15], fill=c("stone0"))
    offs = [(0, 0), (8, 0), (4, 5), (12, 5), (0, 10), (8, 10)]
    for ox, oy in offs:
        w = rng.choice([6, 7])
        for dx in (-16, 0, 16):
            d.rounded_rectangle([ox + dx, oy, ox + dx + w, oy + 4], radius=1,
                                fill=c(rng.choice(["stone1", "stone1", "stone2"])))
            d.line([(ox + dx + 1, oy), (ox + dx + w - 1, oy)], fill=c("stone2" if kind == 0 else "stone3"))
    if kind == 1:
        for _ in range(5):
            px(d, rng.randrange(16), rng.randrange(16), "grass2")
    return img


def water_tile(rng, phase: int) -> Image.Image:
    img = new(16, 16)
    d = ImageDraw.Draw(img)
    speckle(d, rng, "water0", ["water1"], 20)
    for y in (3 + phase, 10 - phase):
        for x in range(2, 14, 6):
            d.line([(x, y), (x + 3, y)], fill=c("water2"))
    return img


def forest_tile(rng, kind: int) -> Image.Image:
    img = new(16, 16)
    d = ImageDraw.Draw(img)
    speckle(d, rng, "grass0", ["leaf0", "grass1", "leaf1"], 40)
    if kind == 1:
        d.line([(2, 12), (7, 9), (12, 11)], fill=c("wood0"))
    return img


def tileset(seed: int) -> Image.Image:
    rng = random.Random(seed)
    tiles = [grass_tile(rng, k) for k in (0, 1, 2, 3)]          # 0-3
    tiles += [path_tile(rng, 0), cobble_tile(rng, 0), cobble_tile(rng, 1), forest_tile(rng, 0)]  # 4-7
    tiles += [water_tile(rng, 0), water_tile(rng, 1), forest_tile(rng, 1)]  # 8-10
    tiles += [new(16, 16) for _ in range(5)]                    # 11-15 spare
    tiles += [path_tile(rng, m) for m in range(16)]             # 16-31: path by grass-neighbour mask
    return sheet(tiles, 8)


# --- Characters ---------------------------------------------------------------------------------------------

HERO_W, HERO_H = 24, 24
DOWN, UP, SIDE = 0, 1, 2


def hero_frame(facing: int, pose: str, step: int) -> Image.Image:
    img = new(HERO_W, HERO_H)
    d = ImageDraw.Draw(img)
    bob = 1 if pose == "walk" and step % 2 else 0
    cx = 12
    top = 4 + bob
    # legs
    lift = [0, 1, 0, -1][step % 4] if pose == "walk" else 0
    d.rectangle([cx - 4, 18, cx - 2, 21 - max(0, lift)], fill=c("wood0"))
    d.rectangle([cx + 1, 18, cx + 3, 21 - max(0, -lift)], fill=c("wood0"))
    # cloak / body
    d.polygon([(cx - 4, top + 8), (cx + 3, top + 8), (cx + 5, 19), (cx - 6, 19)], fill=c("cloak"))
    d.line([(cx - 4, top + 9), (cx - 5, 18)], fill=c("night2"))
    d.rectangle([cx - 3, top + 13, cx + 2, top + 14], fill=c("wood2"))  # belt
    px(d, cx, top + 13, "fire3")
    # hood and face
    d.ellipse([cx - 5, top, cx + 4, top + 9], fill=c("cloak"))
    d.line([(cx - 3, top), (cx + 1, top)], fill=c("violet"))
    if facing == DOWN:
        d.rectangle([cx - 3, top + 4, cx + 2, top + 8], fill=c("skin"))
        px(d, cx - 2, top + 6, "ink")
        px(d, cx + 1, top + 6, "ink")
        d.line([(cx - 3, top + 4), (cx + 2, top + 4)], fill=c("wood1"))
    elif facing == SIDE:
        d.rectangle([cx, top + 4, cx + 3, top + 8], fill=c("skin"))
        px(d, cx + 2, top + 6, "ink")
        d.line([(cx, top + 4), (cx + 3, top + 4)], fill=c("wood1"))
    # the red scarf
    d.rectangle([cx - 4, top + 9, cx + 3, top + 10], fill=c("red"))
    flutter = step % 2
    if facing == SIDE:
        d.line([(cx - 5, top + 10), (cx - 9, top + 11 + flutter)], fill=c("red"))
        px(d, cx - 8, top + 12 + flutter, "fire0")
    elif facing == UP:
        d.line([(cx + 1, top + 11), (cx + 2, top + 16 + flutter)], fill=c("red"))
    # sword arm
    if pose == "attack":
        reach = 3 + 3 * step
        if facing == DOWN:
            d.line([(cx + 5, top + 12), (cx + 5, min(23, top + 12 + reach))], fill=c("white"))
        elif facing == UP:
            d.line([(cx + 5, top + 8), (cx + 5, max(0, top + 8 - reach))], fill=c("white"))
        else:
            d.line([(cx + 4, top + 12), (min(23, cx + 4 + reach), top + 12 - step)], fill=c("white"))
        px(d, cx + 4, top + 12, "skin")
    else:
        hand = (cx + 4, top + 12) if facing != UP else (cx - 6, top + 12)
        px(d, hand[0], hand[1], "skin")
        d.line([(hand[0], hand[1] + 1), (hand[0] + (1 if facing != UP else -1), hand[1] + 5)], fill=c("stone3"))
    return outline(img)


def hero_sheet() -> Image.Image:
    """7 columns x 3 rows (down, up, side): idle, walk x4, attack x2."""
    frames = []
    for facing in (DOWN, UP, SIDE):
        frames.append(hero_frame(facing, "idle", 0))
        frames += [hero_frame(facing, "walk", i) for i in range(4)]
        frames += [hero_frame(facing, "attack", i) for i in range(2)]
    return sheet(frames, 7)


WOLF_W, WOLF_H = 32, 24


def wolf_frame(pose: str, step: int) -> Image.Image:
    img = new(WOLF_W, WOLF_H)
    d = ImageDraw.Draw(img)
    lunge = 3 if pose == "lunge" else 0
    bob = 1 if pose == "walk" and step % 2 else 0
    y = 9 + bob - (2 if pose == "lunge" else 0)
    # legs
    swing = [(-2, 2), (0, 0), (2, -2), (0, 0)][step % 4] if pose == "walk" else (0, 0)
    if pose == "lunge":
        swing = (4, -4)
    for bx, s in ((9, swing[0]), (13, swing[1]), (20, swing[1]), (23, swing[0])):
        d.line([(bx, y + 7), (bx + s, 20)], fill=c("night2"), width=2)
    # tail, body, mane
    d.polygon([(8, y + 2), (1, y - 2 + step % 2), (3, y + 3), (8, y + 5)], fill=c("cloak"))
    d.ellipse([6, y, 23, y + 9], fill=c("night2"))
    d.ellipse([15, y - 2, 25, y + 8], fill=c("cloak"))
    # head and snout
    hx = 21 + lunge
    d.ellipse([hx, y - 3, hx + 7, y + 5], fill=c("cloak"))
    d.rectangle([hx + 5, y + 1, min(31, hx + 9), y + 3], fill=c("night2"))
    d.polygon([(hx + 1, y - 2), (hx + 2, y - 7), (hx + 4, y - 2)], fill=c("cloak"))
    px(d, hx + 4, y - 1, "cyan")
    px(d, hx + 5, y - 1, "white")
    if pose == "lunge":
        d.line([(hx + 5, y + 4), (min(31, hx + 9), y + 4)], fill=c("white"))
    # spectral flames along the back
    for i, fx in enumerate((9, 13, 17, 20)):
        h = 2 + (i + step) % 3
        d.line([(fx, y), (fx - 1, y - h)], fill=c("water2"))
        px(d, fx - 1, y - h, "cyan")
    return outline(img)


def wolf_sheet() -> Image.Image:
    """6 columns: walk x4, lunge, idle."""
    return sheet([wolf_frame("walk", i) for i in range(4)] + [wolf_frame("lunge", 0), wolf_frame("idle", 1)], 6)


# --- World props --------------------------------------------------------------------------------------------

def pine(seed: int, w: int = 32, h: int = 48) -> Image.Image:
    rng = random.Random(seed)
    img = new(w, h)
    d = ImageDraw.Draw(img)
    cx = w // 2
    d.rectangle([cx - 2, h - 10, cx + 1, h - 2], fill=c("wood1"))
    d.line([(cx - 2, h - 10), (cx - 2, h - 2)], fill=c("wood0"))
    tiers = 5
    for t in range(tiers):
        top = 2 + t * 7
        half = 5 + t * 2 + rng.randrange(2)
        d.polygon([(cx, top), (cx + half, top + 13), (cx - half - 1, top + 13)], fill=c("leaf1" if t % 2 else "leaf2"))
        d.line([(cx - half - 1, top + 13), (cx + half, top + 13)], fill=c("leaf0"))
        for _ in range(half):
            x = cx + rng.randrange(-half + 1, half)
            y = top + rng.randrange(6, 13)
            if img.getpixel((x, y))[3]:
                px(d, x, y, rng.choice(["leaf0", "grass2"]))
    return outline(img)


def bush(seed: int) -> Image.Image:
    rng = random.Random(seed)
    img = new(16, 14)
    d = ImageDraw.Draw(img)
    d.ellipse([1, 3, 9, 12], fill=c("leaf2"))
    d.ellipse([6, 2, 14, 12], fill=c("leaf1"))
    for _ in range(18):
        x, y = rng.randrange(2, 14), rng.randrange(3, 11)
        if img.getpixel((x, y))[3]:
            px(d, x, y, rng.choice(["grass2", "grass3", "leaf0"]))
    return outline(img)


def rock() -> Image.Image:
    img = new(16, 12)
    d = ImageDraw.Draw(img)
    d.polygon([(2, 10), (4, 3), (10, 1), (14, 5), (14, 10)], fill=c("stone1"))
    d.line([(4, 3), (10, 1), (13, 4)], fill=c("stone3"))
    d.line([(6, 6), (9, 10)], fill=c("stone0"))
    return outline(img)


def house(seed: int, roof: str) -> Image.Image:
    rng = random.Random(seed)
    w, h = 80, 72
    img = new(w, h)
    d = ImageDraw.Draw(img)
    # walls
    d.rectangle([8, 36, 71, 68], fill=c("dirt2"))
    for x in (8, 30, 50, 70):
        d.rectangle([x, 36, x + 1, 68], fill=c("wood1"))
    d.rectangle([8, 51, 71, 52], fill=c("wood1"))
    d.line([(10, 51), (29, 37)], fill=c("wood1"))
    d.line([(69, 51), (52, 37)], fill=c("wood1"))
    d.rectangle([8, 65, 71, 69], fill=c("stone1"))
    for x in range(9, 71, 7):
        d.line([(x, 65), (x, 69)], fill=c("stone0"))
    # door and lit windows
    d.rectangle([35, 50, 46, 68], fill=c("wood0"))
    d.rectangle([37, 52, 44, 68], fill=c("wood2"))
    px(d, 43, 60, "fire3")
    for wx in (15, 55):
        d.rectangle([wx - 1, 54, wx + 10, 63], fill=c("wood0"))
        d.rectangle([wx, 55, wx + 9, 62], fill=c("fire2"))
        d.rectangle([wx + 1, 56, wx + 3, 58], fill=c("fire3"))
        d.line([(wx + 4, 55), (wx + 4, 62)], fill=c("wood0"))
        d.line([(wx, 58), (wx + 9, 58)], fill=c("wood0"))
    # roof with shingles
    base, light = (("dusk", "violet") if roof == "violet" else ("night2", "stone1"))
    d.polygon([(2, 40), (18, 6), (62, 6), (78, 40)], fill=c(base))
    for row, y in enumerate(range(10, 40, 5)):
        inset = int(16 * (40 - y) / 34)
        d.line([(2 + inset, y), (78 - inset, y)], fill=c("ink"))
        for x in range(4 + inset + (row % 2) * 4, 76 - inset, 8):
            d.line([(x, y + 1), (x, y + 4)], fill=c("ink"))
            if rng.random() < 0.6:
                d.line([(x + 1, y + 1), (x + 4, y + 1)], fill=c(light))
    d.rectangle([18, 4, 62, 7], fill=c(light))
    d.rectangle([54, 0, 61, 14], fill=c("stone1"))  # chimney
    d.rectangle([53, 0, 62, 2], fill=c("stone2"))
    d.line([(2, 40), (78, 40)], fill=c("wood0"), width=2)
    return outline(img)


def well() -> Image.Image:
    img = new(32, 40)
    d = ImageDraw.Draw(img)
    for x in (5, 25):
        d.rectangle([x, 10, x + 1, 30], fill=c("wood1"))
    d.polygon([(1, 13), (16, 1), (31, 13)], fill=c("wood2"))
    d.line([(1, 13), (31, 13)], fill=c("wood0"))
    d.ellipse([3, 22, 29, 32], fill=c("stone2"))
    d.ellipse([6, 24, 26, 30], fill=c("water0"))
    d.rectangle([3, 27, 29, 36], fill=c("stone1"))
    d.ellipse([3, 32, 29, 39], fill=c("stone1"))
    for y, off in ((29, 0), (33, 4)):
        for x in range(4 + off, 29, 8):
            d.line([(x, y), (x, y + 3)], fill=c("stone0"))
    d.line([(16, 13), (16, 23)], fill=c("dirt3"))
    return outline(img)


def fence() -> Image.Image:
    img = new(16, 16)
    d = ImageDraw.Draw(img)
    for x in (2, 11):
        d.rectangle([x, 3, x + 2, 14], fill=c("wood2"))
        px(d, x + 1, 2, "wood2")
    for y in (6, 10):
        d.rectangle([0, y, 15, y + 1], fill=c("wood1"))
    return outline(img)


# The flames themselves are particles (D-088); these are what they burn on.

def campfire() -> Image.Image:
    img = new(24, 24)
    d = ImageDraw.Draw(img)
    for x, y in ((3, 18), (7, 21), (13, 21), (18, 18), (5, 16), (16, 16)):
        d.ellipse([x, y, x + 3, y + 2], fill=c("stone2"))
    d.line([(6, 19), (18, 16)], fill=c("wood1"), width=2)
    d.line([(6, 16), (18, 19)], fill=c("wood2"), width=2)
    return outline(img)


def campfire_coals() -> Image.Image:
    """The glowing coals, drawn over the logs as an emissive sprite."""
    img = new(24, 24)
    d = ImageDraw.Draw(img)
    d.ellipse([8, 15, 16, 19], fill=c("fire0"))
    d.ellipse([9, 16, 15, 18], fill=c("fire1"))
    for x, y, col in ((10, 16, "fire3"), (13, 17, "fire2"), (12, 15, "fire2"), (8, 17, "fire1"), (16, 18, "fire1")):
        px(d, x, y, col)
    return img


def torch() -> Image.Image:
    img = new(12, 28)
    d = ImageDraw.Draw(img)
    d.rectangle([5, 12, 6, 26], fill=c("wood1"))
    d.rectangle([3, 11, 8, 13], fill=c("stone1"))
    d.line([(4, 10), (7, 10)], fill=c("fire1"))
    return outline(img)


def flame_core(w: int, h: int, frames: int = 8) -> Image.Image:
    """The heart of a fire as an animated pixel flame: nested teardrops, dark red outside to pale yellow inside,
    leaning in a wave that climbs, with a tongue that breaks off the tip. The sheet loops."""
    out = []
    base = h - 1
    for i in range(frames):
        phase = 2 * math.pi * i / frames
        img = new(w, h)
        d = ImageDraw.Draw(img)
        for color, wide, tall in (("fire0", 1.0, 1.0), ("fire1", 0.80, 0.80), ("fire2", 0.58, 0.57),
                                  ("fire3", 0.36, 0.34), ("white", 0.15, 0.16)):
            height = (h - 4) * tall * (0.9 + 0.1 * math.sin(phase * 2 + wide * 4))
            for row in range(int(height) + 1):
                u = row / max(1.0, height)
                # Widest a little above the base, then thinning to a point.
                half = (w / 2 - 1) * wide * min(1.0, 0.55 + 3.2 * u) * (0.8 + 0.7 * u) * max(0.0, 1.0 - u) ** 0.75
                half *= 1.0 + 0.16 * math.sin(u * 9.0 - phase * 2 + wide * 3)
                lean = math.sin(u * 4.6 - phase) * u * w * 0.13
                x0, x1 = round(w / 2 - 0.5 + lean - half), round(w / 2 - 0.5 + lean + half)
                if x1 >= x0:
                    d.line([(x0, base - row), (x1, base - row)], fill=c(color))
        # The tongue that has broken off, rising.
        rise = i / frames
        tx = round(w / 2 - 0.5 + math.sin(phase + 1.3) * w * 0.16)
        ty = round(h * 0.42 - rise * h * 0.38)
        size = 1 if rise < 0.6 else 0
        d.rectangle([tx, ty, tx + size, ty + size], fill=c("fire1" if rise < 0.5 else "fire0"))
        out.append(img)
    return sheet(out, frames)


def particle_sheet(rows: list) -> Image.Image:
    """Frames of white pixels with a few alpha steps ('#' solid, '+' soft, '-' faint); emitters tint them."""
    levels = {"#": 255, "+": 165, "-": 80}
    frames = []
    for pattern in rows:
        img = new(8, 8)
        d = ImageDraw.Draw(img)
        for y, line in enumerate(pattern.split()):
            for x, ch in enumerate(line):
                if ch in levels:
                    d.point((x, y), fill=(255, 255, 255, levels[ch]))
        frames.append(img)
    return sheet(frames, len(frames))


def flame_particles() -> Image.Image:
    """Tongues of flame that thin out over a particle's life."""
    return particle_sheet([
        "........ ..-++-.. .-+##+-. .+####+. -######- -######- .+####+. ..-++-..",
        "...--... ...++... ..+##+.. .-####-. .+####+. .+####+. ..+##+.. ...--...",
        "........ ...-.... ...++... ..+##+.. ..+###-. ..-##+.. ...++... ........",
        "........ ........ ...-.... ...+#... ..-##-.. ...+-... ........ ........",
    ])


def soft_particles() -> Image.Image:
    """A soft round puff: smoke, wisps and halos."""
    return particle_sheet([
        "..----.. .-++++-. -++##++- -+####+- -+####+- -++##++- .-++++-. ..----..",
    ])


def window_light(house_image: Image.Image) -> Image.Image:
    """The lit panes of a house, alone: an emissive overlay, so windows stay bright at night."""
    lit = {c("fire2"), c("fire3")}
    out = new(*house_image.size)
    src, dst = house_image.load(), out.load()
    for y in range(54, 64):
        for x in range(house_image.size[0]):
            if src[x, y] in lit and not 34 <= x <= 47:
                dst[x, y] = src[x, y]
    return out


def chest_sheet() -> Image.Image:
    frames = []
    for is_open in (False, True):
        img = new(20, 20)
        d = ImageDraw.Draw(img)
        d.rectangle([2, 10, 17, 17], fill=c("wood2"))
        if is_open:
            d.rectangle([2, 3, 17, 8], fill=c("wood1"))
            d.rectangle([3, 9, 16, 11], fill=c("fire3"))
        else:
            d.rounded_rectangle([2, 5, 17, 11], radius=3, fill=c("wood1"))
        for x in (4, 15):
            d.rectangle([x, 10, x, 17], fill=c("stone3"))
        d.rectangle([9, 11, 10, 13], fill=c("fire3"))
        frames.append(outline(img))
    return sheet(frames, 2)


def shard_sheet() -> Image.Image:
    frames = []
    for i in range(4):
        img = new(16, 18)
        d = ImageDraw.Draw(img)
        lift = [0, 1, 2, 1][i]
        top = 2 + 2 - lift
        d.polygon([(8, top), (12, top + 6), (8, top + 11), (4, top + 6)], fill=c("fire2"))
        d.polygon([(8, top), (8, top + 11), (4, top + 6)], fill=c("fire1"))
        d.line([(8, top + 2), (10, top + 5)], fill=c("fire3"))
        px(d, 8, top + 5, "white")
        frames.append(outline(img))
    return sheet(frames, 4)


def shrine_sheet() -> Image.Image:
    frames = []
    for lit in (False, True):
        img = new(40, 48)
        d = ImageDraw.Draw(img)
        d.rectangle([4, 40, 35, 46], fill=c("stone1"))
        d.rectangle([8, 36, 31, 40], fill=c("stone2"))
        d.polygon([(13, 36), (15, 10), (20, 4), (25, 10), (27, 36)], fill=c("stone1"))
        d.line([(15, 10), (20, 4), (25, 10)], fill=c("stone3"))
        glow = "cyan" if lit else "stone0"
        d.polygon([(20, 14), (23, 20), (20, 28), (17, 20)], fill=c(glow))
        if lit:
            d.line([(20, 17), (20, 24)], fill=c("white"))
            for x, y in ((9, 16), (31, 12), (7, 30), (33, 28), (20, 0)):
                px(d, x, y, "cyan")
        for x in (6, 32):
            d.rectangle([x, 28, x + 2, 40], fill=c("stone2"))
        frames.append(outline(img))
    return sheet(frames, 2)


def slash_sheet() -> Image.Image:
    frames = []
    for i, (start, end) in enumerate(((-70, 0), (-40, 55), (20, 75))):
        img = new(32, 32)
        d = ImageDraw.Draw(img)
        d.arc([4, 4, 27, 27], start, end, fill=c("fire2"), width=4 - i)
        d.arc([6, 6, 25, 25], start + 8, end - 6, fill=c("fire3"), width=3 - min(i, 1))
        d.arc([8, 8, 23, 23], start + 20, end - 18, fill=c("white"), width=1)
        frames.append(img)
    return sheet(frames, 3)


def hearts_sheet() -> Image.Image:
    frames = []
    for full in (True, False):
        img = new(11, 11)
        d = ImageDraw.Draw(img)
        shape = ["..XX.XX..", ".XXXXXXX.", ".XXXXXXX.", ".XXXXXXX.", "..XXXXX..", "...XXX...", "....X...."]
        for y, row in enumerate(shape):
            for x, ch in enumerate(row):
                if ch == "X":
                    px(d, x + 1, y + 2, "red" if full else "night2")
        if full:
            px(d, 3, 4, "white")
            px(d, 4, 3, "fire2")
        frames.append(outline(img))
    return sheet(frames, 2)


def slot_sheet() -> Image.Image:
    """HUD ember slots: empty, filled."""
    frames = []
    for full in (False, True):
        img = new(12, 14)
        d = ImageDraw.Draw(img)
        d.polygon([(6, 1), (10, 7), (6, 12), (2, 7)], fill=c("fire2" if full else "night2"))
        if full:
            d.line([(6, 3), (8, 6)], fill=c("fire3"))
        frames.append(outline(img, "ink" if full else "stone1"))
    return sheet(frames, 2)


# --- Text banners (a 5x7 pixel font drawn here) ----------------------------------------------------------------

FONT = {
    "A": "01110 10001 10001 11111 10001 10001 10001", "B": "11110 10001 11110 10001 10001 10001 11110",
    "C": "01110 10001 10000 10000 10000 10001 01110", "D": "11110 10001 10001 10001 10001 10001 11110",
    "E": "11111 10000 11110 10000 10000 10000 11111", "F": "11111 10000 11110 10000 10000 10000 10000",
    "G": "01110 10001 10000 10111 10001 10001 01110", "H": "10001 10001 11111 10001 10001 10001 10001",
    "I": "11111 00100 00100 00100 00100 00100 11111", "J": "00111 00010 00010 00010 00010 10010 01100",
    "K": "10001 10010 11100 10010 10001 10001 10001", "L": "10000 10000 10000 10000 10000 10000 11111",
    "M": "10001 11011 10101 10101 10001 10001 10001", "N": "10001 11001 10101 10011 10001 10001 10001",
    "O": "01110 10001 10001 10001 10001 10001 01110", "P": "11110 10001 10001 11110 10000 10000 10000",
    "R": "11110 10001 10001 11110 10100 10010 10001", "S": "01111 10000 01110 00001 00001 00001 11110",
    "T": "11111 00100 00100 00100 00100 00100 00100", "U": "10001 10001 10001 10001 10001 10001 01110",
    "V": "10001 10001 10001 10001 10001 01010 00100", "W": "10001 10001 10001 10101 10101 11011 10001",
    "X": "10001 01010 00100 00100 00100 01010 10001", "Y": "10001 01010 00100 00100 00100 00100 00100",
    "0": "01110 10011 10101 10101 11001 10001 01110", "1": "00100 01100 00100 00100 00100 00100 01110",
    "2": "01110 10001 00001 00110 01000 10000 11111", "3": "11110 00001 01110 00001 00001 00001 11110",
    "4": "10010 10010 10010 11111 00010 00010 00010", "!": "00100 00100 00100 00100 00100 00000 00100",
    ".": "00000 00000 00000 00000 00000 00000 00100", ":": "00000 00100 00000 00000 00000 00100 00000",
    "-": "00000 00000 00000 11111 00000 00000 00000", "/": "00001 00010 00010 00100 01000 01000 10000",
}


def banner(lines: list, width: int = 220) -> Image.Image:
    height = 10 * len(lines) + 8
    img = new(width, height)
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([0, 0, width - 1, height - 1], radius=3, fill=c("ink", 215), outline=c("violet"))
    for i, (text, color) in enumerate(lines):
        total = len(text) * 6 - 1
        x = (width - total) // 2
        for ch in text:
            if ch != " ":
                for ry, row in enumerate(FONT[ch].split()):
                    for rx, bit in enumerate(row):
                        if bit == "1":
                            px(d, x + rx, 5 + i * 10 + ry, color)
            x += 6
    return img
