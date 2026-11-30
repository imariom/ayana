"""The HUD's pictures: hearts, ember slots, the panel and button plates the game UI slices, and the wolves'
health bars. The words are the engine's own text (Inter). CC0."""

from __future__ import annotations

from PIL import Image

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


def button() -> Image.Image:
    """A button plate for 9-slicing (border 5): warm wood with a lighter top edge. The engine tints it per state."""
    w, h = 24, 16
    img, d = canvas(w, h)
    d.rounded_rectangle([0, 0, w - 1, h - 1], radius=3, fill=c("wood2"), outline=c("ink"))
    d.rounded_rectangle([1, 1, w - 2, h - 3], radius=2, fill=c("wood3"))
    d.line([(3, 2), (w - 4, 2)], fill=c("wood4"))
    d.line([(2, h - 2), (w - 3, h - 2)], fill=c("wood1"))
    return img
