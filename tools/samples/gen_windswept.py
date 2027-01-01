#!/usr/bin/env python3
"""Writes the Windswept sample (TODO 4.17, D-292; TODO 9.14, D-462): cloth. The explorer from The Lost Gate wears a modeled
cape, a part of its own model that hangs from its skin, follows its walk, falls against its back and blows in the breeze;
a flag flies from a pole in a stronger wind; a curtain that can be cut hangs from two hooks in a gateway; and a stone
tears through a paper screen. The explorer is moved by motion matching (D-291), as in Stroll: the
left stick or WASD, or a tour by itself until either is touched.

    python tools/samples/gen_windswept.py

Writes samples/Windswept/: Scenes/Main.scene, Scripts/steer.lua, follow.lua and show.lua, Models/screen.gltf, and
Models/explorer.glb: the one of samples/LostGate with a cape. Run it again after changing something here; the output is the same every time.
"""

import base64
import hashlib
import json
import math
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.environ.get("AYANA_WINDSWEPT_OUT") or os.path.join(ROOT, "samples", "Windswept")
EXPLORER = os.path.join(ROOT, "samples", "LostGate", "Assets", "Models", "explorer.glb")


def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("windswept",) + parts).encode()).hexdigest()


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def entity(name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1)) -> str:
    return "\n".join([f"entity {guid(name)} {{", f'  EntityInfo {{ name "{name}" }}',
                      f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"])


def script(name: str, path: str) -> str:
    return (f'  Scripts {{ entries [ {{ id {guid("script", name)} language Lua path @{guid("asset", path)} "{path}" className "" enabled true '
            "properties [ ] } ] }")


def scene() -> str:
    things = [
        entity("Ground", "  MeshRenderer { mesh Cube material { baseColor (0.46 0.52 0.38) roughness 1 } }", "  Collider3D { size (1 1 1) }", pos=(0, -0.5, 0), scale=(120, 1, 120)),
    ]
    # Stones in rings, so that how it moves shows against something.
    for ring, (radius, count) in enumerate(((6, 8), (14, 16))):
        for i in range(count):
            a = 2 * math.pi * i / count + ring * 0.2
            things.append(entity(f"Stone {ring} {i}", "  MeshRenderer { mesh Cube material { baseColor (0.62 0.6 0.56) roughness 0.9 } }",
                                 pos=(radius * math.cos(a), 0.3, radius * math.sin(a)), scale=(0.5, 0.6, 0.5)))
    things += [
        entity("Sun", "  Light { color (1 0.94 0.82) intensity 3 shadowDistance 30 }", rot=(-0.38, 0.2, 0.08, 0.9)),
        entity("Sky", "  Environment3D { skyTop (0.3 0.5 0.85) skyHorizon (0.78 0.84 0.9) }"),
        entity("Explorer", '  MeshRenderer { model @' + guid("asset", "Models/explorer.glb") + ' "Models/explorer.glb" material { baseColor (1 1 1) } }',
               '  Animator3D { clip "Idle" }',
               "  MotionMatcher { walkSpeed 1.2 runSpeed 3 librarySeconds 3600 responsiveness 0.2 }",
               '  FootPlacement { leftFoot "Foot Left" rightFoot "Foot Right" }',
               script("Explorer", "Scripts/steer.lua")),
        # The cape: a part of the explorer's model, held at the points that are painted black, along the shoulders.
        "\n".join([f"entity {guid('Cape')} {{", f"  parent {guid('Explorer')}", '  EntityInfo { name "Cape" }', "  Transform { position (0 0 0) }",
                   '  Cloth { part "Cape" pin Painted staysWithin 0.6 stiffness 0.5 wind (0.6 0 -0.4) gusts 0.5 thickness 0.015 }',
                   "}"]),
        # Its back, for the cape to fall against: a capsule that follows the spine.
        "\n".join([f"entity {guid('Back')} {{", f"  parent {guid('Explorer')}", '  EntityInfo { name "Back" }', "  Transform { position (0 0 0) }",
                   '  JointFollower { joint "Spine" offset (0 0.1 0) }',
                   "  Collider3D { shape Capsule radius 0.16 height 0.62 }", "  RigidBody3D { type Kinematic }", "}"]),
        entity("Pole", "  MeshRenderer { mesh Cube material { baseColor (0.35 0.3 0.25) roughness 0.8 } }", "  Collider3D { size (1 1 1) }",
               pos=(-4, 2, -4), scale=(0.12, 4, 0.12)),
        entity("Flag", "  Cloth { size (1.5 0.9) columns 14 rows 9 pin LeftEdge material { baseColor (0.15 0.3 0.75) roughness 0.8 } stiffness 0.4 wind (4 0 1.2) gusts 0.6 }",
               pos=(-3.94, 3.9, -4)),
        entity("Gate Left", "  MeshRenderer { mesh Cube material { baseColor (0.62 0.6 0.56) roughness 0.9 } }", "  Collider3D { size (1 1 1) }",
               pos=(3, 1.4, -5), scale=(0.4, 2.8, 0.4)),
        entity("Gate Right", "  MeshRenderer { mesh Cube material { baseColor (0.62 0.6 0.56) roughness 0.9 } }", "  Collider3D { size (1 1 1) }",
               pos=(5, 1.4, -5), scale=(0.4, 2.8, 0.4)),
        entity("Lintel", "  MeshRenderer { mesh Cube material { baseColor (0.62 0.6 0.56) roughness 0.9 } }", "  Collider3D { size (1 1 1) }",
               pos=(4, 2.95, -5), scale=(2.4, 0.3, 0.4)),
        entity("Curtain", "  Cloth { size (1.6 2.4) columns 12 rows 16 pin TopCorners material { baseColor (0.85 0.75 0.45) roughness 0.95 } stiffness 0.3 wind (0.5 0 1.5) gusts 0.7 }",
               pos=(4, 2.78, -5)),
        # A paper screen in a frame, held all round, and the stone that goes through it.
        entity("Screen", '  Cloth { model @' + guid("asset", "Models/screen.gltf") + ' "Models/screen.gltf" pin Painted stiffness 0.7 tearsAt 1.15 thickness 0.01 }',
               pos=(0, 1.3, -5)),
        *[entity(f"Frame {name}", "  MeshRenderer { mesh Cube material { baseColor (0.3 0.2 0.14) roughness 0.8 } }", pos=(x, y, -5), scale=size)
          for name, x, y, size in (("Left", -0.95, 1.1, (0.1, 2.2, 0.1)), ("Right", 0.95, 1.1, (0.1, 2.2, 0.1)), ("Top", 0, 2.2, (2, 0.1, 0.1)), ("Bottom", 0, 0.4, (2, 0.1, 0.1)))],
        entity("Stone", "  MeshRenderer { mesh Sphere material { baseColor (0.4 0.38 0.36) roughness 0.9 } }", "  Collider3D { shape Sphere radius 0.5 }",
               "  RigidBody3D { type Dynamic mass 20 continuous true }", pos=(0, 0.25, -9), scale=(0.44, 0.44, 0.44)),
        entity("Show", script("Show", "Scripts/show.lua"), pos=(0, 0, 0)),
        entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 50 farPlane 200 }", script("Camera", "Scripts/follow.lua"), pos=(0, 3, 5)),
    ]
    return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_windswept.py: change it there.\n"
            'ayana-scene 2\nname "Main"\n\n' + "\n\n".join(things) + "\n")


