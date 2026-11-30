"""The village ground, painted as one image: grass, winding dirt paths, an irregular cobbled square, a pond with
banks and the forest floor, with natural edges between them and soft shadows under whatever stands on it. CC0.

Image pixel (px, py) is the world point (px / 16, map_height - py / 16)."""

from __future__ import annotations

import math
import random
from PIL import Image

from palette import RAMPS, Noise, new

TILE = 16

# Small hand-placed details. Letters are steps of the grass ramp.
TUFTS = [
    ["..e..", "e.d.e", "dcdcd", ".bcb."],
    [".e...", ".d.e.", "cdcd.", ".bc.."],
    ["e...e", ".d.d.", ".cdc.", "..b.."],
]


def segment_distance(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    length = dx * dx + dy * dy
    t = 0.0 if length == 0 else max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / length))
    return math.hypot(px - ax - dx * t, py - ay - dy * t)


class Ground:
    def __init__(self, width: int, height: int, walk: list, paths: list, plaza: list, pond: tuple, seed: int = 7):
        """`paths`: [(points, radius)], `plaza`: [(cx, cy, rx, ry)] ellipses, `pond`: (cx, cy, rx, ry), in tiles."""
        self.w, self.h = width, height
        self.walk, self.paths, self.plaza, self.pond = walk, paths, plaza, pond
        self.rng = random.Random(seed)
        self.warp = Noise(seed + 1)
        self.tone = Noise(seed + 2)
        self.fine = Noise(seed + 3)

    # --- Fields (distances in tiles; negative is inside) -------------------------------------------------------

    def path_distance(self, x, y):
        best = 99.0
        for points, radius in self.paths:
            for (ax, ay), (bx, by) in zip(points, points[1:]):
                best = min(best, segment_distance(x, y, ax, ay, bx, by) - radius)
        return best

    @staticmethod
    def ellipse_distance(x, y, e):
        cx, cy, rx, ry = e
        return (math.hypot((x - cx) / rx, (y - cy) / ry) - 1.0) * min(rx, ry)

    def plaza_distance(self, x, y):
        return min(self.ellipse_distance(x, y, e) for e in self.plaza)

    def open_amount(self, x, y):
        """1 on walkable ground, 0 in the forest, blended between tile centers."""
        gx, gy = x - 0.5, y - 0.5
        x0, y0 = math.floor(gx), math.floor(gy)
        fx, fy = gx - x0, gy - y0

        def cell(cx, cy):
            return 1.0 if 0 <= cx < self.w and 0 <= cy < self.h and self.walk[cy][cx] else 0.0

        top = cell(x0, y0) * (1 - fx) + cell(x0 + 1, y0) * fx
        bottom = cell(x0, y0 + 1) * (1 - fx) + cell(x0 + 1, y0 + 1) * fx
        return top * (1 - fy) + bottom * fy

    # --- Painting ----------------------------------------------------------------------------------------------

    def paint(self, shadows: list) -> Image.Image:
        """`shadows`: (x, foot, rx, ry, strength) in world units, under static things."""
        wpx, hpx = self.w * TILE, self.h * TILE
        img = new(wpx, hpx)
        out = img.load()
        grass, dirt, forest = RAMPS["grass"], RAMPS["dirt"], RAMPS["pine"]
        kind = [[0] * wpx for _ in range(hpx)]  # 0 forest, 1 grass, 2 dirt, 3 cobble, 4 water, 5 bank
        stones = self.stones(wpx, hpx)

        for py in range(hpx):
            for px in range(wpx):
                x, y = px / TILE, self.h - py / TILE
                warp = (self.warp.at(x * 1.7, y * 1.7) - 0.5) * 0.8 + (self.fine.at(x * 5.0, y * 5.0) - 0.5) * 0.3
                tone = self.tone.at(x * 0.55, y * 0.55) + (self.fine.at(x * 3.1, y * 3.1) - 0.5) * 0.35
                dither = ((px * 3 + py * 5) % 7) / 7.0 * 0.07

                pond = self.ellipse_distance(x, y, self.pond) + warp * 0.6
                plaza = self.plaza_distance(x, y) + warp * 0.9
                path = self.path_distance(x, y) + warp
                if pond < 0:
                    water = RAMPS["water"]
                    depth = min(1.0, -pond / 1.1)
                    shade = 3 if depth < 0.14 else 2 if depth + dither < 0.42 else 1
                    if depth > 0.7 and tone + dither < 0.52:
                        shade = 0
                    color, k = water[shade], 4
                elif pond < 0.42:
                    stone = stones[py][px]
                    color = RAMPS["stone"][1 + stone[0] % 3] if stone[1] > 0 else RAMPS["dirt"][0]
                    k = 5
                elif plaza < 0 or (plaza < 0.7 and stones[py][px][0] % 5 < 1 + int((0.7 - plaza) * 3)):
                    number, inner, lit = stones[py][px]
                    if inner <= 0:  # the gaps: dirt, with moss here and there
                        color = grass[2] if tone > 0.62 and number % 3 == 0 else RAMPS["stone"][0]
                    else:
                        base = 2 + (1 if number % 7 > 3 else 0) - (1 if tone < 0.38 else 0)
                        color = RAMPS["stone"][max(1, min(5, base + lit))]
                    k = 3
                elif path < 0:
                    value = tone + dither
                    shade = 3 if value > 0.62 else 2 if value > 0.36 else 1
                    if path > -0.16:
                        shade = 1
                    color, k = dirt[shade], 2
                else:
                    openness = self.open_amount(x + warp * 0.9, y + warp * 0.9)
                    value = tone + dither
                    if openness > 0.5:
                        shade = 3 if value > 0.68 else 2 if value > 0.38 else 1
                        color, k = grass[shade], 1
                    elif openness > 0.28:
                        color, k = grass[1 if value > 0.5 else 0], 1
                    else:
                        color, k = forest[2 if value > 0.72 else 1 if value > 0.42 else 0], 0
                kind[py][px] = k
                out[px, py] = (*color, 255)

        self.details(img, kind, wpx, hpx)
        self.shade(img, shadows)
        return img

    def stones(self, wpx, hpx):
        """Irregular cobbles: a jittered grid of cells; each pixel knows its stone, whether it's inside the stone
        (not in a gap) and how it's lit (top edges catch light, bottom edges fall off)."""
        cw, ch = 11, 8
        rng = random.Random(91)
        seeds = {}
        for gy in range(-1, hpx // ch + 2):
            for gx in range(-1, wpx // cw + 2):
                shift = cw // 2 if gy % 2 else 0
                seeds[(gx, gy)] = (gx * cw + shift + rng.randrange(2, cw - 2), gy * ch + rng.randrange(2, ch - 2),
                                   rng.randrange(1000))

        def owner(px, py):
            gx, gy = px // cw, py // ch
            best, second, number = 1e9, 1e9, 0
            for dy in (-1, 0, 1):
                for dx in (-2, -1, 0, 1):
                    s = seeds.get((gx + dx, gy + dy))
                    if s is None:
                        continue
                    d = math.hypot(px - s[0], (py - s[1]) * 1.35)
                    if d < best:
                        best, second, number = d, best, s[2]
                    elif d < second:
                        second = d
            return number, second - best

        grid = [[owner(px, py) for px in range(wpx)] for py in range(hpx)]
        out = []
        for py in range(hpx):
            row = []
            for px in range(wpx):
                number, edge = grid[py][px]
                inner = 1 if edge > 1.25 else 0
                lit = 0
                if inner:
                    above = grid[max(0, py - 2)][px]
                    below = grid[min(hpx - 1, py + 2)][px]
                    if above[0] != number or above[1] <= 1.25:
                        lit = 1
                    elif below[0] != number or below[1] <= 1.25:
                        lit = -1
                row.append((number, inner, lit))
            out.append(row)
        return out

    def details(self, img, kind, wpx, hpx):
        rng = self.rng
        out = img.load()
        grass, dirt, stone, water = RAMPS["grass"], RAMPS["dirt"], RAMPS["stone"], RAMPS["water"]
        letters = {"a": grass[0], "b": grass[1], "c": grass[3], "d": grass[4], "e": grass[5]}

        def dot(px, py, color, only=None):
            if 0 <= px < wpx and 0 <= py < hpx and (only is None or kind[py][px] in only):
                out[px, py] = (*color, 255)

        # Blades that hang over the edges of paths, stones and banks.
        for py in range(2, hpx - 1):
            for px in range(wpx):
                if kind[py][px] in (2, 3, 5) and kind[py + 1][px] == 1 and rng.random() < 0.34:
                    tall = rng.choice([1, 2, 2, 3])
                    for i in range(tall):
                        dot(px, py - i, grass[3 if i < tall - 1 else 4])
                elif kind[py][px] in (2, 5) and kind[py - 1][px] == 1:
                    dot(px, py, dirt[0])  # the bank's shadow below the grass
        # Tufts, pebbles and flowers.
        for _ in range(wpx * hpx // 230):
            px, py = rng.randrange(wpx - 6), rng.randrange(hpx - 6)
            if kind[py + 3][px + 2] == 1:
                for dy, row in enumerate(rng.choice(TUFTS)):
                    for dx, ch in enumerate(row):
                        if ch != ".":
                            dot(px + dx, py + dy, letters[ch], (1,))
            elif kind[py][px] == 0:
                for i in range(rng.randrange(2, 5)):  # ferns and fallen needles
                    dot(px + i, py - i // 2, RAMPS["pine"][3], (0,))
                    dot(px + i, py + i // 2 + 1, RAMPS["pine"][2], (0,))
        for _ in range(wpx * hpx // 900):
            px, py = rng.randrange(1, wpx - 4), rng.randrange(1, hpx - 3)
            if kind[py][px] == 2:
                size = rng.choice([1, 2, 2, 3])
                for i in range(size):
                    dot(px + i, py, stone[3], (2,))
                    dot(px + i, py + 1, dirt[0], (2,))
                dot(px, py - 1, stone[4], (2,))
        petals = [(236, 228, 220), (250, 190, 70), (232, 98, 140), (150, 120, 220), (96, 190, 236)]
        for _ in range(wpx * hpx // 5200):  # flowers grow in little clusters
            px, py = rng.randrange(8, wpx - 8), rng.randrange(8, hpx - 8)
            if kind[py][px] != 1:
                continue
            color = rng.choice(petals)
            for _ in range(rng.randrange(2, 7)):
                fx, fy = px + rng.randrange(-7, 8), py + rng.randrange(-4, 5)
                if kind[fy][fx] != 1:
                    continue
                dot(fx, fy + 1, grass[1])
                dot(fx, fy + 2, grass[1])
                for dx, dy in ((1, 0), (-1, 0), (0, -1), (0, 1)):
                    dot(fx + dx, fy + dy, color, (1,))
                dot(fx, fy, (255, 232, 150), (1,))
        # Reeds and lily pads.
        cx, cy, rx, ry = self.pond
        for _ in range(26):
            a = rng.uniform(0, math.tau)
            px = int((cx + math.cos(a) * rx * rng.uniform(1.0, 1.12)) * TILE)
            py = int((self.h - cy - math.sin(a) * ry * rng.uniform(1.0, 1.12)) * TILE)
            for i in range(rng.randrange(4, 9)):
                dot(px, py - i, grass[4 if i > 3 else 3])
            dot(px, py - 8, RAMPS["wood"][4])
        for _ in range(7):
            px = int((cx + rng.uniform(-0.6, 0.6) * rx) * TILE)
            py = int((self.h - cy - rng.uniform(-0.55, 0.55) * ry) * TILE)
            for dy, half in enumerate((2, 4, 4, 2)):
                for dx in range(-half, half + 1):
                    if not (dy == 1 and dx > 1):
                        dot(px + dx, py + dy, grass[4 if dy < 2 else 3], (4,))
            for dx in range(-3, 4):
                dot(px + dx, py + 4, water[0], (4,))

    def shade(self, img, shadows):
        out = img.load()
        for x, foot, rx, ry, strength in shadows:
            cx, cy = x * TILE, (self.h - foot) * TILE
            for py in range(int(cy - ry * TILE) - 1, int(cy + ry * TILE) + 2):
                for px in range(int(cx - rx * TILE) - 1, int(cx + rx * TILE) + 2):
                    if not (0 <= px < img.width and 0 <= py < img.height):
                        continue
                    dist = ((px + 0.5 - cx) / (rx * TILE)) ** 2 + ((py + 0.5 - cy) / (ry * TILE)) ** 2
                    if dist >= 1.0:
                        continue
                    k = strength * (1.0 if dist < 0.5 else 0.55)
                    r, g, b, a = out[px, py]
                    out[px, py] = (int(r * (1 - k) + 12 * k), int(g * (1 - k) + 8 * k), int(b * (1 - k) + 34 * k), a)


def water_glints(ground: Ground, frames: int = 4):
    """Animated ripples over the pond, as a sheet the size of its bounding box. Returns (sheet, center x, y)."""
    cx, cy, rx, ry = ground.pond
    w, h = int(rx * 2 * TILE), int(ry * 2 * TILE)
    rng = random.Random(55)
    ripples = []
    while len(ripples) < 24:
        x, y = rng.randrange(3, w - 8), rng.randrange(3, h - 3)
        if ((x + 3 - w / 2) / (w / 2)) ** 2 + ((y - h / 2) / (h / 2)) ** 2 < 0.55:
            ripples.append((x, y, rng.randrange(frames)))
    out = new(w * frames, h)
    for f in range(frames):
        for x, y, phase in ripples:
            life = (f + phase) % frames
            if life == 3:
                continue
            length = [2, 4, 3][life]
            for i in range(length):
                out.putpixel((f * w + x + i - length // 2 + life, y), (*RAMPS["water"][4 if life != 1 else 5], 190))
    return out, cx, cy
