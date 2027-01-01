#!/usr/bin/env python3
"""Writes the Curios sample (TODO 6.1, D-374): five things on pedestals, each drawn by a material graph and no line of code: a force field, a
lava ball, a hologram, a jelly that wobbles and a crate that burns away.

    python tools/samples/gen_curios.py [path to ayana_editor_tests]

Writes samples/Curios/. The graphs are described here; the editor's own writer puts the code they stand for above them, through the test program
(built with the engine: build/macos-debug/bin/ayana_editor_tests unless another is named). The output is the same every time.
"""

import hashlib
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_CURIOS_OUT") or os.path.join(ROOT, "samples", "Curios")


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("curios",) + parts).encode()).hexdigest()


class Graph:
    """A material graph's text (editor/app/ShaderGraph.h)."""

    def __init__(self, draws: str):
        self.nodes, self.links, self.draws, self.count = [], [], draws, 0

    def node(self, kind: str, x: int, y: int, inputs=None, wires=None, name="", hint="", value=None, limits=None) -> int:
        """`inputs`: values by the input's place. `wires`: what's connected to it, a node or (node, output)."""
        self.count += 1
        self.nodes.append(f"//# node {self.count} {kind} {x} {y}")
        for at, v in (inputs or {}).items():
            v = v if isinstance(v, tuple) else (v,) * 4
            self.nodes.append(f"//#   in {at} " + " ".join(f"{c:g}" for c in tuple(v) + (0,) * (4 - len(v))))
        for key, text in (("name", name), ("hint", hint)):
            if text:
                self.nodes.append(f"//#   {key} {text}")
        if value is not None:
            v = value if isinstance(value, tuple) else (value,)
            self.nodes.append("//#   value " + " ".join(f"{c:g}" for c in v + (0,) * (4 - len(v))))
        if limits:
            self.nodes.append(f"//#   limits {limits[0]:g} {limits[1]:g}")
        for at, source in (wires or {}).items():
            source = source if isinstance(source, tuple) else (source, 0)
            self.links.append(f"//# link {source[0]} {source[1]} {self.count} {at}")
        return self.count

    def text(self) -> str:
        return "\n".join(["//# graph 1 0", f"//# draws {self.draws}"] + self.nodes + self.links) + "\n"


COLOR, ALPHA, GLOW, ROUGHNESS = 0, 1, 2, 4  # the Surface's pins


def force_field() -> Graph:
    g = Graph("mesh")
    tint = g.node("color", 0, 0, name="tint", hint="Its color", value=(0.35, 0.8, 1))
    strength = g.node("number", 0, 120, name="strength", hint="How bright it is", value=2.5, limits=(0, 6))
    rim = g.node("rim", 0, 260, {0: 2.5})
    where = g.node("position", 0, 380)
    height = g.node("split", 220, 380, wires={0: where})
    time = g.node("time", 220, 540, {0: 0.35})
    moving = g.node("subtract", 440, 420, wires={0: (height, 1), 1: time})
    ring = g.node("fraction", 640, 420, wires={0: moving})
    band = g.node("smooth", 840, 420, {1: 0.9, 2: 1}, {0: ring})
    faint = g.node("multiply", 1040, 420, {1: 0.35}, {0: band})
    both = g.node("add", 1040, 260, wires={0: rim, 1: faint})
    light = g.node("multiply", 640, 80, wires={0: tint, 1: strength})
    glow = g.node("multiply", 1260, 80, wires={0: light, 1: both})
    alpha = g.node("clamp", 1260, 260, wires={0: both})
    g.node("surface", 1500, 80, wires={COLOR: tint, ALPHA: alpha, GLOW: glow})
    return g


def lava() -> Graph:
    g = Graph("mesh")
    scroll = g.node("scroll", 0, 200, {1: (0.03, 0.015)})
    clouds = g.node("clouds", 220, 200, {1: 7}, {0: scroll})
    crack = g.node("smooth", 440, 200, {1: 0.47, 2: 0.3}, {0: clouds})  # from high to low: 1 in the clouds' gaps
    hot = g.node("color", 440, 0, name="hot", hint="What the cracks glow with", value=(1, 0.42, 0.08))
    heat = g.node("number", 440, 100, name="heat", hint="How bright they are", value=5, limits=(0, 12))
    pulse = g.node("pulse", 660, 360, wires={0: g.node("time", 440, 360, {0: 0.25})})
    beat = g.node("remap", 860, 360, {3: 0.6}, {0: pulse})
    power = g.node("multiply", 860, 60, wires={0: hot, 1: heat})
    alive = g.node("multiply", 1060, 120, wires={0: power, 1: beat})
    glow = g.node("multiply", 1260, 160, wires={0: alive, 1: crack})
    rock = g.node("gradient", 1060, 300, {0: (0.16, 0.14, 0.15), 1: (0.32, 0.28, 0.27)}, {2: clouds})
    rough = g.node("value", 1260, 400, value=0.9)
    g.node("surface", 1500, 160, wires={COLOR: rock, GLOW: glow, ROUGHNESS: rough})
    return g


