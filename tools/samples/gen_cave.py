#!/usr/bin/env python3
"""Writes the Cave sample (TODO 4.22, D-297): a dark cave lit by its crystals. Glowing crystals light the rock around
them, the light doesn't pass through the walls, and a torch's light bounces off the walls it falls on, in their color.
All of it is Global Illumination 2D on top of the 2D lights; without it, only the torch would light anything.

    python tools/samples/gen_cave.py

Writes samples/Cave/: Scenes/Main.scene and its pictures (Sprites/*.png, drawn here, pixel by pixel). Run it again after
changing something here; the output is the same every time.
"""

import hashlib
import os
import random
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_CAVE_OUT") or os.path.join(ROOT, "samples", "Cave")


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("cave",) + parts).encode()).hexdigest()


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def png(width: int, height: int, pixel) -> bytes:
    """A picture, pixel(x, y) -> (r, g, b, a), top row first."""
    rows = b"".join(b"\x00" + bytes(c for x in range(width) for c in pixel(x, y)) for y in range(height))
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def rock(x, y, rng=random.Random(5)):
    v = rng.randint(-14, 14)
    edge = x in (0, 15) or y in (0, 15)
    base = (118, 96, 84) if not edge else (84, 68, 60)
    return (max(0, base[0] + v), max(0, base[1] + v), max(0, base[2] + v), 255)


def back(x, y, rng=random.Random(9)):
    v = rng.randint(-3, 3)
    return (72 + v, 64 + v, 68 + v, 255)


def crystal(color):
    def pixel(x, y):
        # A diamond, pointed up, with a lighter face.
        cx, w = 7.5, max(0.0, 7.5 - abs(y - 8.5) * (0.9 if y < 9 else 1.6))
        if abs(x - cx) > w:
            return (0, 0, 0, 0)
        light = 1.25 if x < cx else 0.85
        return tuple(min(255, int(c * light)) for c in color) + (255,)
    return pixel


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1)) -> str:
    return "\n".join([f"entity {guid(name)} {{", f'  EntityInfo {{ name "{name}" }}',
                      f"  Transform {{ position {vec(*pos)} rotation (0 0 0 1) scale {vec(*scale)} }}", *components, "}"])


def sprite(path: str, order: int, color=(1, 1, 1, 1), emissive=0.0, brightness=1.0) -> str:
    return (f'  SpriteRenderer {{ texture @{guid("asset", path)} "{path}" color {vec(*color)} order {order} '
            f"emissive {num(emissive)} brightness {num(brightness)} pixelsPerUnit 16 }}")


def scene() -> str:
    things = [
        entity("Camera", "  CameraComponent { mode Orthographic2D viewHeight 18 pixelsPerUnit 16 pixelPerfect false ambientColor (0.04 0.04 0.05) }",
               pos=(0, 0, 10)),
        entity("Cave Light", "  GlobalIllumination2D { intensity 2.5 bounce 0.7 }"),
        entity("Back", sprite("Sprites/back.png", 0), pos=(0, 0, 0), scale=(34, 20, 1)),
    ]
    # The walls: blocks of rock all around, and pillars between the chambers, each casting shadows.
    blocks = []
    for x in range(-16, 17):
        blocks += [(x, 8.5), (x, -8.5)]
    for y in range(-8, 9):
        blocks += [(-16.5, y), (16.5, y)]
    blocks += [(-5, y) for y in range(-8, 2)] + [(6, y) for y in range(-2, 9)] + [(x, -3) for x in range(9, 13)]
    blocks += [(-11, 3), (-10, 3), (-11, 4), (1, -6), (2, -6), (1, -5)]
    for i, (x, y) in enumerate(blocks):
        things.append(entity(f"Rock {i}", sprite("Sprites/rock.png", 2), "  ShadowCaster2D { useCollider false shape Box size (1 1) }", pos=(x, y, 0)))
    # Crystals, glowing, in each chamber.
    crystals = [(-12, -6.5, "cyan"), (-8, 2, "cyan"), (1, 3, "pink"), (11, -6.5, "cyan"), (12, 5, "pink"), (-2, -7, "pink")]
    for i, (x, y, kind) in enumerate(crystals):
        things.append(entity(f"Crystal {i}", sprite(f"Sprites/crystal_{kind}.png", 3, emissive=1.0, brightness=2.0), pos=(x, y, 0)))
    # And a torch on the left, whose light bounces off the rock it falls on.
    things.append(entity("Torch", "  Light2D { color (1 0.62 0.3) intensity 2.2 radius 5 falloff 1.5 shadows true softness 0.4 shadowStrength 1 }",
                         pos=(-14, 4, 0)))
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_cave.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


def write(path: str, data) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "wb") as fh:
        fh.write(data if isinstance(data, bytes) else data.encode("utf-8"))


def meta(path: str, extra: str = "") -> None:
    write("Assets/" + path + ".meta", f"ayana-meta 1\nguid {guid('asset', path)}\n{extra}")


def main() -> None:
    write("Assets/Scenes/Main.scene", scene())
    meta("Scenes/Main.scene")
    pictures = {"Sprites/rock.png": png(16, 16, rock), "Sprites/back.png": png(16, 16, back),
                "Sprites/crystal_cyan.png": png(16, 16, crystal((70, 240, 230))), "Sprites/crystal_pink.png": png(16, 16, crystal((240, 90, 220)))}
    for path, data in pictures.items():
        write("Assets/" + path, data)
        meta(path)
    write("project.ayana", "# Ayana project settings (key = value)\nname = Cave\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
