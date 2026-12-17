"""The sample's interface: drawn large and made smaller, so edges are smooth."""

from __future__ import annotations

import io
import math

from PIL import Image, ImageDraw

SMOOTH = 4
INK, GOLD, PALE = (30, 24, 30), (255, 196, 92), (255, 240, 214)


def canvas(w: int, h: int):
    img = Image.new("RGBA", (w * SMOOTH, h * SMOOTH), (0, 0, 0, 0))
    return img, ImageDraw.Draw(img)


def done(img) -> bytes:
    small = img.resize((img.width // SMOOTH, img.height // SMOOTH), Image.LANCZOS)
    buf = io.BytesIO()
    small.save(buf, "PNG", compress_level=9)
    return buf.getvalue()


def s(*v):
    return [x * SMOOTH for x in v]


def star_points(cx, cy, r):
    out = []
    for i in range(16):
        a = i / 16 * 2 * math.pi
        k = 1.0 if i % 4 == 0 else 0.62 if i % 2 == 0 else 0.26
        out.append(((cx + math.sin(a) * r * k) * SMOOTH, (cy - math.cos(a) * r * k) * SMOOTH))
    return out


def panel() -> bytes:
    """A dark card with a thin gold line inside, drawn sliced: 24 pixels of each side keep their size."""
    img, d = canvas(96, 96)
    d.rounded_rectangle(s(1, 1, 95, 95), 18 * SMOOTH, fill=INK + (205,))
    d.rounded_rectangle(s(5, 5, 91, 91), 14 * SMOOTH, outline=GOLD + (150,), width=int(1.5 * SMOOTH))
    return done(img)


def button() -> bytes:
    img, d = canvas(96, 96)
    d.rounded_rectangle(s(2, 2, 94, 94), 22 * SMOOTH, fill=(255, 255, 255, 235))
    return done(img)


def bar() -> bytes:
    img, d = canvas(64, 24)
    d.rounded_rectangle(s(0, 0, 64, 24), 12 * SMOOTH, fill=(255, 255, 255, 255))
    return done(img)


def lantern() -> bytes:
    img, d = canvas(128, 128)
    d.ellipse(s(2, 2, 126, 126), fill=INK + (215,), outline=GOLD + (200,), width=3 * SMOOTH)
    for r, a in ((36, 40), (28, 60), (21, 90)):
        glow = Image.new("RGBA", img.size, (0, 0, 0, 0))
        ImageDraw.Draw(glow).ellipse(s(64 - r, 72 - r, 64 + r, 72 + r), fill=(255, 170, 60, a))
        img.alpha_composite(glow)
    d = ImageDraw.Draw(img)
    metal = (74, 60, 58, 255)
    d.arc(s(50, 20, 78, 50), 180, 360, fill=metal, width=4 * SMOOTH)
    d.polygon(s(44, 46, 64, 32, 84, 46), fill=metal)
    d.rounded_rectangle(s(47, 48, 81, 92), 3 * SMOOTH, fill=(255, 206, 104, 255))
    d.ellipse(s(56, 56, 72, 86), fill=(255, 246, 206, 255))
    for x in (47, 63, 79):
        d.rectangle(s(x - 1.5, 47, x + 1.5, 93), fill=metal)
    d.rounded_rectangle(s(42, 91, 86, 99), 3 * SMOOTH, fill=metal)
    return done(img)


def star() -> bytes:
    img, d = canvas(128, 128)
    d.ellipse(s(2, 2, 126, 126), fill=INK + (215,), outline=GOLD + (200,), width=3 * SMOOTH)
    d.ellipse(s(24, 24, 104, 104), outline=GOLD + (110,), width=2 * SMOOTH)
    d.polygon(star_points(64, 64, 50), fill=GOLD + (255,))
    d.polygon(star_points(64, 64, 24), fill=PALE + (255,))
    return done(img)


def pip() -> bytes:
    """One star of the count: white, so the game can color it."""
    img, d = canvas(48, 48)
    d.polygon(star_points(24, 24, 22), fill=(255, 255, 255, 255))
    return done(img)


def compass() -> bytes:
    """The ring with its marks, and the explorer's arrow in the middle. The letters turn around it, so they're text."""
    img, d = canvas(256, 256)
    d.ellipse(s(3, 3, 253, 253), fill=INK + (200,), outline=GOLD + (230,), width=4 * SMOOTH)
    d.ellipse(s(44, 44, 212, 212), outline=GOLD + (120,), width=2 * SMOOTH)
    d.polygon(s(128, 92, 144, 152, 128, 140, 112, 152), fill=PALE + (255,))
    return done(img)


def mark() -> bytes:
    """Where the gate is, on the compass's ring."""
    img, d = canvas(48, 48)
    d.polygon(s(24, 3, 43, 24, 24, 45, 5, 24), fill=(120, 214, 255, 255), outline=(255, 255, 255, 255), width=2 * SMOOTH)
    return done(img)


def vignette() -> bytes:
    """Darker towards the bottom and the top, behind the title."""
    img = Image.new("RGBA", (4, 256))
    for y in range(256):
        k = abs(y / 255 * 2 - 1) ** 2
        for x in range(4):
            img.putpixel((x, y), (18, 12, 22, int(70 + 130 * k)))
    buf = io.BytesIO()
    img.save(buf, "PNG", compress_level=9)
    return buf.getvalue()


PICTURES = {"panel": panel, "button": button, "bar": bar, "lantern": lantern, "star": star, "pip": pip, "compass": compass, "mark": mark, "vignette": vignette}