def hologram() -> Graph:
    g = Graph("both")
    tint = g.node("color", 0, 0, name="tint", hint="Its color", value=(0.3, 1, 0.7))
    lines = g.node("number", 0, 120, name="lines", hint="How many lines there are in a unit", value=14, limits=(2, 60))
    height = g.node("split", 220, 260, wires={0: g.node("position", 0, 260)})
    scaled = g.node("multiply", 440, 200, wires={0: (height, 1), 1: lines})
    moving = g.node("subtract", 640, 200, wires={0: scaled, 1: g.node("time", 440, 340, {0: 2})})
    line = g.node("pulse", 840, 200, wires={0: moving})
    own = g.node("own", 0, 440)
    gray = g.node("brightness", 220, 440, wires={0: own})
    edge = g.node("rim", 440, 460, {0: 1.5})
    shape = g.node("add", 640, 440, wires={0: gray, 1: edge})
    lit = g.node("remap", 1040, 200, {3: 0.25}, {0: line})
    strength = g.node("multiply", 1240, 300, wires={0: shape, 1: lit})
    alpha = g.node("clamp", 1440, 320, {2: 0.85}, {0: strength})
    seen = g.node("multiply", 1640, 320, wires={0: alpha, 1: (own, 1)})
    glow = g.node("multiply", 1440, 80, wires={0: tint, 1: strength})
    g.node("surface", 1860, 80, wires={COLOR: g.node("fixedcolor", 1640, 0, value=(0, 0, 0)), ALPHA: seen, GLOW: glow})
    return g


def jelly() -> Graph:
    g = Graph("mesh")
    wobble = g.node("number", 0, 0, name="wobble", hint="How far it moves", value=0.06, limits=(0, 0.3))
    height = g.node("split", 220, 120, wires={0: g.node("position", 0, 120)})
    wave = g.node("multiply", 440, 120, {1: 7}, {0: (height, 1)})
    moving = g.node("add", 640, 120, wires={0: wave, 1: g.node("time", 440, 260, {0: 4})})
    sine = g.node("sine", 840, 120, wires={0: moving})
    far = g.node("multiply", 1040, 60, wires={0: sine, 1: wobble})
    out = g.node("multiply", 1240, 100, wires={0: g.node("normal", 1040, 220), 1: far})
    g.node("corners", 1460, 100, wires={0: out})
    tint = g.node("color", 840, 360, name="tint", hint="Its color", value=(0.95, 0.35, 0.6))
    edge = g.node("rim", 840, 480, {0: 2})
    inside = g.node("multiply", 1060, 420, {1: 0.7}, {0: tint})
    glow = g.node("multiply", 1260, 420, wires={0: inside, 1: edge})
    g.node("surface", 1460, 300, wires={COLOR: tint, GLOW: glow, ROUGHNESS: g.node("value", 1260, 560, value=0.12)})
    return g


def burning() -> Graph:
    g = Graph("mesh cutout")
    tide = g.node("pulse", 220, 0, wires={0: g.node("time", 0, 0, {0: 0.12})})
    gone = g.node("remap", 440, -60, {3: 0.2, 4: 0.58}, {0: tide})  # never all of it
    clouds = g.node("clouds", 220, 160, {1: 6}, {0: g.node("uv", 0, 160)})
    left = g.node("subtract", 440, 140, wires={0: clouds, 1: gone})
    there = g.node("step", 660, 200, {1: 0}, {0: left})
    edge = g.node("smooth", 660, 40, {1: 0.09, 2: 0}, {0: left})  # 1 at what's just going, 0 a little inside
    fire = g.node("color", 660, -100, name="fire", hint="What its edge burns with", value=(1, 0.5, 0.12))
    bright = g.node("multiply", 880, -60, {1: 9}, {0: fire})
    glow = g.node("multiply", 1080, 0, wires={0: bright, 1: edge})
    checks = g.node("checker", 660, 340, {1: (4, 4)})
    wood = g.node("gradient", 880, 340, {0: (0.42, 0.29, 0.18), 1: (0.55, 0.4, 0.26)}, {2: checks})
    g.node("surface", 1300, 60, wires={COLOR: wood, ALPHA: there, GLOW: glow})
    return g


