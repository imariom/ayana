#!/usr/bin/env python3
"""Writes the Glade sample (TODO 4.1, D-280): HD-2D, pixel-art sprites standing lit in a small 3D meadow.

    python tools/samples/gen_glade.py

Writes samples/Glade/: Meadow Dash's sprites (player, slime, coin) with normal maps made from them here, and a scene
where they face the camera, take the light of a low sun and two lanterns, cast shadows, and blur with depth of field
away from the player. Run it again after changing something here; the output is the same every time.

The normal maps: each opaque pixel's height is how far it is from the sprite's see-through edge (up to three pixels,
so the shapes are rounded like pillows), plus a little of its brightness, for the detail inside. Green is up.
"""

import hashlib
import math
import os
import shutil
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_GLADE_OUT") or os.path.join(ROOT, "samples", "Glade")  # elsewhere: tests compare
MEADOW = os.path.join(ROOT, "samples", "MeadowDash", "project", "Assets", "Textures")
SPRITES = {"player": 6, "slime": 2, "coin": 4}  # their frames, in a row


# --- PNG ------------------------------------------------------------------------------------------------------------

def read_png(path: str):
    """8-bit RGBA, not interlaced: (width, height, rows of bytes)."""
    with open(path, "rb") as fh:
        data = fh.read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", path
    at, idat, width, height = 8, b"", 0, 0
    while at < len(data):
        length, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + length]
        if kind == b"IHDR":
            width, height, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", body)
            assert depth == 8 and color == 6 and interlace == 0, f"{path}: 8-bit RGBA only"
        elif kind == b"IDAT":
            idat += body
        at += 12 + length
    raw, stride, rows, prev = zlib.decompress(idat), width * 4, [], bytearray(width * 4)
    for y in range(height):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - 4] if i >= 4 else 0
            b = prev[i]
            c = prev[i - 4] if i >= 4 else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line)
        prev = line
    return width, height, rows


def write_png(path: str, width: int, height: int, rows) -> None:
    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + bytes(r) for r in rows)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as fh:
        fh.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
                 chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def normal_map(width: int, height: int, rows, frames: int):
    """A normal map laid out as the sprite sheet, each frame on its own (a frame's edge is see-through to it)."""
    frame_w = width // frames
    alpha = [[rows[y][x * 4 + 3] for x in range(width)] for y in range(height)]
    luma = [[(rows[y][x * 4] * 0.3 + rows[y][x * 4 + 1] * 0.59 + rows[y][x * 4 + 2] * 0.11) / 255.0 for x in range(width)]
            for y in range(height)]

    def solid(x: int, y: int, frame: int) -> bool:
        return frame * frame_w <= x < (frame + 1) * frame_w and 0 <= y < height and alpha[y][x] >= 128

    height_at = [[0.0] * width for _ in range(height)]
    for y in range(height):
        for x in range(width):
            frame = x // frame_w
            if not solid(x, y, frame):
                continue
            edge = 3
            for r in (1, 2, 3):  # how far the nearest see-through pixel is, on a square
                if any(not solid(x + dx, y + dy, frame) for dx in range(-r, r + 1) for dy in (-r, r)) or \
                   any(not solid(x + dx, y + dy, frame) for dy in range(-r, r + 1) for dx in (-r, r)):
                    edge = r - 1
                    break
            height_at[y][x] = (edge + 1) / 4.0 + luma[y][x] * 0.25

    out = []
    for y in range(height):
        line = bytearray()
        for x in range(width):
            frame = x // frame_w
            if not solid(x, y, frame):
                line += bytes((128, 128, 255, 0))
                continue
            h = lambda xx, yy: height_at[yy][xx] if solid(xx, yy, frame) else 0.0  # noqa: E731
            dx = (h(min(x + 1, width - 1), y) - h(max(x - 1, 0), y)) * 0.5
            dy = (h(x, min(y + 1, height - 1)) - h(x, max(y - 1, 0))) * 0.5  # the picture's y goes down
            n = (-dx * 2.0, dy * 2.0, 1.0)
            length = math.sqrt(sum(c * c for c in n))
            line += bytes(int(round((c / length * 0.5 + 0.5) * 255)) for c in n) + b"\xff"
        out.append(line)
    return out


# --- Scene text -----------------------------------------------------------------------------------------------------

def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("glade",) + parts).encode()).hexdigest()


def num(v) -> str:
    if isinstance(v, bool):
        return "true" if v else "false"
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def ref(path: str) -> str:
    return f'@{guid("asset", path)} "{path}"'


def pitch(degrees: float):
    """A turn about x: negative looks down."""
    a = math.radians(degrees) / 2
    return (math.sin(a), 0.0, 0.0, math.cos(a))


def yaw_pitch(yaw: float, down: float):
    """A turn about y (yaw, degrees to the left), then about x (down, degrees)."""
    y, x = math.radians(yaw) / 2, math.radians(-down) / 2
    qy, qx = (0.0, math.sin(y), 0.0, math.cos(y)), (math.sin(x), 0.0, 0.0, math.cos(x))
    return (qy[3] * qx[0] + qy[0] * qx[3] + qy[1] * qx[2] - qy[2] * qx[1],
            qy[3] * qx[1] - qy[0] * qx[2] + qy[1] * qx[3] + qy[2] * qx[0],
            qy[3] * qx[2] + qy[0] * qx[1] - qy[1] * qx[0] + qy[2] * qx[3],
            qy[3] * qx[3] - qy[0] * qx[0] - qy[1] * qx[1] - qy[2] * qx[2])


