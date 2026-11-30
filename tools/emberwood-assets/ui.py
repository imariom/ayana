"""The HUD: hearts, ember slots, their frame, the wolves' health bars and the banners (with a 5x7 pixel font
drawn here: the engine has no text yet). CC0."""

from __future__ import annotations

from PIL import Image, ImageDraw

from palette import c, canvas, new, outline, put, sheet


HEART = [
    ".XXX...XXX.",
    "XXXXX.XXXXX",
    "XXXXXXXXXXX",
    "XXXXXXXXXXX",
    ".XXXXXXXXX.",
    "..XXXXXXX..",
    "...XXXXX...",
    "....XXX....",
    ".....X.....",
]


def hearts_sheet() -> Image.Image:
    frames = []
    for full in (True, False):
        img = new(13, 11)
        for y, row in enumerate(HEART):
            for x, ch in enumerate(row):
                if ch == "X":
                    name = ("red3" if x < 7 and y < 5 else "red2" if y < 6 else "red1") if full else "cloak1"
                    put(img, x + 1, y + 1, name)
        if full:
            for x, y in ((3, 3), (4, 2), (3, 2)):
                put(img, x, y, "red5")
        else:
            for x, y in ((3, 3), (4, 2)):
                put(img, x, y, "cloak3")
        frames.append(outline(img, 0.2))
    return sheet(frames, 2)


def slot_sheet() -> Image.Image:
    """HUD ember slots: empty, filled."""
    frames = []
    for full in (False, True):
        img, d = canvas(13, 16)
        d.polygon([(6, 1), (11, 7), (6, 14), (1, 7)], fill=c("fire3") if full else (30, 26, 52, 255))
        if full:
            d.polygon([(6, 1), (6, 14), (1, 7)], fill=c("fire2"))
            d.polygon([(6, 3), (8, 7), (6, 12), (4, 7)], fill=c("fire4"))
            d.line([(6, 4), (6, 9)], fill=c("fire5"))
        else:
            d.line([(6, 1), (1, 7)], fill=c("stone2"))
        frames.append(outline(img, 0.25) if full else outline(img, 1.0))
    return sheet(frames, 2)


def panel(w: int, h: int, fill_alpha: int = 205) -> Image.Image:
    """A dark framed panel with a warm inner line and studs in the corners."""
    img, d = canvas(w, h)
    d.rounded_rectangle([0, 0, w - 1, h - 1], radius=4, fill=(16, 12, 30, fill_alpha), outline=c("wood1"))
    d.rounded_rectangle([1, 1, w - 2, h - 2], radius=3, outline=c("wood4"))
    d.rounded_rectangle([3, 3, w - 4, h - 4], radius=2, outline=(94, 66, 116, 160))
    for x, y in ((2, 2), (w - 5, 2), (2, h - 5), (w - 5, h - 5)):
        d.rectangle([x, y, x + 2, y + 2], fill=c("gold"))
        d.point((x, y), fill=c("fire5"))
    return img


def health_bar_sheet() -> Image.Image:
    """A wolf's health: full, one hit left, none."""
    frames = []
    for filled in (16, 8, 0):
        img, d = canvas(20, 5)
        d.rectangle([0, 0, 19, 4], fill=c("ink"))
        d.rectangle([2, 2, 17, 2], fill=c("cloak0"))
        if filled:
            d.rectangle([2, 1, 1 + filled, 3], fill=c("red2"))
            d.line([(2, 1), (1 + filled, 1)], fill=c("red4"))
        frames.append(img)
    return sheet(frames, 3)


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
    height = 11 * len(lines) + 12
    img = panel(width, height, 225)
    for i, (text, color) in enumerate(lines):
        total = len(text) * 6 - 1
        x = (width - total) // 2
        for ch in text:
            if ch != " ":
                for ry, row in enumerate(FONT[ch].split()):
                    for rx, bit in enumerate(row):
                        if bit == "1":
                            put(img, x + rx + 1, 8 + i * 11 + ry, "ink")
                            put(img, x + rx, 7 + i * 11 + ry, color)
            x += 6
    return img