STEER = """-- Steers the explorer by motion matching (Windswept, as Stroll, D-291). The left stick or WASD says where to go, as the screen shows
-- it: pushed halfway it walks, all the way it runs. Until one of them is touched, it takes a tour by itself.
local TOUR = { -- seconds, and the way to go (x, z), in units a second
    {2.5, 0, 0}, {3, 0, -1.2}, {3, 1.2, 0}, {3.5, 0, 3}, {2, 0, 0},
    {3, -1.2, 0}, {3, -2.1, -2.1}, {2.5, 0, 0}, {4, 1.2, 1.2}, {3, 0, -3},
}
local t, touched = 0, false

function on_update(self, dt)
    t = t + dt
    local x, y = input.axis("horizontal"), input.axis("vertical")
    if math.abs(x) + math.abs(y) > 0.15 then touched = true end
    local want
    if touched then
        want = vec(x * 3, 0, -y * 3) -- the camera looks along -Z: up on the stick is away from it
    else
        local total = 0
        for _, step in ipairs(TOUR) do total = total + step[1] end
        local at = t % total
        for _, step in ipairs(TOUR) do
            if at < step[1] then
                want = vec(step[2], 0, step[3])
                break
            end
            at = at - step[1]
        end
    end
    self.MotionMatcher.desiredVelocity = want
end
"""

FOLLOW = """-- Follows the explorer from behind and above, easing after it (Windswept).
function on_update(self, dt)
    local who = scene.find("Explorer")
    if not who then return end
    local target = who.position + vec(0, 3, 5)
    self.position = self.position + (target - self.position) * math.min(1, dt * 2.5)
    self:look_at(who.position + vec(0, 0.7, 0))
end
"""


