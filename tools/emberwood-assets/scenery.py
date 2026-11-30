"""Everything that stands in the village and the forest. All lit from the upper left. CC0."""

from __future__ import annotations

import math
import random
from PIL import Image, ImageDraw

from palette import c, canvas, new, opaque, outline, put, rim, sheet, step

# --- Foliage --------------------------------------------------------------------------------------------------


def pine(seed: int, w: int, h: int, tiers: int, dim: float = 0.0) -> Image.Image:
    """A fir: overlapping skirts of branches with ragged, drooping edges. `dim` pushes it back into the night."""
    rng = random.Random(seed)
    img, d = canvas(w, h)
    cx = w // 2
    trunk = max(2, w // 12)
    d.rectangle([cx - trunk, h - h // 5, cx + trunk - 1, h - 2], fill=c("wood2"))
    d.rectangle([cx - trunk, h - h // 5, cx - trunk + 1, h - 2], fill=c("wood3"))
    d.rectangle([cx + trunk - 2, h - h // 5, cx + trunk - 1, h - 2], fill=c("wood1"))
    d.line([(cx - trunk - 2, h - 2), (cx + trunk + 1, h - 2)], fill=c("wood1"))
    spacing = (h - h // 5 - 6) / (tiers + 0.7)
    for t in range(tiers - 1, -1, -1):  # bottom first, so each skirt covers the one below
        top = 1 + int(t * spacing)
        bottom = int(top + spacing * 1.85) + 2
        half = int((w / 2 - 2) * (0.34 + 0.66 * (t + 1) / tiers)) + rng.randrange(-1, 2)
        jag = [rng.randrange(0, 4) for _ in range(w)]
        # The shadow this skirt casts on the one below it.
        for x in range(cx - half, cx + half + 1):
            for y in range(bottom - 2, bottom + 4):
                if opaque(img, x, y):
                    put(img, x, y, "pine0")
        for dx in range(-half, half + 1):
            x = cx + dx
            u = dx / max(1, half)
            y0 = int(top + abs(u) ** 1.15 * (bottom - top) * 0.72)
            droop = int((1 - abs(u)) * 3)
            y1 = bottom - 3 + droop + (jag[x % w] if x % 2 else jag[(x - 1) % w] // 2)
            for y in range(y0, y1 + 1):
                shade = 2
                if u < -0.18:
                    shade = 3
                elif u > 0.38:
                    shade = 1
                if y > y1 - 3:
                    shade -= 1
                if y < y0 + 2 and u < 0.2:
                    shade += 1
                put(img, x, y, step("pine", shade))
        # Needle clusters: short strokes, brighter toward the light.
        for _ in range(half * 2):
            dx = rng.randrange(-half + 1, half)
            u = dx / max(1, half)
            x = cx + dx
            y = int(top + abs(u) ** 1.15 * (bottom - top) * 0.72) + rng.randrange(2, max(3, bottom - top - 4))
            shade = (4 if rng.random() < 0.8 else 5) if u < 0.1 else (3 if u < 0.45 else 2)
            side = -1 if dx < 0 else 1
            for i in range(rng.choice([2, 3, 3])):
                if opaque(img, x + side * i, y + i // 2 + 1):
                    put(img, x + side * i, y + i // 2, step("pine", shade - (1 if i == 2 else 0)))
    if dim > 0:
        px = img.load()
        for y in range(h):
            for x in range(w):
                r, g, b, a = px[x, y]
                if a:
                    px[x, y] = (int(r * (1 - dim) + 12 * dim), int(g * (1 - dim) + 20 * dim),
                                int(b * (1 - dim) + 48 * dim), a)
    return outline(img, 0.3)


def leaf_clump(img: Image.Image, rng, cx: float, cy: float, r: float, ramp: str = "pine") -> None:
    """A round mass of leaves, shaded as a ball, with a ragged edge and single leaves picked out."""
    for y in range(int(cy - r) - 2, int(cy + r) + 3):
        for x in range(int(cx - r) - 2, int(cx + r) + 3):
            dist = math.hypot(x - cx, (y - cy) * 1.1)
            if dist > r + rng.uniform(-1.4, 0.8):
                continue
            light = (-(x - cx) * 0.55 - (y - cy) * 0.85) / max(1.0, r)
            shade = 3 + (1 if light > 0.4 else 0) - (1 if light < -0.15 else 0) - (1 if light < -0.55 else 0)
            put(img, x, y, step(ramp, shade))
    for _ in range(int(r * r / 3)):
        a, k = rng.uniform(0, math.tau), math.sqrt(rng.random()) * r * 0.85
        x, y = int(cx + math.cos(a) * k), int(cy + math.sin(a) * k)
        up = math.sin(a) < 0.2
        if opaque(img, x, y) and opaque(img, x + 1, y + 1):
            put(img, x, y, step(ramp, 5 if up else 2))
            put(img, x + 1, y, step(ramp, 4 if up else 1))


def bush(seed: int, w: int = 24, h: int = 18, berries: str | None = None) -> Image.Image:
    rng = random.Random(seed)
    img = new(w, h)
    for cx, cy, r in ((w * 0.3, h * 0.62, h * 0.34), (w * 0.68, h * 0.64, h * 0.33), (w * 0.49, h * 0.42, h * 0.38)):
        leaf_clump(img, rng, cx, cy, r, "grass" if seed % 2 else "pine")
    if berries:
        for _ in range(9):
            x, y = rng.randrange(4, w - 4), rng.randrange(3, h - 5)
            if opaque(img, x, y) and opaque(img, x + 1, y + 1):
                put(img, x, y, berries)
                put(img, x + 1, y, berries)
                put(img, x, y + 1, step("pine", 1))
    return outline(img, 0.3)


# --- Stone and wood -------------------------------------------------------------------------------------------


def rock(seed: int, w: int = 20, h: int = 15) -> Image.Image:
    rng = random.Random(seed)
    img, d = canvas(w, h)
    top = [(2, h - 3), (rng.randrange(3, 6), h // 2 - 1), (w // 2 - 2, 2), (w - rng.randrange(5, 8), 1),
           (w - 3, h // 2), (w - 2, h - 3)]
    d.polygon(top + [(w - 4, h - 1), (4, h - 1)], fill=c("stone2"))
    d.polygon([top[1], top[2], top[3], (w // 2 + 1, h // 2)], fill=c("stone3"))
    d.line([top[1], top[2], top[3]], fill=c("stone4"))
    d.polygon([top[3], top[4], top[5], (w - 4, h - 1), (w // 2 + 1, h // 2)], fill=c("stone1"))
    d.line([(w // 2 + 1, h // 2), (w // 2 - 1, h - 2)], fill=c("stone1"))
    for _ in range(w // 2):  # moss on the shoulder
        x, y = rng.randrange(3, w - 6), rng.randrange(2, h // 2 + 2)
        if opaque(img, x, y):
            put(img, x, y, rng.choice(["grass3", "grass4", "grass2"]))
    return outline(rim(img, (14, 16, 28)))


def end_grain(d: ImageDraw.ImageDraw, box) -> None:
    d.ellipse(box, fill=c("wood4"))
    x0, y0, x1, y1 = box
    d.ellipse([x0 + 2, y0 + 1, x1 - 2, y1 - 1], outline=c("wood3"))
    d.point(((x0 + x1) // 2, (y0 + y1) // 2), fill=c("wood2"))


def barrel() -> Image.Image:
    img, d = canvas(16, 21)
    for x in range(1, 15):
        u = (x - 7.5) / 7
        bulge = int((1 - u * u) * 1.6)
        shade = 4 if -0.7 < u < -0.2 else 3 if u < 0.3 else 2 if u < 0.7 else 1
        d.line([(x, 4 - bulge), (x, 17 + bulge)], fill=step("wood", shade))
        if x % 3 == 0:
            d.line([(x, 4 - bulge), (x, 17 + bulge)], fill=step("wood", shade - 1))
        for band in (6, 15):
            d.line([(x, band + bulge), (x, band + 1 + bulge)], fill=step("stone", shade))
    end_grain(d, [1, 1, 14, 6])
    return outline(img)


def crate(seed: int = 1) -> Image.Image:
    img, d = canvas(17, 18)
    d.rectangle([1, 6, 15, 16], fill=c("wood3"))
    d.rectangle([1, 1, 15, 5], fill=c("wood4"))
    for x0, y0, x1, y1 in ((1, 6, 15, 7), (1, 15, 15, 16), (1, 6, 2, 16), (14, 6, 15, 16)):
        d.rectangle([x0, y0, x1, y1], fill=c("wood2"))
    d.line([(3, 14), (13, 8)], fill=c("wood4"), width=2)
    d.line([(1, 1), (15, 1)], fill=c("wood5"))
    for x in (6, 11):
        d.line([(x, 2), (x, 5)], fill=c("wood3"))
    for x, y in ((2, 7), (14, 7), (2, 15), (14, 15)):
        put(img, x, y, "stone4")
    return outline(img)


def stump() -> Image.Image:
    img, d = canvas(18, 15)
    d.polygon([(2, 12), (3, 5), (14, 5), (16, 12), (12, 14), (9, 12), (5, 14)], fill=c("wood2"))
    for x in (4, 7, 11, 13):
        d.line([(x, 7), (x, 12)], fill=c("wood1"))
    d.line([(3, 6), (3, 11)], fill=c("wood3"))
    end_grain(d, [2, 2, 15, 8])
    return outline(img)


def log_pile() -> Image.Image:
    img, d = canvas(30, 18)
    for x, y in ((1, 9), (10, 9), (19, 9), (6, 2), (15, 2)):
        d.ellipse([x, y, x + 9, y + 8], fill=c("wood2"))
        end_grain(d, [x + 1, y + 1, x + 8, y + 7])
    return outline(img)


def mushrooms(seed: int) -> Image.Image:
    img, d = canvas(14, 11)
    for x, y, r in ((4, 5, 3), (9, 3, 4)):
        d.rectangle([x - 1, y, x, y + 4], fill=c("plaster4"))
        d.chord([x - r, y - r + 1, x + r, y + r - 1], 180, 360, fill=c("red3" if seed % 2 else "spirit3"))
        put(img, x - 1, y - r + 2, "white")
        put(img, x + 1, y - 1, "plaster5")
    return outline(img)


def fence() -> Image.Image:
    img, d = canvas(16, 18)
    for y in (7, 12):
        d.rectangle([0, y, 15, y + 1], fill=c("wood2"))
        d.line([(0, y), (15, y)], fill=c("wood4"))
    for x in (2, 10):
        d.rectangle([x, 4, x + 3, 16], fill=c("wood3"))
        d.line([(x, 4), (x, 16)], fill=c("wood4"))
        d.line([(x + 3, 4), (x + 3, 16)], fill=c("wood1"))
        d.polygon([(x, 4), (x + 1, 2), (x + 2, 2), (x + 3, 4)], fill=c("wood5"))
        put(img, x + 1, 7, "wood0")
        put(img, x + 1, 12, "wood0")
    return outline(img)


def bench() -> Image.Image:
    img, d = canvas(34, 16)
    for x in (3, 27):
        d.rectangle([x, 8, x + 3, 14], fill=c("wood1"))
    d.rectangle([1, 5, 32, 9], fill=c("wood3"))
    d.line([(1, 5), (32, 5)], fill=c("wood5"))
    d.line([(1, 9), (32, 9)], fill=c("wood2"))
    d.rectangle([2, 1, 31, 2], fill=c("wood4"))
    for x in (4, 28):
        d.rectangle([x, 1, x + 1, 5], fill=c("wood2"))
    return outline(img)


def cart() -> Image.Image:
    img, d = canvas(46, 34)
    d.line([(30, 20), (44, 27)], fill=c("wood2"), width=2)
    d.polygon([(3, 8), (34, 8), (31, 22), (6, 22)], fill=c("wood2"))
    for y in (11, 15, 19):
        d.line([(5, y), (32, y)], fill=c("wood1"))
    d.rectangle([2, 6, 35, 9], fill=c("wood4"))
    d.line([(2, 6), (35, 6)], fill=c("wood5"))
    for x, y, color in ((9, 4, "plaster3"), (16, 3, "plaster2"), (23, 4, "plaster4"), (28, 5, "plaster3")):
        d.ellipse([x - 4, y - 3, x + 4, y + 3], fill=c(color))  # sacks
        put(img, x, y - 3, "wood3")
    for cx in (11, 28):
        d.ellipse([cx - 8, 17, cx + 8, 32], fill=c("wood1"))
        d.ellipse([cx - 6, 19, cx + 6, 30], fill=c("wood0"))
        for a in range(0, 180, 45):
            dx, dy = math.cos(math.radians(a)) * 6, math.sin(math.radians(a)) * 5.5
            d.line([(cx - dx, 24.5 - dy), (cx + dx, 24.5 + dy)], fill=c("wood3"))
        d.ellipse([cx - 2, 22, cx + 2, 27], fill=c("stone3"))
        d.arc([cx - 8, 17, cx + 8, 32], 190, 330, fill=c("wood4"), width=2)
    return outline(img)


def lamp_post() -> tuple:
    """Returns (post, glass): the glass is an emissive overlay."""
    img, d = canvas(20, 44)
    d.rectangle([6, 6, 8, 40], fill=c("wood2"))
    d.line([(6, 6), (6, 40)], fill=c("wood4"))
    d.rectangle([3, 39, 11, 42], fill=c("stone2"))
    d.line([(3, 39), (11, 39)], fill=c("stone4"))
    d.rectangle([6, 5, 17, 7], fill=c("wood3"))
    d.line([(9, 12), (14, 8)], fill=c("wood1"))
    d.line([(15, 8), (15, 10)], fill=c("stone2"))
    d.polygon([(10, 13), (13, 10), (17, 10), (19, 13)], fill=c("stone1"))
    d.rectangle([11, 14, 18, 21], fill=c("fire3"))
    d.rectangle([10, 22, 19, 23], fill=c("stone1"))
    glass, g = canvas(20, 44)
    for target in (d, g):
        target.rectangle([12, 15, 17, 20], fill=c("fire4"))
        target.rectangle([13, 16, 15, 19], fill=c("fire5"))
    for target in (d, g):
        target.line([(14, 14), (14, 21)], fill=c("wood0"))
    d.line([(11, 14), (11, 21)], fill=c("stone1"))
    d.line([(18, 14), (18, 21)], fill=c("stone1"))
    return outline(img), glass


# --- Buildings ------------------------------------------------------------------------------------------------


def shingles(img: Image.Image, mask: Image.Image, ramp: str, seed: int, slope) -> None:
    """Fills the masked area with rows of rounded shingles; `slope(x)` bends the rows along the roof."""
    rng = random.Random(seed)
    tones = {}
    for y in range(img.height):
        for x in range(img.width):
            if not mask.getpixel((x, y)):
                continue
            v = y - slope(x)
            row = int(v // 5)
            column = (x + (row % 2) * 4) // 8
            if (row, column) not in tones:
                tones[(row, column)] = rng.choice([2, 2, 3, 3, 3, 1])
            shade = tones[(row, column)]
            within_y, within_x = int(v) % 5, (x + (row % 2) * 4) % 8
            if within_y == 0:
                shade += 1
            if within_y == 4 or (within_y == 3 and within_x in (0, 7)):
                shade = 0
            elif within_x == 0:
                shade -= 1
            elif within_y == 1 and within_x in (2, 3):
                shade += 1
            if x < img.width * 0.4:
                shade += 0 if within_y else 1
            elif x > img.width * 0.68:
                shade -= 1
            put(img, x, y, step(ramp, shade))


def stone_course(d, rng, x0, y0, x1, y1) -> None:
    d.rectangle([x0, y0, x1, y1], fill=c("stone1"))
    y = y0
    row = 0
    while y < y1:
        x = x0 + (row % 2) * 3
        while x < x1:
            w = rng.randrange(5, 9)
            shade = rng.choice([2, 2, 3])
            d.rectangle([x, y + 1, min(x1, x + w - 2), min(y1, y + 3)], fill=step("stone", shade))
            d.line([(x, y + 1), (min(x1, x + w - 2), y + 1)], fill=step("stone", shade + 1))
            x += w
        y += 4
        row += 1


def plaster(img, d, rng, polygon) -> None:
    d.polygon(polygon, fill=c("plaster2"))
    xs, ys = [p[0] for p in polygon], [p[1] for p in polygon]
    for _ in range((max(xs) - min(xs)) * (max(ys) - min(ys)) // 14):
        x, y = rng.randrange(min(xs), max(xs)), rng.randrange(min(ys), max(ys))
        if img.getpixel((x, y)) == c("plaster2"):
            put(img, x, y, rng.choice(["plaster1", "plaster3", "plaster1"]))


def beam(d, a, b, width: int = 3) -> None:
    d.line([a, b], fill=c("wood2"), width=width)
    if abs(a[0] - b[0]) >= abs(a[1] - b[1]):
        d.line([(a[0], a[1] - width // 2), (b[0], b[1] - width // 2)], fill=c("wood4"))
    else:
        d.line([(a[0] - width // 2, a[1]), (b[0] - width // 2, b[1])], fill=c("wood4"))


def window(d, glass, x, y, w, h, shutters=True, flowers=None) -> None:
    """A lit window with a cross frame; the panes are copied to `glass`, the emissive overlay."""
    d.rectangle([x - 2, y - 2, x + w + 1, y + h + 1], fill=c("wood1"))
    d.line([(x - 2, y - 2), (x + w + 1, y - 2)], fill=c("wood4"))
    for target in (d, glass):
        for row in range(h):
            color = "fire4" if row < h // 3 else "fire3" if row < h * 3 // 4 else "fire2"
            target.line([(x, y + row), (x + w - 1, y + row)], fill=c(color))
        target.rectangle([x + 1, y + 1, x + w // 3, y + h // 3], fill=c("fire5"))
        target.line([(x + w // 2, y), (x + w // 2, y + h - 1)], fill=c("wood1"))
        target.line([(x, y + h // 2), (x + w - 1, y + h // 2)], fill=c("wood1"))
    if shutters:
        for sx in (x - 7, x + w + 2):
            d.rectangle([sx, y - 1, sx + 4, y + h], fill=c("wood2"))
            d.line([(sx, y - 1), (sx, y + h)], fill=c("wood4"))
            for row in range(y + 2, y + h, 3):
                d.line([(sx + 1, row), (sx + 3, row)], fill=c("wood1"))
    d.rectangle([x - 3, y + h + 2, x + w + 2, y + h + 3], fill=c("wood3"))
    if flowers is not None:
        d.rectangle([x - 2, y + h + 4, x + w + 1, y + h + 7], fill=c("wood1"))
        for fx in range(x - 1, x + w + 1, 2):
            d.line([(fx, y + h + 2), (fx, y + h + 4)], fill=c(flowers.choice(["grass3", "grass4"])))
            if flowers.random() < 0.65:
                d.point((fx, y + h + 1 + flowers.randrange(2)), fill=c(flowers.choice(["red3", "fire4", "red4", "white"])))


def door(d, x, y, w, h) -> None:
    d.rectangle([x - 2, y + 5, x + w + 1, y + h], fill=c("wood1"))
    d.pieslice([x - 2, y - 2, x + w + 1, y + 13], 180, 360, fill=c("wood1"))
    d.rectangle([x, y + 6, x + w - 1, y + h], fill=c("wood3"))
    d.pieslice([x, y, x + w - 1, y + 12], 180, 360, fill=c("wood3"))
    for px in range(x + 3, x + w - 1, 4):
        d.line([(px, y + 2), (px, y + h)], fill=c("wood2"))
    for band in (y + 9, y + h - 6):
        d.line([(x, band), (x + w - 1, band)], fill=c("stone1"))
        for px in range(x + 1, x + w, 4):
            d.point((px, band), fill=c("stone4"))
    d.rectangle([x + w - 5, y + h // 2 + 2, x + w - 4, y + h // 2 + 3], fill=c("gold"))
    d.rectangle([x - 3, y + h + 1, x + w + 2, y + h + 3], fill=c("stone3"))


def chimney(d, rng, x, y0, y1) -> None:
    stone_course(d, rng, x, y0, x + 10, y1)
    d.rectangle([x - 1, y0 - 2, x + 11, y0], fill=c("stone3"))
    d.line([(x - 1, y0 - 2), (x + 11, y0 - 2)], fill=c("stone5"))
    d.rectangle([x + 2, y0 - 2, x + 8, y0 - 1], fill=c("stone0"))


def ivy(img, rng, x, y, length) -> None:
    for i in range(length):
        x += rng.choice([-1, 0, 0, 1])
        for _ in range(3):
            put(img, x + rng.randrange(-2, 3), y + i + rng.randrange(-1, 2),
                rng.choice(["grass2", "grass3", "grass4", "pine3"]))


HOUSE_W, HOUSE_H = 96, 96


def house_gable(seed: int, roof: str) -> tuple:
    """A steep gable facing the square. Returns (house, glass)."""
    rng = random.Random(seed)
    img, d = canvas(HOUSE_W, HOUSE_H)
    glass_img, glass = canvas(HOUSE_W, HOUSE_H)
    chimney(d, rng, 68, 12, 40)
    plaster(img, d, rng, [(12, 52), (48, 16), (83, 52), (83, 86), (12, 86)])
    stone_course(d, rng, 11, 85, 84, 94)
    for a, b in (((13, 53), (82, 53)), ((13, 54), (13, 85)), ((82, 54), (82, 85)), ((34, 55), (34, 85)),
                 ((62, 55), (62, 85)), ((48, 20), (48, 31))):
        beam(d, a, b)
    beam(d, (22, 52), (40, 34), 2)
    beam(d, (74, 52), (56, 34), 2)
    window(d, glass, 43, 36, 10, 11, shutters=False)
    door(d, 41, 62, 14, 23)
    flowers = random.Random(seed + 1)
    window(d, glass, 21, 64, 11, 12, flowers=flowers)
    window(d, glass, 66, 64, 11, 12, flowers=flowers)
    # The roof: two broad slopes of shingles with a bargeboard along the gable.
    mask = Image.new("1", (HOUSE_W, HOUSE_H), 0)
    m = ImageDraw.Draw(mask)
    m.polygon([(1, 56), (46, 4), (50, 4), (95, 56), (86, 60), (48, 19), (10, 60)], fill=1)
    shingles(img, mask, roof, seed, lambda x: abs(x - 48) * 0.62)
    d = ImageDraw.Draw(img)
    for sign, x0 in ((-1, 10), (1, 86)):
        d.line([(x0, 60), (48, 19)], fill=c("wood1"), width=3)
        d.line([(x0, 59), (48, 18)], fill=c("wood4"))
        d.line([(48 + sign * 47, 56), (48 + sign * 2, 4)], fill=step(roof, 4), width=2)
    d.rectangle([45, 1, 51, 6], fill=c("wood2"))
    d.line([(45, 1), (51, 1)], fill=c("wood5"))
    ivy(img, rng, 15, 56, 24)
    return outline(img), glass_img


def house_wide(seed: int, roof: str) -> tuple:
    """Eaves to the front, with a dormer. Returns (house, glass)."""
    rng = random.Random(seed)
    img, d = canvas(HOUSE_W, HOUSE_H)
    glass_img, glass = canvas(HOUSE_W, HOUSE_H)
    chimney(d, rng, 16, 8, 36)
    plaster(img, d, rng, [(10, 52), (85, 52), (85, 86), (10, 86)])
    stone_course(d, rng, 9, 85, 86, 94)
    for a, b in (((11, 55), (11, 85)), ((84, 55), (84, 85)), ((36, 55), (36, 85)), ((60, 55), (60, 85)),
                 ((11, 55), (84, 55))):
        beam(d, a, b)
    beam(d, (13, 84), (21, 77), 2)
    beam(d, (82, 84), (74, 77), 2)
    door(d, 41, 62, 14, 23)
    flowers = random.Random(seed + 1)
    window(d, glass, 20, 63, 11, 12, flowers=flowers)
    window(d, glass, 66, 63, 11, 12, flowers=flowers)
    mask = Image.new("1", (HOUSE_W, HOUSE_H), 0)
    ImageDraw.Draw(mask).polygon([(2, 56), (15, 18), (81, 18), (94, 56)], fill=1)
    shingles(img, mask, roof, seed, lambda x: 0)
    d = ImageDraw.Draw(img)
    d.rectangle([14, 15, 82, 19], fill=step(roof, 3))
    d.line([(14, 15), (82, 15)], fill=step(roof, 5))
    for a, b in (((2, 56), (15, 18)), ((94, 56), (81, 18))):
        d.line([a, b], fill=c("wood2"), width=2)
    d.rectangle([2, 55, 94, 58], fill=c("wood2"))
    d.line([(2, 55), (94, 55)], fill=c("wood4"))
    d.line([(4, 59), (92, 59)], fill=(20, 12, 30, 150))
    # Dormer.
    plaster(img, d, rng, [(38, 34), (48, 24), (58, 34), (58, 47), (38, 47)])
    window(d, glass, 44, 34, 9, 10, shutters=False)
    d.line([(34, 36), (48, 21)], fill=step(roof, 1), width=4)
    d.line([(48, 21), (62, 36)], fill=step(roof, 0), width=4)
    d.line([(34, 34), (48, 19), (62, 34)], fill=step(roof, 4))
    ivy(img, rng, 80, 59, 18)
    return outline(img), glass_img


def well() -> Image.Image:
    rng = random.Random(8)
    img, d = canvas(44, 54)
    for x in (7, 34):
        d.rectangle([x, 14, x + 3, 42], fill=c("wood2"))
        d.line([(x, 14), (x, 42)], fill=c("wood4"))
    d.rectangle([8, 19, 36, 21], fill=c("wood1"))
    d.rectangle([20, 17, 25, 22], fill=c("wood3"))
    d.line([(22, 22), (22, 33)], fill=c("plaster3"))
    d.rectangle([19, 32, 25, 37], fill=c("wood3"))
    d.line([(19, 32), (25, 32)], fill=c("stone3"))
    d.ellipse([3, 34, 40, 46], fill=c("stone3"))
    d.ellipse([8, 36, 35, 43], fill=c("water0"))
    d.line([(14, 39), (22, 39)], fill=c("water3"))
    body, b = canvas(44, 54)
    stone_course(b, rng, 3, 40, 40, 51)
    img.alpha_composite(Image.composite(body, new(44, 54), _rounded_mask(44, 54, [3, 36, 40, 51])))
    d = ImageDraw.Draw(img)
    d.arc([3, 34, 40, 46], 0, 180, fill=c("stone5"))
    d.arc([8, 36, 35, 43], 180, 360, fill=c("stone1"))
    mask = Image.new("1", (44, 54), 0)
    ImageDraw.Draw(mask).polygon([(1, 18), (22, 1), (43, 18), (38, 20), (22, 8), (6, 20)], fill=1)
    ImageDraw.Draw(mask).polygon([(5, 17), (22, 4), (39, 17)], fill=1)
    shingles(img, mask, "violet", 4, lambda x: abs(x - 22) * 0.8)
    d = ImageDraw.Draw(img)
    d.line([(1, 18), (22, 1), (43, 18)], fill=c("violet4"))
    d.line([(6, 19), (22, 8), (38, 19)], fill=c("wood2"), width=2)
    return outline(img)


def _rounded_mask(w, h, box) -> Image.Image:
    mask = Image.new("1", (w, h), 0)
    d = ImageDraw.Draw(mask)
    x0, y0, x1, y1 = box
    d.rectangle([x0, y0 + 5, x1, y1 - 5], fill=1)
    d.ellipse([x0, y1 - 11, x1, y1], fill=1)
    d.chord([x0, y0 - 1, x1, y0 + 10], 0, 180, fill=1)
    return mask


# --- Fire, treasure and the shrine ----------------------------------------------------------------------------


def campfire() -> Image.Image:
    img, d = canvas(32, 24)
    d.line([(8, 19), (25, 13)], fill=c("wood2"), width=3)
    d.line([(8, 13), (25, 19)], fill=c("wood3"), width=3)
    d.line([(10, 17), (23, 17)], fill=c("wood1"), width=3)
    stones = [(2, 14), (3, 18), (8, 20), (15, 21), (22, 20), (26, 17), (26, 12), (5, 11), (21, 9), (10, 9)]
    for i, (x, y) in enumerate(sorted(stones, key=lambda p: p[1])):
        if y < 12:
            d.ellipse([x, y, x + 4, y + 3], fill=c("stone2"))
            d.line([(x + 1, y), (x + 3, y)], fill=c("stone4"))
    for x, y in sorted((s for s in stones if s[1] >= 12), key=lambda p: p[1]):
        d.ellipse([x, y, x + 4, y + 3], fill=c("stone2" if (x + y) % 2 else "stone3"))
        d.line([(x + 1, y), (x + 3, y)], fill=c("stone4"))
    return outline(img)


def campfire_coals() -> Image.Image:
    """The glowing coals, drawn over the logs as an emissive sprite."""
    img, d = canvas(32, 24)
    d.ellipse([10, 13, 22, 19], fill=c("fire1"))
    d.ellipse([12, 14, 20, 18], fill=c("fire2"))
    for x, y, col in ((13, 15, "fire4"), (18, 16, "fire3"), (16, 14, "fire3"), (10, 17, "fire2"), (23, 17, "fire2"),
                      (12, 13, "fire3"), (20, 13, "fire1"), (16, 17, "fire4")):
        put(img, x, y, col)
        put(img, x + 1, y, col)
    return img


def torch() -> Image.Image:
    img, d = canvas(12, 28)
    d.rectangle([5, 12, 7, 26], fill=c("wood2"))
    d.line([(5, 12), (5, 26)], fill=c("wood4"))
    d.polygon([(2, 10), (10, 10), (8, 14), (4, 14)], fill=c("stone2"))
    d.line([(2, 10), (10, 10)], fill=c("stone4"))
    d.line([(4, 9), (8, 9)], fill=c("fire2"))
    d.line([(4, 18), (8, 18)], fill=c("stone1"))
    d.rectangle([3, 26, 9, 27], fill=c("stone2"))
    return outline(img)


def chest_sheet() -> Image.Image:
    frames = []
    for is_open in (False, True):
        img, d = canvas(26, 22)
        d.rectangle([2, 10, 23, 20], fill=c("wood3"))
        for y in (13, 17):
            d.line([(2, y), (23, y)], fill=c("wood2"))
        if is_open:
            d.rectangle([2, 2, 23, 8], fill=c("wood2"))
            d.line([(2, 2), (23, 2)], fill=c("wood4"))
            d.rectangle([3, 8, 22, 11], fill=c("fire4"))
            for x, y in ((6, 8), (10, 7), (14, 8), (18, 7), (12, 9), (20, 9)):
                put(img, x, y, "fire5")
                put(img, x + 1, y, "gold")
        else:
            d.rounded_rectangle([2, 4, 23, 11], radius=4, fill=c("wood4"))
            d.line([(5, 5), (20, 5)], fill=c("wood5"))
            d.line([(2, 11), (23, 11)], fill=c("wood1"))
        for x in (4, 20):
            d.rectangle([x, 4 if not is_open else 10, x + 1, 20], fill=c("stone3"))
            d.line([(x, 4 if not is_open else 10), (x, 20)], fill=c("stone5"))
        d.rectangle([11, 11, 14, 15], fill=c("gold"))
        put(img, 12, 13, "wood0")
        frames.append(outline(img))
    return sheet(frames, 2)


def shard_sheet() -> Image.Image:
    frames = []
    for i in range(4):
        img, d = canvas(16, 20)
        top = 4 - [0, 1, 2, 1][i]
        mid = top + 7
        d.polygon([(8, top), (13, mid), (8, top + 14), (3, mid)], fill=c("fire3"))
        d.polygon([(8, top), (8, top + 14), (3, mid)], fill=c("fire2"))
        d.polygon([(8, top), (10, mid), (8, top + 14), (6, mid)], fill=c("fire4"))
        d.line([(8, top + 2), (8, mid + 3)], fill=c("fire5"))
        put(img, 5 + [0, 1, 2, 1][i], mid - 2 + i, "white")
        frames.append(outline(img, 0.42))
    return sheet(frames, 4)


def shrine_sheet() -> Image.Image:
    rng = random.Random(14)
    base, d = canvas(56, 62)
    stone_course(d, rng, 4, 50, 51, 59)
    d.rectangle([3, 48, 52, 50], fill=c("stone4"))
    stone_course(d, rng, 12, 43, 43, 48)
    d.rectangle([11, 41, 44, 43], fill=c("stone4"))
    for x in (4, 44):
        d.rectangle([x, 24, x + 7, 48], fill=c("stone2"))
        d.line([(x, 24), (x, 48)], fill=c("stone4"))
        d.line([(x + 7, 24), (x + 7, 48)], fill=c("stone1"))
        d.rectangle([x - 1, 21, x + 8, 24], fill=c("stone3"))
        d.line([(x - 1, 21), (x + 8, 21)], fill=c("stone5"))
        d.polygon([(x + 1, 21), (x + 4, 16), (x + 6, 21)], fill=c("stone2"))
    d.polygon([(17, 41), (19, 12), (28, 2), (37, 12), (39, 41)], fill=c("stone2"))
    d.polygon([(17, 41), (19, 12), (28, 2), (28, 41)], fill=c("stone3"))
    d.line([(19, 12), (28, 2), (37, 12)], fill=c("stone5"))
    d.line([(37, 12), (39, 41)], fill=c("stone1"))
    d.line([(31, 22), (34, 30), (32, 36)], fill=c("stone1"))
    for _ in range(70):
        x, y = rng.randrange(3, 53), rng.choice([rng.randrange(38, 59), rng.randrange(48, 59)])
        if opaque(base, x, y):
            put(base, x, y, rng.choice(["grass2", "grass3", "grass4"]))
    frames = []
    for lit in (False, True):
        img = base.copy()
        d = ImageDraw.Draw(img)
        main, core = ("spirit3", "spirit5") if lit else ("stone1", "stone0")
        d.polygon([(28, 12), (33, 20), (28, 29), (23, 20)], outline=c(main))
        d.polygon([(28, 16), (31, 20), (28, 25), (25, 20)], fill=c("spirit4" if lit else "stone1"))
        d.line([(28, 18), (28, 23)], fill=c(core))
        d.line([(28, 31), (28, 37)], fill=c(main))
        d.line([(25, 34), (31, 34)], fill=c(main))
        for x in (6, 46):
            for y in (29, 34, 39):
                d.line([(x + 1, y), (x + 2, y)], fill=c(main))
        if lit:
            for x, y in ((28, 7), (14, 19), (42, 16), (8, 14), (48, 12)):
                put(img, x, y, "spirit5")
        frames.append(outline(img))
    return sheet(frames, 2)
