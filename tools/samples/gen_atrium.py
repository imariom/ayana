#!/usr/bin/env python3
"""Writes the Atrium sample (TODO 4.15, D-290): a gallery lit by light that bounces. The sun turns slowly, so its patches
of light sweep through the windows and over the floor, and the red and green walls tint what's beside them; a warm lamp
lights the far corner. Everything in it is lit by Global Illumination's probes rather than a flat ambient light. The
polished floor and the metal ball mirror the room (TODO 5.7, D-358): what's in the picture from it, the rest from a reflection probe. Dust in
the air (fog with light in it, TODO 5.8, D-359) shows the sun's beams.

    python tools/samples/gen_atrium.py

Writes samples/Atrium/: Scenes/Main.scene. Run it again after changing something here; the output is the same every time.
"""

import hashlib
import math
import os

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
               "  PostProcessing3D { screenReflections 1 }", pos=(0, H / 2, 0)),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 62 farPlane 200 }",
               pos=(-1.9, 1.75, 4.2), rot=look(-22, -12)),  # from the back, over the floor toward the windows
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_atrium.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


def write(path: str, text: str) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)


def main() -> None:
    write("Assets/Scenes/Main.scene", scene())
    write("Assets/Scenes/Main.scene.meta", f"ayana-meta 1\nguid {guid('asset', 'Scenes/Main.scene')}\n")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Atrium\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
