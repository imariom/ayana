#!/usr/bin/env python3
"""Writes the Surfaces sample (TODO 5.10, D-361): a table by a window with things whose materials have a clear coat, sheen, or light that
passes through, each beside the same thing without. A lamp circles behind them, so that they light up from within in turn.

    python tools/samples/gen_surfaces.py

Writes samples/Surfaces/: Scenes/Main.scene, Materials/, Scripts/. Run it again after changing something here; the output is the same every time.
"""

import os

import gen_atrium as g
from gen_atrium import aim, block, entity, look, turn, vec

g.OUT = os.environ.get("AYANA_SURFACES_OUT") or os.path.join(g.ROOT, "samples", "Surfaces")

# name: (color, roughness, what makes it rich)
MATERIALS = {
    "Lacquer": ((0.45, 0.02, 0.03), 0.55, "clear_coat = 1\ncoat_roughness = 0.03\n"),
    "Velvet": ((0.06, 0.02, 0.16), 1.0, "sheen = 0.75 0.45 1\nsheen_roughness = 0.4\n"),
    "Wax": ((0.85, 0.72, 0.5), 0.45, "light_through = 0.75\nthrough_color = 1 0.5 0.22\nthrough_depth = 0.4\n"),
    "Leaf": ((0.14, 0.32, 0.05), 0.5, "light_through = 0.6\nthrough_color = 1 1 0.35\nthrough_depth = 0.1\n"),
}


def material(name: str, color, roughness, extra: str) -> None:
    path = f"Materials/{name}.material"
    g.write(f"Assets/{path}", f"# Ayana material\nbase_color = {' '.join(g.num(c) for c in color)}\nroughness = {g.num(roughness)}\n{extra}")
    g.write(f"Assets/{path}.meta", f"ayana-meta 1\nguid {g.guid('asset', path)}\n")


def thing(name, mesh, of, pos, size, rot=(0, 0, 0, 1), shadow=True):
    return entity(name, f'  MeshRenderer {{ mesh {mesh} materialAsset "Materials/{of}.material"{"" if shadow else " castShadows false"} }}', pos=pos, scale=size, rot=rot)


ORBIT = """-- Circles the lamp behind the table, out and back.
local start
local time = 0

function on_start(self)
    start = self.position
end

function on_update(self, dt)
    time = time + dt
    self.position = vector.create(start.x + math.sin(time * 0.5) * 2.4, start.y, start.z)
end
"""


def scene() -> str:
    things = [
        block("Table", (0, -0.1, 0), (9, 0.2, 3.4), (0.2, 0.13, 0.09), 0.5),
        block("Wall", (0, 2, -3.2), (16, 6, 0.2), (0.16, 0.17, 0.2)),
        block("Ground", (0, -1.2, 0), (30, 0.2, 30), (0.1, 0.1, 0.11)),
    ]
    for i, (of, x) in enumerate((("Lacquer", -2.7), ("Velvet", -0.9), ("Wax", 0.9))):
        things.append(thing(of, "Sphere", of, (x, 0.6, 0), (1.2, 1.2, 1.2)))
        things.append(thing(f"Plain {of}", "Sphere", f"Plain{of}", (x + 0.1, 0.24, 1.15), (0.48, 0.48, 0.48)))
    # A small plant: thin leaves around a stem.
    things.append(block("Pot", (2.8, 0.2, 0), (0.5, 0.4, 0.5), (0.5, 0.22, 0.12)))
    things.append(thing("Stem", "Cylinder", "PlainLeaf", (2.8, 0.75, 0), (0.05, 0.8, 0.05)))
    for i in range(7):
        a = turn((0, 1, 0), i * 137.5)
        tip = turn((0, 0, 1), 38 - i * 2)
        q = (a[3] * tip[0] + a[1] * tip[2], a[1] * tip[3], a[3] * tip[2] - a[1] * tip[0], a[3] * tip[3])  # a, then tip within it
        # The leaf reaches out along its own x.
        way = (1 - 2 * (q[1] ** 2 + q[2] ** 2), 2 * (q[0] * q[1] + q[2] * q[3]), 2 * (q[0] * q[2] - q[1] * q[3]))
        reach = 0.42
        things.append(thing(f"Leaf {i}", "Sphere", "Leaf" if i % 3 else "PlainLeaf",
                            (2.8 + way[0] * reach, 0.62 + i * 0.09 + way[1] * reach, way[2] * reach), (0.85, 0.02, 0.36), q))
    things += [
        entity("Window Light", "  Light { color (0.75 0.85 1) intensity 0.9 shadowDistance 20 }", rot=aim((0.7, -0.6, -0.7))),
        entity("Lamp", "  Light { kind Point color (1 0.78 0.5) intensity 24 range 9 }",
               f'  Scripts {{ entries [ {{ id {g.guid("orbit")} language Lua path "Scripts/orbit.lua" className "" enabled true properties [ ] }} ] }}',
               "  MeshRenderer { mesh Sphere materialAsset \"Materials/Bulb.material\" castShadows false }", pos=(0.6, 0.95, -1.7), scale=(0.08, 0.08, 0.08)),
        entity("Sky", "  Environment3D { skyTop (0.2 0.25 0.35) skyHorizon (0.35 0.36 0.4) ambientSky (0.4 0.45 0.55) ambientGround (0.2 0.17 0.15) ambientStrength 0.14 }"),
        # A tall window behind the camera, which the lacquer mirrors.
        *(thing(f"Window {i}", "Cube", "Window", (-4.2 + i * 1.7, 3.6, 6.5), (1.4, 3.2, 0.05), shadow=False) for i in range(2)),
        entity("Reflections", "  ReflectionProbe { size (16 7 14) always true }", pos=(0, 2.0, 1.2)),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 33 }", pos=(0.15, 1.9, 7.2), rot=look(0, -9)),
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_surfaces.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


def main() -> None:
    for name, (color, roughness, extra) in MATERIALS.items():
        material(name, color, roughness, extra)
        material("Plain" + name, color, roughness, "")
    material("Bulb", (0, 0, 0), 1, "emissive = 1 0.72 0.4\nemissive_strength = 12\n")
    material("Window", (0, 0, 0), 1, "emissive = 0.8 0.9 1\nemissive_strength = 5\n")
    g.write("Assets/Scripts/orbit.lua", ORBIT)
    g.write("Assets/Scripts/orbit.lua.meta", f"ayana-meta 1\nguid {g.guid('asset', 'Scripts/orbit.lua')}\n")
    g.write("Assets/Scenes/Main.scene", scene())
    g.write("Assets/Scenes/Main.scene.meta", f"ayana-meta 1\nguid {g.guid('asset', 'Scenes/Main.scene')}\n")
    g.write("project.ayana", "# Ayana project settings (key = value)\nname = Surfaces\nstart_scene = Scenes/Main.scene\n"
                             "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {g.OUT}")


if __name__ == "__main__":
    main()