class Scene:
    def __init__(self, name: str):
        self.name, self.entities = name, []

    def add(self, name: str, *components: str, pos=(0, 0, 0), rot=(0, 0, 0, 1), scale=(1, 1, 1), tag: str = "") -> None:
        info = f'  EntityInfo {{ name "{name}"' + (f' tag "{tag}"' if tag else "") + " }"
        transform = f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}"
        self.entities.append("\n".join([f"entity {guid(self.name, name)} {{", info, transform, *components, "}"]))

    def text(self) -> str:
        return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_glade.py: change it there.\n"
                f'ayana-scene 2\nname "{self.name}"\n\n' + "\n\n".join(self.entities) + "\n")


def sprite(name: str, frame: int = 0, count: int = 1, fps: float = 0.0, color=(1, 1, 1, 1)) -> str:
    return (f"  SpriteRenderer {{ texture {ref(f'Textures/{name}.png')} columns {SPRITES[name]} firstFrame {frame} "
            f"frameCount {count} fps {num(fps)} color {vec(*color)} pixelsPerUnit 16 "
            f"normalMap {ref(f'Textures/{name}_normal.png')} in3D FacingCamera }}")


def box(color, roughness: float = 1.0) -> str:
    return f"  MeshRenderer {{ mesh Cube material {{ baseColor {vec(*color)} roughness {num(roughness)} }} }}"


def glade() -> Scene:
    s = Scene("Glade")
    s.add("Sun", "  Light { color (1 0.62 0.36) intensity 2.4 shadowDistance 45 }", pos=(0, 10, 0), rot=yaw_pitch(-40, 18))
    s.add("Sky", "  Environment3D { skyTop (0.16 0.2 0.42) skyHorizon (0.9 0.56 0.36) skyGround (0.2 0.16 0.14) clouds 0.3 "
                 "ambientSky (0.3 0.34 0.52) ambientGround (0.26 0.2 0.16) ambientStrength 0.7 fogColor (0.62 0.42 0.34) "
                 "fogDensity 0.018 fogStart 16 sunGlow 0.6 }")
    # A narrow lens from above, as HD-2D games frame it, and the focus on the player.
    s.add("Camera", "  CameraComponent { mode Perspective fovYDegrees 24 farPlane 200 bloomStrength 0.5 bloomSpread 0.75 }",
          pos=(0, 8, 18), rot=pitch(-22))
    s.add("Post Processing", "  PostProcessing3D { contrast 1.1 saturation 1.15 temperature 0.08 ambientOcclusion 0.9 "
                             "depthOfField 1.2 focusDistance 18.4 focusRange 3 }")
    s.add("Ground", box((0.2, 0.34, 0.14)), pos=(0, -0.5, -6), scale=(60, 1, 60))
    s.add("Path", box((0.46, 0.36, 0.24)), pos=(0, -0.48, 0), scale=(3, 1, 30))
    for i, (x, z, h) in enumerate([(-3.2, -1.5, 1.2), (3.6, 1.2, 0.8), (-5.5, -6, 2.6), (6, -9, 3.4), (-1.5, -13, 1.6), (2.8, 4.5, 0.6)]):
        s.add(f"Rock {i + 1}", box((0.34, 0.33, 0.36), 0.9), pos=(x, h / 2, z), scale=(1.4, h, 1.2))
    s.add("Player", sprite("player", 0, 6, 8), pos=(0, 1, 1), scale=(2, 2, 2), tag="Player")
    for i, (x, z) in enumerate([(-2, -2.5), (2.4, -4), (-1, -9), (3.5, -14), (-4, -19)]):  # further back, more blurred
        s.add(f"Slime {i + 1}", sprite("slime", 0, 2, 3), pos=(x, 1, z), scale=(2, 2, 2))
    for i, (x, z) in enumerate([(1.4, 2.6), (-1.6, 0.6), (0.8, -2), (-0.6, -6), (1.2, -11)]):
        s.add(f"Coin {i + 1}", sprite("coin", 0, 4, 8), pos=(x, 1.4, z), scale=(1.2, 1.2, 1.2))
    # Two lanterns: a warm point of light on a post.
    for i, (x, z) in enumerate([(-2.2, 2.2), (2.6, -3)]):
        s.add(f"Lantern Post {i + 1}", box((0.3, 0.22, 0.16)), pos=(x, 0.9, z), scale=(0.18, 1.8, 0.18))
        s.add(f"Lantern {i + 1}", "  Light { kind Point color (1 0.6 0.26) intensity 9 range 7 shadows false }", pos=(x, 2.0, z + 0.3))
    return s


def write(path: str, text: str) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)


def main() -> None:
    if os.path.isdir(os.path.join(OUT, "Assets")):
        shutil.rmtree(os.path.join(OUT, "Assets"))
    for name, frames in SPRITES.items():
        src = os.path.join(MEADOW, name + ".png")
        width, height, rows = read_png(src)
        os.makedirs(os.path.join(OUT, "Assets", "Textures"), exist_ok=True)
        shutil.copyfile(src, os.path.join(OUT, "Assets", "Textures", name + ".png"))
        write(f"Assets/Textures/{name}.png.meta", f"ayana-meta 1\nguid {guid('asset', f'Textures/{name}.png')}\n")
        write_png(os.path.join(OUT, "Assets", "Textures", name + "_normal.png"), width, height, normal_map(width, height, rows, frames))
        write(f"Assets/Textures/{name}_normal.png.meta",
              f"ayana-meta 1\nguid {guid('asset', f'Textures/{name}_normal.png')}\ntexture.kind normal_map\n")
    write("Assets/Scenes/Glade.scene", glade().text())
    write("Assets/Scenes/Glade.scene.meta", f"ayana-meta 1\nguid {guid('asset', 'Scenes/Glade.scene')}\n")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Glade\nstart_scene = Scenes/Glade.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