GRAPHS = {"force-field": force_field, "lava": lava, "hologram": hologram, "jelly": jelly, "burning": burning}
BLENDS = {"force-field": "transparent", "hologram": "transparent", "burning": "cutout"}


def vec(*v) -> str:
    return "(" + " ".join(f"{c:g}" for c in v) + ")"


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1)) -> str:
    return "\n".join([f"entity {guid(name)} {{", f'  EntityInfo {{ name "{name}" }}', f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"])


def scene() -> str:
    things = [
        entity("Floor", "  MeshRenderer { mesh Cube material { baseColor (0.16 0.17 0.21) roughness 0.35 } }", pos=(0, -0.5, 0), scale=(400, 1, 400)),
        entity("Moon", "  Light { color (0.7 0.8 1) intensity 1.1 shadowDistance 25 }", rot=(-0.38, 0.2, 0.08, 0.9)),
        entity("Sky", "  Environment3D { skyTop (0.05 0.06 0.13) skyHorizon (0.13 0.13 0.24) skyGround (0.05 0.05 0.09) clouds 0 ambientSky (0.3 0.33 0.48) ambientGround (0.16 0.15 0.22) fogDensity 0.035 fogColor (0.13 0.13 0.24) sunGlow 0 }"),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 34 farPlane 250 bloomStrength 0.45 }", pos=(0, 1.9, 8.4), rot=(-0.055, 0, 0, 0.998)),
    ]
    shapes = {"force-field": "Sphere", "lava": "Sphere", "hologram": "Cube", "jelly": "Sphere", "burning": "Cube"}
    for i, (name, mesh) in enumerate(shapes.items()):
        x, title, path = (i - 2) * 1.75, name.replace("-", " ").title(), f"Materials/{name}.material"
        things.append(entity(f"Pedestal {i + 1}", "  MeshRenderer { mesh Cylinder material { baseColor (0.3 0.31 0.36) roughness 0.6 } }", pos=(x, 0.35, 0), scale=(1.1, 0.7, 1.1)))
        things.append(entity(title, f'  MeshRenderer {{ mesh {mesh} materialAsset @{guid("asset", path)} "{path}" }}', pos=(x, 1.35, 0), scale=(0.8,) * 3 if mesh == "Cube" else (1,) * 3, rot=(0, 0.3, 0, 0.954)))
    # The crate's fire lights its smoke from below, and the smoke shades what's behind it (D-456).
    things.append(entity("Fire Light", "  Light { kind Point color (1 0.5 0.2) intensity 4 range 6 shadows true }", pos=(3.5, 1.95, 0.45)))
    things.append(entity("Smoke", "  ParticleEmitter3D { rate 26 maxParticles 120 shape Box spawnSize (0.5 0.1 0.5) lifetime (2.5 3.5) speed (0.35 0.6) direction (0.1 1 0) spread 14 gravity (0.06 0.08 0) "
                         "startColor (0.5 0.48 0.47 0.34) endColor (0.5 0.5 0.52 0) startSize 0.35 endSize 1.1 blend Alpha lit true lamps true shadow 0.7 }", pos=(3.5, 1.8, 0)))
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_curios.py: change it there.\nayana-scene 2\nname \"Main\"\n\n" + "\n\n".join(things) + "\n")


def write(path: str, text: str) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)


def main() -> None:
    writer = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "macos-debug", "bin", "ayana_editor_tests")
    if not os.path.isfile(writer):
        sys.exit(f"{writer} isn't there: build the engine, or name its ayana_editor_tests")
    write("Assets/Scenes/Main.scene", scene())
    assets = ["Scenes/Main.scene"]
    for name, make in GRAPHS.items():
        write(f"Assets/Materials/{name}.shader", make().text())
        write(f"Assets/Materials/{name}.material", f"shader = Materials/{name}.shader\n" + (f"blend = {BLENDS[name]}\n" if name in BLENDS else ""))
        assets += [f"Materials/{name}.shader", f"Materials/{name}.material"]
    for path in assets:
        write(f"Assets/{path}.meta", f"ayana-meta 1\nguid {guid('asset', path)}\n")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Curios\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    subprocess.run([writer, "--test-case=material graphs: the samples'*"], check=True, stdout=subprocess.DEVNULL, env={**os.environ, "AYANA_WRITE_GRAPHS": OUT})
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
