"""Emberwood's colors and the drawing helpers every art module uses. CC0.

Each material is a ramp from dark to light. Shadows lean to blue-violet and highlights to warm, and the night
itself comes from the engine's lights (D-088), so the art is painted in a neutral twilight."""

from __future__ import annotations

import random
from PIL import Image, ImageDraw

RAMPS = {
    "grass": [(24, 42, 52), (32, 60, 58), (42, 80, 62), (56, 100, 66), (80, 126, 70), (118, 158, 80)],
    "pine": [(14, 26, 42), (20, 42, 54), (28, 60, 62), (40, 82, 68), (60, 108, 76), (98, 140, 86)],
    "dirt": [(52, 34, 44), (76, 50, 52), (100, 68, 60), (128, 90, 70), (158, 116, 84), (192, 148, 104)],
    "stone": [(38, 36, 58), (58, 56, 82), (82, 80, 106), (110, 106, 130), (142, 136, 156), (182, 174, 188)],
    "wood": [(40, 22, 34), (66, 36, 40), (96, 56, 44), (132, 80, 52), (170, 110, 66), (206, 146, 88)],
    "violet": [(32, 22, 50), (50, 34, 72), (70, 48, 94), (94, 66, 116), (122, 90, 138), (158, 122, 164)],
    "slate": [(22, 28, 52), (32, 44, 74), (46, 62, 96), (64, 84, 118), (88, 110, 140), (122, 144, 168)],
    "plaster": [(94, 68, 66), (128, 98, 82), (164, 132, 102), (196, 166, 128), (222, 198, 156), (238, 220, 180)],
    "water": [(14, 30, 62), (20, 48, 88), (30, 72, 116), (50, 104, 142), (92, 152, 176), (160, 212, 220)],
    "fire": [(112, 26, 34), (172, 48, 32), (226, 96, 32), (250, 156, 42), (255, 214, 90), (255, 244, 192)],
    "spirit": [(18, 30, 82), (28, 58, 136), (40, 106, 194), (62, 168, 232), (126, 226, 248), (222, 252, 255)],
    "cloak": [(18, 20, 48), (28, 36, 76), (42, 56, 108), (62, 82, 140), (94, 120, 174), (134, 162, 204)],
    "red": [(78, 16, 36), (126, 24, 44), (182, 40, 54), (226, 72, 68), (244, 118, 92), (252, 168, 128)],
    "skin": [(110, 62, 62), (164, 102, 84), (206, 142, 106), (238, 180, 136), (252, 208, 166), (255, 228, 196)],
    "fur": [(12, 14, 34), (20, 24, 54), (30, 38, 78), (46, 60, 108), (70, 92, 142), (104, 132, 178)],
}
INK = (14, 10, 26)
WHITE = (240, 236, 228)
GOLD = (255, 206, 78)
CLEAR = (0, 0, 0, 0)


def c(name: str, a: int = 255):
    """"wood3" is the fourth step of the wood ramp; "ink", "white" and "gold" stand alone."""
    if name == "ink":
        return (*INK, a)
    if name == "white":
        return (*WHITE, a)
    if name == "gold":
        return (*GOLD, a)
    return (*RAMPS[name[:-1]][int(name[-1])], a)


def step(ramp: str, i: float, a: int = 255):
    values = RAMPS[ramp]
    return (*values[max(0, min(len(values) - 1, int(i)))], a)


def new(w: int, h: int) -> Image.Image:
    return Image.new("RGBA", (w, h), CLEAR)


def canvas(w: int, h: int):
    img = new(w, h)
    return img, ImageDraw.Draw(img)


def put(img: Image.Image, x: int, y: int, color) -> None:
    if 0 <= x < img.width and 0 <= y < img.height:
        img.putpixel((x, y), c(color) if isinstance(color, str) else color)


def opaque(img: Image.Image, x: int, y: int) -> bool:
    return 0 <= x < img.width and 0 <= y < img.height and img.getpixel((x, y))[3] == 255


def outline(img: Image.Image, darkness: float = 0.34) -> Image.Image:
    """A 1 px outline tinted by what it surrounds: a dark version of the neighbor's color, not flat black."""
    src = img.load()
    out = img.copy()
    dst = out.load()
    w, h = img.size
    for y in range(h):
        for x in range(w):
            if src[x, y][3] != 0:
                continue
            for dx, dy in ((0, 1), (1, 0), (-1, 0), (0, -1)):
                nx, ny = x + dx, y + dy
                if 0 <= nx < w and 0 <= ny < h and src[nx, ny][3] == 255:
                    r, g, b, _ = src[nx, ny]
                    dst[x, y] = (int(r * darkness * 0.8 + INK[0] * 0.5), int(g * darkness * 0.8 + INK[1] * 0.5),
                                 int(b * darkness * 0.8 + INK[2] * 0.5), 255)
                    break
    return out


def rim(img: Image.Image, light=(40, 44, 70), dark: float = 0.72) -> Image.Image:
    """Lights every shape from above: pixels open to the sky catch a little cool light, undersides darken."""
    out = img.copy()
    for y in range(img.height):
        for x in range(img.width):
            if not opaque(img, x, y):
                continue
            r, g, b, a = img.getpixel((x, y))
            if not opaque(img, x, y - 1) or not opaque(img, x - 1, y - 1):
                out.putpixel((x, y), (min(255, r + light[0]), min(255, g + light[1]), min(255, b + light[2]), a))
            elif not opaque(img, x, y + 1):
                out.putpixel((x, y), (int(r * dark), int(g * dark), int(b * dark), a))
    return out


def sheet(frames: list, columns: int) -> Image.Image:
    fw, fh = frames[0].size
    rows = (len(frames) + columns - 1) // columns
    out = new(fw * columns, fh * rows)
    for i, f in enumerate(frames):
        out.paste(f, ((i % columns) * fw, (i // columns) * fh))
    return out


def stamp(img: Image.Image, rows: list, x: int, y: int, legend: dict) -> None:
    """Hand-placed pixels: each string is a row; '.' is empty, other characters name colors in `legend`."""
    for dy, row in enumerate(rows):
        for dx, ch in enumerate(row):
            if ch != ".":
                put(img, x + dx, y + dy, legend[ch])


class Noise:
    """Smooth value noise from a seed: the same on every run and platform."""

    def __init__(self, seed: int, size: int = 256):
        rng = random.Random(seed)
        self.size = size
        self.values = [rng.random() for _ in range(size * size)]

    def at(self, x: float, y: float) -> float:
        xi, yi = int(x // 1), int(y // 1)
        fx, fy = x - xi, y - yi
        fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
        n, v = self.size, self.values
        x0, x1, y0, y1 = xi % n, (xi + 1) % n, (yi % n) * n, ((yi + 1) % n) * n
        top = v[y0 + x0] + (v[y0 + x1] - v[y0 + x0]) * fx
        bottom = v[y1 + x0] + (v[y1 + x1] - v[y1 + x0]) * fx
        return top + (bottom - top) * fy