SHOW = """-- What tears and what's cut (Windswept, D-462). The space bar throws the stone through the paper screen, C cuts the curtain. Until
-- one of them is pressed, both happen by themselves. What was torn is mended a few seconds later.
local t, touched = 0, false
local mend = {} -- a cloth, and the seconds until it's whole again

local function later(cloth, seconds)
    for _, m in ipairs(mend) do
        if m.cloth == cloth then m.left = seconds return end
    end
    table.insert(mend, {cloth = cloth, left = seconds})
end

local function throw()
    local stone = scene.find("Stone")
    stone.position = vec(0.2, 1.1, -8.5)
    stone.velocity = vec(-0.3, 2.2, 9)
    later(scene.find("Screen"), 6)
end

local function cut()
    local curtain = scene.find("Curtain")
    local from = curtain.position + vec(-1.2, -0.8 - 0.8 * game.random(0, 1), 0)
    local to = curtain.position + vec(1.2, -0.8 - 0.8 * game.random(0, 1), 0)
    if curtain:cut_cloth(from, to) then later(curtain, 6) end
end

function on_update(self, dt)
    local before = t
    t = t + dt
    if input.pressed("space") then touched = true throw() end
    if input.pressed("c") then touched = true cut() end
    if not touched then
        if before % 10 < 2 and t % 10 >= 2 then throw() end
        if before % 10 < 4 and t % 10 >= 4 then cut() end
    end
    for i = #mend, 1, -1 do -- off and on again: made anew
        local m = mend[i]
        m.left = m.left - dt
        if m.left <= 0 then
            m.cloth.Cloth.enabled = not m.cloth.Cloth.enabled
            if m.cloth.Cloth.enabled then table.remove(mend, i) else m.left = 0.05 end
        end
    end
end
"""


# --- Models ---

BLACK, WHITE = (0, 0, 0, 65535), (65535, 65535, 65535, 65535)


def grid(columns: int, rows: int) -> list:
    """The triangles of a grid, row by row from the top, a list for each row; seen from +Z when it goes right along +X."""
    out = []
    for j in range(rows - 1):
        row = []
        for i in range(columns - 1):
            a = j * columns + i
            row += [a, a + columns, a + 1, a + 1, a + columns, a + columns + 1]
        out.append(row)
    return out


class Buffer:
    """Adds views and accessors to a glTF document."""

    def __init__(self, doc: dict, data: bytes):
        self.doc, self.data = doc, bytearray(data)

    def add(self, fmt: str, kind: int, shape: str, rows: list, **more) -> int:
        while len(self.data) % 4:
            self.data.append(0)
        start = len(self.data)
        for r in rows:
            self.data += struct.pack("<" + fmt, *r)
        self.doc["bufferViews"].append({"buffer": 0, "byteOffset": start, "byteLength": len(self.data) - start})
        self.doc["accessors"].append({"bufferView": len(self.doc["bufferViews"]) - 1, "componentType": kind, "count": len(rows), "type": shape, **more})
        return len(self.doc["accessors"]) - 1

    def points(self, places: list) -> int:
        places = [tuple(round(x, 4) for x in p) for p in places]
        return self.add("3f", 5126, "VEC3", places, min=[min(p[i] for p in places) for i in range(3)], max=[max(p[i] for p in places) for i in range(3)])


