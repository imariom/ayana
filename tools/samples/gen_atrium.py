#!/usr/bin/env python3
"""Writes the Atrium sample (TODO 4.15, D-290): a gallery lit by light that bounces. The sun turns slowly, so its patches
of light sweep through the windows and over the floor, and the red and green walls tint what's beside them; a warm lamp
lights the far corner. Everything in it is lit by Global Illumination's probes rather than a flat ambient light. The
polished floor and the metal ball mirror the room (TODO 5.7, D-358): what's in the picture from it, the rest from a reflection probe. Dust in
the air (fog with light in it, TODO 5.8, D-359) shows the sun's beams. A worn mosaic lies on the floor and the wall between the windows has a
crack: decals (TODO 5.9, D-360).

    python tools/samples/gen_atrium.py

Writes samples/Atrium/: Scenes/Main.scene, Decals/. Run it again after changing something here; the output is the same every time.
"""

import hashlib
import math
import os
import random
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_ATRIUM_OUT") or os.path.join(ROOT, "samples", "Atrium")

W, H, D, T = 12.0, 4.5, 9.0, 0.2  # inside: width (x), height, depth (z); the walls' thickness


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("atrium",) + parts).encode()).hexdigest()


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1)) -> str:
    return "\n".join([f"entity {guid(name)} {{", f'  EntityInfo {{ name "{name}" }}',
                      f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"])


def block(name, pos, size, color, roughness=0.9):
    material = f"baseColor {vec(*color)} roughness {num(roughness)}"
    return entity(name, f"  MeshRenderer {{ mesh Cube material {{ {material} }} }}", pos=pos, scale=size)


def aim(d):
    """The rotation that turns -Z (where a light shines) to `d`."""
    n = math.sqrt(sum(c * c for c in d))
    d = tuple(c / n for c in d)
    axis = (d[1], -d[0], 0.0)  # cross((0, 0, -1), d)
    cos = -d[2]
    return turn(axis, math.degrees(math.acos(max(-1.0, min(1.0, cos)))))


def turn(axis, degrees):
    a = math.radians(degrees) / 2
    n = math.sqrt(sum(c * c for c in axis))
    return tuple(c / n * math.sin(a) for c in axis) + (math.cos(a),)


def look(yaw, pitch):
    """A level view: turned `yaw` degrees to the left, then up by `pitch`."""
    y, p = math.radians(yaw) / 2, math.radians(pitch) / 2
    return (math.cos(y) * math.sin(p), math.sin(y) * math.cos(p), -math.sin(y) * math.sin(p), math.cos(y) * math.cos(p))


def png(width: int, height: int, rows: bytes) -> bytes:
    """RGBA, top row first."""
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    lines = b"".join(b"\x00" + rows[y * width * 4:(y + 1) * width * 4] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(lines, 9)) + chunk(b"IEND", b""))


def noise(seed: int, cells: int):
    """Smooth noise over 0 to 1, from 0 to 1."""
    rng = random.Random(seed)
    grid = [[rng.random() for _ in range(cells + 2)] for _ in range(cells + 2)]

    def at(u, v):
        x, y = u * cells, v * cells
        i, j = int(x), int(y)
        a, b = x - i, y - j
        a, b = a * a * (3 - 2 * a), b * b * (3 - 2 * b)
        return (grid[j][i] * (1 - a) + grid[j][i + 1] * a) * (1 - b) + (grid[j + 1][i] * (1 - a) + grid[j + 1][i + 1] * a) * b
    return at


SIZE = 256


def heights_to_normals(h) -> bytes:
    """A normal map with green up, of how high each pixel is."""
    out = bytearray()
    for y in range(SIZE):
        for x in range(SIZE):
            dx = (h[y][min(x + 1, SIZE - 1)] - h[y][max(x - 1, 0)]) * 4
            dy = (h[max(y - 1, 0)][x] - h[min(y + 1, SIZE - 1)][x]) * 4
            n = math.sqrt(dx * dx + dy * dy + 1)
            out += bytes((round((-dx / n * 0.5 + 0.5) * 255), round((-dy / n * 0.5 + 0.5) * 255), round((1 / n * 0.5 + 0.5) * 255), 255))
    return bytes(out)


def mosaic():
    """A round floor of small stones: an eight-pointed star within rings, worn away in places."""
    rng, wear, fine = random.Random(8), noise(1, 6), noise(2, 24)
    sand, night, brick, gold = (214, 196, 160), (38, 62, 92), (150, 62, 44), (205, 150, 60)
    shade = {}
    color, high = bytearray(), [[0.0] * SIZE for _ in range(SIZE)]
    for y in range(SIZE):
        for x in range(SIZE):
            u, v = (x + 0.5) / SIZE * 2 - 1, (y + 0.5) / SIZE * 2 - 1
            r, a = math.hypot(u, v), math.atan2(v, u)
            ring = int(r * 16)
            count = max(6, ring * 6)
            turn_ = (a / (2 * math.pi) + 0.5) * count + (ring % 2) * 0.5
            stone = (ring, int(turn_) % count)
            across = min(r * 16 - ring, ring + 1 - r * 16) / 16
            along = min(turn_ % 1, 1 - turn_ % 1) * 2 * math.pi * r / count
            gap = min(across, along)
            middle, ca = (ring + 0.5) / 16, ((stone[1] + 0.5 - (ring % 2) * 0.5) / count - 0.5) * 2 * math.pi
            point = abs(((ca / (math.pi / 4)) + 0.5) % 1 - 0.5) * 2  # 0 along a point of the star, 1 between two
            c = (night if ring in (14, 11) else gold if ring in (12, 13) and stone[1] % 6 < 3 else brick if ring in (12, 13)
                 else (brick if int((ca + math.pi) / (math.pi / 4) + 0.5) % 2 else night) if middle < 0.68 - 0.42 * point else sand)
            s = shade.setdefault(stone, rng.uniform(0.82, 1.08))
            grout = min(gap / 0.008, 1.0)
            left = 1.0 if r < 15 / 16 else 0.0
            worn = wear(u * 0.5 + 0.5, v * 0.5 + 0.5) * 0.75 + fine(u * 0.5 + 0.5, v * 0.5 + 0.5) * 0.25
            left *= max(0.0, min(1.0, (0.72 - worn) * 9))
            color += bytes(min(255, round(k * s * (0.45 + 0.55 * grout))) for k in c) + bytes((round(255 * left),))
            high[y][x] = grout * 0.25
    return bytes(color), heights_to_normals(high)


def crack():
    """A crack that branches out over plaster, with a little dirt around it."""
    rng = random.Random(21)
    dark, high = [[0.0] * SIZE for _ in range(SIZE)], [[0.0] * SIZE for _ in range(SIZE)]

    def walk(x, y, onward, length, width):
        way, left = onward, 0
        for step in range(int(length)):
            if left <= 0:  # straight for a bit, then a sharp turn
                way, left = onward + rng.uniform(-0.8, 0.8), rng.randint(4, 14)
            left -= 1
            x, y = x + math.cos(way), y + math.sin(way)
            w = width * (1 - step / length) + 0.3
            reach = int(w * 5) + 2
            for j in range(max(0, int(y) - reach), min(SIZE, int(y) + reach + 1)):
                for i in range(max(0, int(x) - reach), min(SIZE, int(x) + reach + 1)):
                    d = math.hypot(i - x, j - y)
                    dark[j][i] = max(dark[j][i], min(1.0, max(0.0, w + 0.5 - d)), 0.16 * max(0.0, 1 - d / (w * 5)))
                    high[j][i] = min(high[j][i], -max(0.0, 1 - d / (w + 1.5)) * 0.6)
            if width > 0.8 and rng.random() < 0.022:
                walk(x, y, onward + rng.choice((-1, 1)) * rng.uniform(0.5, 1.1), length * 0.45, width * 0.55)

    walk(30, 10, 0.95, 270, 1.5)
    color = b"".join(bytes((46, 40, 34, round(255 * d))) for row in dark for d in row)
    return color, heights_to_normals(high)


def scene() -> str:
    white, red, green = (0.82, 0.8, 0.76), (0.75, 0.08, 0.06), (0.1, 0.55, 0.15)
    things = [
        block("Ground", (0, -0.3, 0), (60, 0.2, 60), (0.55, 0.5, 0.42), 1.0),
        block("Floor", (0, -T / 2, 0), (W + 2 * T, T, D + 2 * T), (0.5, 0.47, 0.43), 0.12),  # polished
        block("Ceiling", (0, H + T / 2, 0), (W + 2 * T, T, D + 2 * T), white),
        block("Red Wall", (-W / 2 - T / 2, H / 2, 0), (T, H, D), red),
        block("Green Wall", (W / 2 + T / 2, H / 2, 0), (T, H, D), green),
        block("Back Wall", (0, H / 2, D / 2 + T / 2), (W, H, T), white),
    ]
    # The front wall, with three tall windows facing the sun.
    sill, top = 0.8, 3.6
    things.append(block("Front Wall Low", (0, sill / 2, -D / 2 - T / 2), (W, sill, T), white))
    things.append(block("Front Wall High", (0, (top + H) / 2, -D / 2 - T / 2), (W, H - top, T), white))
    for i, (left, right) in enumerate(((-W / 2, -4.5), (-2.5, -1.0), (1.0, 2.5), (4.5, W / 2))):  # windows between, 2 wide
        things.append(block(f"Pier {i}", ((left + right) / 2, (sill + top) / 2, -D / 2 - T / 2), (right - left, top - sill, T), white))
    # A plinth and two pillars to catch the light.
    things.append(block("Plinth", (0, 0.4, 1.5), (1.6, 0.8, 1.6), white))
    things.append(entity("Sculpture", "  MeshRenderer { mesh Sphere material { baseColor (0.95 0.8 0.55) metallic 1 roughness 0.08 } }", pos=(0, 1.35, 1.5), scale=(1.1, 1.1, 1.1)))
    for i, x in enumerate((-3.0, 3.0)):
        things.append(block(f"Pillar {i}", (x, H / 2, 2.5), (0.5, H, 0.5), white))
    things += [
        entity("Sun Light", "  Light { color (1 0.93 0.8) intensity 4 shadowDistance 40 }", "  Rotator { axis (0 1 0) degreesPerSecond 4 }",
               rot=aim((0.35, -0.55, 1.0))),  # in through the windows, onto the floor
        entity("Lamp", "  Light { kind Point color (1 0.7 0.4) intensity 6 range 7 }", pos=(4.5, 3.2, 3.5)),
        entity("Sky", "  Environment3D { skyTop (0.3 0.5 0.85) skyHorizon (0.75 0.82 0.9) ambientSky (0.55 0.65 0.8) ambientGround (0.3 0.28 0.25) "
               "fogColor (0.3 0.31 0.33) fogDensity 0.02 fogLight 8 fogLightRange 30 fogPatches 0.6 fogPatchSize 2 }"),
        entity("Bounced Light", "  GlobalIllumination { size (16 6 14) spacing 0.6 intensity 1 }", pos=(0, H / 2, 0)),
        entity("Reflections", f"  ReflectionProbe {{ size {vec(W, H, D)} always true }}",  # kept up to date, as the sun turns
               "  PostProcessing3D { screenReflections 1 }",
               '  Scripts { entries [ { id 61747269756d00000000000000000001 language Lua path @' + guid("asset", "Scripts/size.lua") +
               ' "Scripts/size.lua" className "" enabled true properties [ ] } ] }', pos=(0, H / 2, 0)),
        entity("Mosaic", "  Decal { material \"Decals/Mosaic.material\" size (3.4 3.4 0.3) }", pos=(-1.6, 0, -1.2), rot=turn((1, 0, 0), -90)),
        entity("Crack", "  Decal { material \"Decals/Crack.material\" size (2.4 2.4 0.3) }", pos=(-1.75, 3.1, -D / 2)),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 62 farPlane 200 }",
               pos=(-1.9, 1.75, 4.2), rot=look(-22, -12)),  # from the back, over the floor toward the windows
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_atrium.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


