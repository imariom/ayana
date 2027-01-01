#!/usr/bin/env python3
"""Generates the pixel art used by samples/Sandbox (MIT, like the rest of the repo).

Run from the repository root:  python3 tools/gen_sample_art.py
Writes PNGs into samples/Sandbox/Assets/Textures/. Output is deterministic.
No third-party modules: PNGs are encoded with zlib directly.
"""

import os
import random
import struct
import zlib

OUT = os.path.join("samples", "Sandbox", "Assets", "Textures")
T = 16  # tile / frame size in pixels


class Image:
    def __init__(self, w, h, fill=(0, 0, 0, 0)):
        self.w, self.h = w, h
        self.px = [list(fill) for _ in range(w * h)]

    def set(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            if len(c) == 3:
                c = (*c, 255)
            self.px[y * self.w + x] = list(c)

    def rect(self, x0, y0, w, h, c):
        for y in range(y0, y0 + h):
            for x in range(x0, x0 + w):
                self.set(x, y, c)

    def save(self, path):
        raw = b"".join(
            b"\x00" + bytes(v for p in self.px[y * self.w:(y + 1) * self.w] for v in p) for y in range(self.h)
        )

        def chunk(tag, data):
            return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

        png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", self.w, self.h, 8, 6, 0, 0, 0))
        png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
        with open(path, "wb") as f:
            f.write(png)


def shade(c, k):
    return tuple(max(0, min(255, int(v * k))) for v in c[:3])


# Palette (matches the 2D mockup's colors loosely)
GRASS = (76, 175, 80)
GRASS_D = (46, 125, 50)
DIRT = (121, 85, 61)
DIRT_D = (93, 64, 47)
STONE = (120, 124, 138)
STONE_D = (88, 92, 104)
BRICK = (158, 92, 70)
WOOD = (150, 110, 70)
WATER = (64, 120, 200)
SKIN = (240, 176, 120)
SHIRT = (74, 110, 190)
PANTS = (52, 64, 98)
HAIR = (90, 56, 36)
GOLD = (255, 200, 60)
GOLD_D = (210, 150, 30)
SLIME = (110, 200, 110)
SLIME_D = (60, 150, 70)


def noise_tile(img, ox, oy, base, dark, rnd, density=0.18):
    img.rect(ox, oy, T, T, base)
    for y in range(T):
        for x in range(T):
            if rnd.random() < density:
                img.set(ox + x, oy + y, dark)


def tileset():
    """8 x 4 tiles of 16 px. Row 0: terrain, row 1: platforms/blocks, row 2: decor, row 3: background."""
    rnd = random.Random(7)
    img = Image(8 * T, 4 * T)
    # Row 0: grass top, dirt, stone, grass left edge, grass right edge, dirt deep, stone brick, sand
    noise_tile(img, 0, 0, DIRT, DIRT_D, rnd)
    img.rect(0, 0, T, 5, GRASS)
    for x in range(T):
        img.set(x, 5 + (x * 7 % 3 == 0), GRASS_D)
    noise_tile(img, T, 0, DIRT, DIRT_D, rnd)
    noise_tile(img, 2 * T, 0, STONE, STONE_D, rnd, 0.25)
    for i, edge in enumerate((0, T - 1)):
        ox = (3 + i) * T
        noise_tile(img, ox, 0, DIRT, DIRT_D, rnd)
        img.rect(ox, 0, T, 5, GRASS)
        img.rect(ox + edge - (0 if edge == 0 else 2), 0, 3, 10, GRASS)
    noise_tile(img, 5 * T, 0, DIRT_D, shade(DIRT_D, 0.8), rnd)
    ox = 6 * T  # stone brick
    img.rect(ox, 0, T, T, STONE)
    for y in (0, 8):
        img.rect(ox, y, T, 1, STONE_D)
    for y, xs in ((1, (0, 8)), (9, (4, 12))):
        for x in xs:
            img.rect(ox + x, y, 1, 7, STONE_D)
    noise_tile(img, 7 * T, 0, (222, 196, 140), (196, 170, 112), rnd)
    # Row 1: platform left/mid/right, crate, brick, question block, water top, water
    for i in range(3):
        ox = i * T
        img.rect(ox, T, T, 6, WOOD)
        img.rect(ox, T + 6, T, 1, shade(WOOD, 0.6))
        img.rect(ox, T, T, 1, shade(WOOD, 1.25))
        if i == 0:
            img.rect(ox, T, 1, 6, shade(WOOD, 0.6))
        if i == 2:
            img.rect(ox + T - 1, T, 1, 6, shade(WOOD, 0.6))
    ox = 3 * T  # crate
    img.rect(ox, T, T, T, WOOD)
    img.rect(ox, T, T, 2, shade(WOOD, 0.6))
    img.rect(ox, 2 * T - 2, T, 2, shade(WOOD, 0.6))
    for d in range(T):
        img.set(ox + d, T + d, shade(WOOD, 0.7))
    ox = 4 * T  # brick
    img.rect(ox, T, T, T, BRICK)
    for y in (T + 3, T + 7, T + 11, T + 15):
        img.rect(ox, y, T, 1, shade(BRICK, 0.6))
    ox = 5 * T  # bonus block
    img.rect(ox, T, T, T, GOLD)
    img.rect(ox, T, T, 1, shade(GOLD, 1.1))
    img.rect(ox + 6, T + 4, 4, 2, GOLD_D)
    img.rect(ox + 8, T + 6, 2, 3, GOLD_D)
    img.rect(ox + 7, T + 11, 2, 2, GOLD_D)
    ox = 6 * T  # water top
    img.rect(ox, T, T, T, WATER)
    for x in range(T):
        img.set(ox + x, T + (1 if x % 4 < 2 else 0), shade(WATER, 1.4))
    img.rect(7 * T, T, T, T, WATER)
    # Row 2: flower, bush, rock, sign, mushroom, spikes, ladder, door
    oy = 2 * T
    img.rect(0 + 7, oy + 8, 2, 8, GRASS_D)
    img.rect(0 + 5, oy + 4, 6, 4, (230, 90, 110))
    img.rect(0 + 7, oy + 5, 2, 2, GOLD)
    for x in range(T):
        h = 6 + int(3 * abs(((x - 8) / 8.0)) * -1 + 3)
        img.rect(T + x, oy + T - h, 1, h, GRASS if x % 3 else GRASS_D)
    img.rect(2 * T + 3, oy + 9, 10, 7, STONE)
    img.rect(2 * T + 5, oy + 7, 6, 2, STONE)
    img.rect(2 * T + 4, oy + 9, 3, 2, shade(STONE, 1.2))
    img.rect(3 * T + 7, oy + 8, 2, 8, WOOD)
    img.rect(3 * T + 2, oy + 2, 12, 7, shade(WOOD, 1.15))
    img.rect(4 * T + 7, oy + 9, 2, 7, (240, 230, 210))
    img.rect(4 * T + 3, oy + 5, 10, 5, (210, 60, 60))
    img.set(4 * T + 6, oy + 6, (255, 255, 255))
    img.set(4 * T + 10, oy + 7, (255, 255, 255))
    for i in range(4):
        for y in range(8):
            img.rect(5 * T + i * 4 + (y // 2), oy + 8 + y, 4 - (y // 2) * 2 + 0 if y < 4 else 1, 1, STONE_D)
    img.rect(6 * T + 2, oy, 2, T, WOOD)
    img.rect(6 * T + 12, oy, 2, T, WOOD)
    for y in range(1, T, 4):
        img.rect(6 * T + 2, oy + y, 12, 2, WOOD)
    img.rect(7 * T + 2, oy + 1, 12, 15, shade(WOOD, 0.8))
    img.rect(7 * T + 11, oy + 9, 2, 2, GOLD)
    # Row 3: background bricks / cave (darker, for back layers)
    for i in range(8):
        noise_tile(img, i * T, 3 * T, (40, 48, 70), (32, 38, 58), rnd, 0.12)
    img.save(os.path.join(OUT, "tileset.png"))
    relief(img).save(os.path.join(OUT, "tileset_normal.png"))


def relief(img, size=16, strength=3.0):
    """A normal map: what's darker lies deeper. Each tile by itself, as if it went on past its edges. Green is up."""
    out = Image(img.w, img.h, (128, 128, 255, 255))

    def height(x, y):
        r, g, b, a = img.px[y * img.w + x]
        return (0.3 * r + 0.59 * g + 0.11 * b) / 255.0 if a else 0.0

    for y in range(img.h):
        for x in range(img.w):
            tx, ty = x // size * size, y // size * size
            left, right = height(tx + (x - 1) % size, y), height(tx + (x + 1) % size, y)
            above, below = height(x, ty + (y - 1) % size), height(x, ty + (y + 1) % size)
            n = ((left - right) * strength, (below - above) * strength, 1.0)
            long = sum(v * v for v in n) ** 0.5
            out.px[y * img.w + x] = list(round(127.5 + 127.5 * v / long) for v in n) + [255]
    return out


def player():
    """6 frames of 16 x 16: idle, run 1-4, jump."""
    img = Image(6 * T, T)
    for f in range(6):
        ox = f * T
        bob = 1 if f in (2, 4) else 0
        img.rect(ox + 5, 1 + bob, 6, 5, SKIN)          # head
        img.rect(ox + 5, 1 + bob, 6, 2, HAIR)          # hair
        img.set(ox + 9, 3 + bob, (30, 30, 30))         # eye
        img.rect(ox + 4, 6 + bob, 8, 5, SHIRT)         # body
        legs = {0: (5, 9), 1: (4, 10), 2: (6, 8), 3: (3, 11), 4: (6, 8), 5: (4, 10)}[f]
        for lx in legs:
            img.rect(ox + lx, 11 + bob, 2, 4 - bob if f != 5 else 3, PANTS)
        if f == 5:
            img.rect(ox + 2, 6, 2, 3, SKIN)            # arms up
            img.rect(ox + 12, 6, 2, 3, SKIN)
        else:
            img.rect(ox + 3, 7 + bob, 1, 3, SKIN)
            img.rect(ox + 12, 7 + bob, 1, 3, SKIN)
    img.save(os.path.join(OUT, "player.png"))


def coin():
    img = Image(4 * T, T)
    for f, w in enumerate((10, 6, 2, 6)):
        ox = f * T + (T - w) // 2
        img.rect(ox, 3, w, 10, GOLD)
        img.rect(ox, 3, w, 1, shade(GOLD, 1.15))
        img.rect(ox, 12, w, 1, GOLD_D)
        if w >= 6:
            img.rect(ox + w // 2 - 1, 6, 2, 4, GOLD_D)
    img.save(os.path.join(OUT, "coin.png"))


def slime():
    img = Image(2 * T, T)
    for f in range(2):
        ox = f * T
        top = 6 if f == 0 else 8
        img.rect(ox + 2, top + 2, 12, T - top - 3, SLIME)
        img.rect(ox + 4, top, 8, 2, SLIME)
        img.rect(ox + 2, T - 2, 12, 1, SLIME_D)
        img.set(ox + 6, top + 3, (20, 40, 20))
        img.set(ox + 10, top + 3, (20, 40, 20))
        img.rect(ox + 4, top + 1, 2, 1, (200, 255, 200))
    img.save(os.path.join(OUT, "slime.png"))


def sky():
    """Parallax background, repeating sideways: gradient sky with two mountain ranges."""
    w, h = 256, 144
    img = Image(w, h)
    for y in range(h):
        t = y / (h - 1)
        c = (int(36 + 70 * t), int(60 + 80 * t), int(110 + 70 * t))
        img.rect(0, y, w, 1, c)
    rnd = random.Random(3)
    for layer, (base, color) in enumerate(((70, (52, 72, 110)), (100, (40, 56, 88)))):
        height, line = base, []
        for x in range(w):
            height += rnd.choice((-1, 0, 0, 1))
            height = max(base - 25, min(base + 10, height))
            line.append(height)
        rise = line[-1] - line[0]  # spread over the whole width, so that the picture repeats without a step
        for x in range(w):
            height = line[x] - round(rise * x / (w - 1))
            img.rect(x, height, 1, h - height, color)
    img.save(os.path.join(OUT, "sky.png"))


# 3x5 pixel font for the HUD and banners.
FONT = {
    "0": ["111", "101", "101", "101", "111"], "1": ["010", "110", "010", "010", "111"],
    "2": ["111", "001", "111", "100", "111"], "3": ["111", "001", "111", "001", "111"],
    "4": ["101", "101", "111", "001", "001"], "5": ["111", "100", "111", "001", "111"],
    "6": ["111", "100", "111", "101", "111"], "7": ["111", "001", "010", "010", "010"],
    "8": ["111", "101", "111", "101", "111"], "9": ["111", "101", "111", "001", "111"],
    "C": ["111", "100", "100", "100", "111"], "L": ["100", "100", "100", "100", "111"],
    "E": ["111", "100", "110", "100", "111"], "A": ["010", "101", "111", "101", "101"],
    "R": ["110", "101", "110", "101", "101"], "!": ["1", "1", "1", "0", "1"], " ": ["0", "0", "0", "0", "0"],
}


def draw_text(img, ox, oy, text, color, scale=1, outline=(20, 20, 30)):
    """Pixel text with a 1px outline. Returns the width in pixels."""
    x = ox
    for ch in text:
        glyph = FONT[ch]
        w = len(glyph[0])
        for gy, row in enumerate(glyph):
            for gx, bit in enumerate(row):
                if bit == "1":
                    for dy in range(-1, scale + 1):  # outline first
                        for dx in range(-1, scale + 1):
                            px, py = x + gx * scale + dx, oy + gy * scale + dy
                            if 0 <= px < img.w and 0 <= py < img.h and img.px[py * img.w + px][3] == 0:
                                img.set(px, py, outline)
        for gy, row in enumerate(glyph):
            for gx, bit in enumerate(row):
                if bit == "1":
                    img.rect(x + gx * scale, oy + gy * scale, scale, scale, color)
        x += (w + 1) * scale
    return x - ox


def digits():
    """10 frames of 8 x 12: the digits 0-9 (score HUD)."""
    img = Image(10 * 8, 12)
    for d in range(10):
        draw_text(img, d * 8 + 1, 1, str(d), (255, 255, 255), scale=2)
    img.save(os.path.join(OUT, "digits.png"))


def clear_banner():
    """'CLEAR!' in gold on a dark pill, 96 x 24 (shown when the level is finished)."""
    img = Image(96, 24)
    img.rect(2, 2, 92, 20, (30, 26, 48, 230))
    img.rect(4, 0, 88, 2, (30, 26, 48, 230))
    img.rect(4, 22, 88, 2, (30, 26, 48, 230))
    draw_text(img, (96 - 70) // 2, 5, "CLEAR!", GOLD, scale=3)
    img.save(os.path.join(OUT, "clear.png"))


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    tileset()
    player()
    coin()
    slime()
    sky()
    digits()
    clear_banner()
    print("wrote", ", ".join(sorted(os.listdir(OUT))))
