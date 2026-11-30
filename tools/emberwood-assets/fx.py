"""Fire, particle textures and the sword's arc. CC0."""

from __future__ import annotations

import math
from PIL import Image, ImageDraw

from palette import c, new, sheet


def flame_core(w: int, h: int, frames: int = 8) -> Image.Image:
    """The heart of a fire as an animated pixel flame: nested teardrops, dark red outside to pale yellow inside,
    leaning in a wave that climbs, with a tongue that breaks off the tip. The sheet loops."""
    out = []
    base = h - 1
    for i in range(frames):
        phase = 2 * math.pi * i / frames
        img = new(w, h)
        d = ImageDraw.Draw(img)
        for color, wide, tall in (("fire1", 1.0, 1.0), ("fire2", 0.80, 0.80), ("fire3", 0.58, 0.57),
                                  ("fire4", 0.36, 0.34), ("fire5", 0.17, 0.18)):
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
        d.rectangle([tx, ty, tx + size, ty + size], fill=c("fire2" if rise < 0.5 else "fire1"))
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


SLASH = 44


def slash_sheet() -> Image.Image:
    """The sword's crescent in three frames, swinging clockwise toward +x: white-hot at the leading edge, cooling
    to orange behind it. The sprite is additive, so it blooms."""
    frames = []
    middle = SLASH / 2
    for index, (start, end, width) in enumerate(((-95, -5, 7.0), (-70, 62, 10.0), (-5, 92, 5.5))):
        img = new(SLASH, SLASH)
        for y in range(SLASH):
            for x in range(SLASH):
                dx, dy = x + 0.5 - middle, y + 0.5 - middle
                angle = math.degrees(math.atan2(dy, dx))
                if not start <= angle <= end:
                    continue
                along = (angle - start) / (end - start)  # 0 at the tail, 1 at the leading edge
                thick = width * math.sin(math.pi * min(1.0, along * 0.86 + 0.06)) ** 0.8
                outer = middle - 1.5
                inward = outer - math.hypot(dx, dy)
                if not 0 <= inward <= thick:
                    continue
                heat = along * 0.75 + (1.0 - inward / max(1.0, thick)) * 0.45
                name, alpha = (("fire5", 255) if heat > 0.92 else ("fire4", 245) if heat > 0.7 else
                               ("fire3", 210) if heat > 0.46 else ("fire2", 150) if heat > 0.24 else ("fire1", 90))
                img.putpixel((x, y), c(name, alpha))
        frames.append(img)
    return sheet(frames, 3)