def explorer() -> bytes:
    """The explorer, and a cape on its back: an arc round the shoulders that widens toward a scalloped, gilded hem."""
    with open(EXPLORER, "rb") as fh:
        glb = fh.read()
    size = struct.unpack("<I", glb[12:16])[0]
    doc, data = json.loads(glb[20:20 + size]), glb[28 + size:]
    b = Buffer(doc, data)
    columns, rows = 15, 15
    places, normals, colors = [], [], []
    for j in range(rows):
        v = j / (rows - 1)
        for i in range(columns):
            u = i / (columns - 1)
            a = math.radians(-78 + 156 * u) * (1 - 0.25 * v)
            r = 0.16 + 0.16 * v
            hem = 0.035 * math.cos(u * 2 * math.pi * 3) * v
            places.append((r * 1.15 * math.sin(-a), 0.965 - 0.03 * (2 * u - 1) ** 2 - 0.66 * v + hem, 0.02 - r * math.cos(a)))
            normals.append((round(math.sin(-a), 4), 0.0, round(-math.cos(a), 4)))
            colors.append(BLACK if j == 0 else WHITE)
    spine = next(i for i, n in enumerate(doc["nodes"]) if n["name"] == "Spine")
    joint = doc["skins"][0]["joints"].index(spine)
    attributes = {"POSITION": b.points(places), "NORMAL": b.add("3f", 5126, "VEC3", normals), "COLOR_0": b.add("4H", 5123, "VEC4", colors, normalized=True),
                  "JOINTS_0": b.add("4B", 5121, "VEC4", [(joint, 0, 0, 0)] * len(places)), "WEIGHTS_0": b.add("4f", 5126, "VEC4", [(1, 0, 0, 0)] * len(places))}
    quads = grid(columns, rows)
    red, gold = sum(quads[:-1], []), quads[-1]
    first = len(doc["materials"])
    doc["materials"] += [{"name": name, "doubleSided": True, "pbrMetallicRoughness": {"baseColorFactor": [*color, 1], "metallicFactor": metal, "roughnessFactor": rough}}
                         for name, color, metal, rough in (("Cape", (0.42, 0.04, 0.05), 0, 0.85), ("Hem", (0.85, 0.6, 0.2), 0.6, 0.45))]
    doc["meshes"].append({"name": "Cape", "primitives": [{"attributes": attributes, "indices": b.add("H", 5123, "SCALAR", [(i,) for i in part]), "material": first + k}
                                                       for k, part in enumerate((red, gold))]})
    doc["nodes"].append({"name": "Cape", "mesh": len(doc["meshes"]) - 1, "skin": 0})
    doc["scenes"][doc.get("scene", 0)]["nodes"].append(len(doc["nodes"]) - 1)
    while len(b.data) % 4:
        b.data.append(0)
    doc["buffers"][0]["byteLength"] = len(b.data)
    text = json.dumps(doc, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    return (struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(b.data)) + struct.pack("<I4s", len(text), b"JSON") + text
            + struct.pack("<I4s", len(b.data), b"BIN\0") + bytes(b.data))


def screen() -> str:
    """A sheet of paper 1.8 units wide and 1.7 high, painted black all round: that's where its frame holds it."""
    columns, rows = 19, 18
    doc = {"asset": {"version": "2.0", "generator": "gen_windswept.py"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"name": "Paper", "mesh": 0}],
           "materials": [{"name": "Paper", "doubleSided": True, "pbrMetallicRoughness": {"baseColorFactor": [0.92, 0.87, 0.74, 1], "metallicFactor": 0, "roughnessFactor": 0.95}}],
           "bufferViews": [], "accessors": []}
    b = Buffer(doc, b"")
    at = [(i, j) for j in range(rows) for i in range(columns)]
    attributes = {"POSITION": b.points([(-0.9 + 1.8 * i / (columns - 1), 0.85 - 1.7 * j / (rows - 1), 0) for i, j in at]), "NORMAL": b.add("3f", 5126, "VEC3", [(0, 0, 1)] * len(at)),
                  "COLOR_0": b.add("4H", 5123, "VEC4", [BLACK if i in (0, columns - 1) or j in (0, rows - 1) else WHITE for i, j in at], normalized=True)}
    doc["meshes"] = [{"name": "Paper", "primitives": [{"attributes": attributes, "indices": b.add("H", 5123, "SCALAR", [(i,) for row in grid(columns, rows) for i in row]), "material": 0}]}]
    doc["buffers"] = [{"byteLength": len(b.data), "uri": "data:application/octet-stream;base64," + base64.b64encode(bytes(b.data)).decode()}]
    return json.dumps(doc, indent=1) + "\n"


def write(path: str, text: str) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)


def meta(path: str) -> None:
    write("Assets/" + path + ".meta", f"ayana-meta 1\nguid {guid('asset', path)}\n")


def main() -> None:
    write("Assets/Scenes/Main.scene", scene())
    meta("Scenes/Main.scene")
    write("Assets/Scripts/steer.lua", STEER)
    meta("Scripts/steer.lua")
    write("Assets/Scripts/follow.lua", FOLLOW)
    meta("Scripts/follow.lua")
    write("Assets/Scripts/show.lua", SHOW)
    meta("Scripts/show.lua")
    os.makedirs(os.path.join(OUT, "Assets", "Models"), exist_ok=True)
    with open(os.path.join(OUT, "Assets", "Models", "explorer.glb"), "wb") as fh:
        fh.write(explorer())
    meta("Models/explorer.glb")
    write("Assets/Models/screen.gltf", screen())
    meta("Models/screen.gltf")
    write("project.ayana", "# Ayana project settings (key = value)\nname = Windswept\nstart_scene = Scenes/Main.scene\n"
                           "engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n")
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