SIZE_SCRIPT = """-- How large the 3D picture is drawn before it's brought to full size (D-363): 1 full, 2 three quarters, 3 two thirds, 4 half.
-- 5: as small as it takes for 120 frames a second (D-459), and 1 to 4 end that.
local sizes = { 1, 0.75, 0.67, 0.5 }

function on_update(self, dt)
    for key, size in sizes do
        if input.pressed(tostring(key)) then
            self.PostProcessing3D.renderScale = size
            self.PostProcessing3D.targetFps = 0
        end
    end
    if input.pressed("5") then
        self.PostProcessing3D.renderScale = 1
        self.PostProcessing3D.targetFps = 120
    end
end
"""


def write(path: str, text: str) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)


def decal(name: str, picture: bytes, normals: bytes, settings: str) -> None:
    """A material and its two pictures."""
    for file, rows, kind in ((name, picture, ""), (name + "_normal", normals, "texture.kind normal_map\n")):
        path = f"Decals/{file}.png"
        os.makedirs(os.path.join(OUT, "Assets", "Decals"), exist_ok=True)
        with open(os.path.join(OUT, "Assets", path), "wb") as fh:
            fh.write(png(SIZE, SIZE, rows))
        write(f"Assets/{path}.meta", f"ayana-meta 1\nguid {guid('asset', path)}\n{kind}")
    path = f"Decals/{name}.material"
    write(f"Assets/{path}", f"# Ayana material\nbase_color_texture = Decals/{name}.png\nnormal_texture = Decals/{name}_normal.png\n{settings}blend = transparent\n")
    write(f"Assets/{path}.meta", f"ayana-meta 1\nguid {guid('asset', path)}\n")


def main() -> None:
    write("Assets/Scenes/Main.scene", scene())
    write("Assets/Scenes/Main.scene.meta", f"ayana-meta 1\nguid {guid('asset', 'Scenes/Main.scene')}\n")
    write("Assets/Scripts/size.lua", SIZE_SCRIPT)
    write("Assets/Scripts/size.lua.meta", f"ayana-meta 1\nguid {guid('asset', 'Scripts/size.lua')}\n")
    decal("Mosaic", *mosaic(), "roughness = 0.55\n")
    decal("Crack", *crack(), "roughness = 1\n")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Atrium\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
