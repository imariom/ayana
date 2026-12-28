#!/usr/bin/env python3
"""Writes the Gallery of Mirrors sample (TODO 6.10, D-385): a hall of mirrors in which the explorer's face is only ever seen in them, with keys that change
how the reflections are made.

    python tools/samples/gen_galleryofmirrors.py

Writes samples/GalleryOfMirrors/, and copies the explorer from samples/LostGate. Run it again after changing something here; the output is the same every time.
"""

import math

from kit import Sample, png, rect, turn, vec, words

s = Sample("GalleryOfMirrors")
UP = (0, 1, 0)
WIDE, NEAR, FAR, HIGH = 6, 8, -16, 5.4  # the hall: from -6 to 6, from 8 to -16
GOLD, BRASS = ((0.95, 0.72, 0.34), 0.28, 1), ((0.86, 0.62, 0.3), 0.12, 1)  # color, roughness, metallic

WALK = """-- The explorer: WASD or the arrows, as the camera sees it. Shift runs.
properties = { speed = 1.5, run = 3.4 }

local view
local touched = false

function on_start(self)
    view = scene.find("Main Camera")
end

function on_update(self, dt)
    local x, y = input.axis("horizontal"), input.axis("vertical")
    local body, fast = self.CharacterController3D, input.down("shift")
    local ahead = view.forward
    local way = vec(-ahead.z * x + ahead.x * y, 0, ahead.x * x + ahead.z * y)
    local moving = vector.magnitude(way) > 0.1
    if moving then
        way = vector.normalize(way)
        self:look_at(self.position - way) -- the model looks along +Z
    else
        way = vec(0, 0, 0)
    end
    local speed = fast and properties.run or properties.speed
    body.velocity = vec(way.x * speed, body.velocity.y, way.z * speed)
    local clip = if not moving then "Idle" elseif fast then "Run" else "Walk"
    if self.Animator3D.clip ~= clip then self:play_clip(clip) end
    if moving and not touched then
        touched = true
        ui.show("Hint", false)
    end
end
"""

FOLLOW = f"""-- The camera behind the explorer. The mouse turns it while its button is held, Q and E turn it too, and it stays inside the hall.
local who, around, tilt, last = nil, 0, 12, nil

function on_start(self)
    who = scene.find("Explorer")
end

function on_late_update(self, dt)
    local mouse = input.mouse_position()
    if last and input.mouse_down("left") then
        around = around - (mouse.x - last.x) * 0.3
        tilt = math.clamp(tilt + (mouse.y - last.y) * 0.2, -8, 50)
    end
    last = mouse
    around = around + ((input.down("q") and 1 or 0) - (input.down("e") and 1 or 0)) * 90 * dt
    local a, b = math.rad(around), math.rad(tilt)
    local eyes = who.position + vec(0, 1.35, 0)
    local at = eyes + vec(math.sin(a) * math.cos(b), math.sin(b), math.cos(a) * math.cos(b)) * 3.4
    self.position = vec(math.clamp(at.x, {-WIDE + 0.4}, {WIDE - 0.4}), math.clamp(at.y, 0.3, {HIGH - 0.4}), math.clamp(at.z, {FAR + 0.4}, {NEAR - 0.4}))
    self:look_at(eyes + vec(0, 0.15, 0))
end
"""

COMPARE = """-- Three ways to make a reflection (Gallery of Mirrors, D-385).
local ways = {
    { name = "1  Traced: all of the hall, as it is now", traced = 1, screen = 0 },
    { name = "2  From the screen: only what's in the picture", traced = 0, screen = 1 },
    { name = "3  From a probe: the hall as it was at the start", traced = 0, screen = 0 },
}

local view

function on_start(self)
    view = scene.find("Main Camera")
    game.state.way = 1
end

function on_update(self, dt)
    for i, way in ways do
        if input.pressed(tostring(i)) then
            game.state.way = i
            view.PostProcessing3D.tracedReflections = way.traced
            view.PostProcessing3D.screenReflections = way.screen
            ui.set_text("Way", way.name)
        end
    end
    if input.pressed("f") then -- every pixel traced, or fewer and put together over several pictures
        view.PostProcessing3D.renderScale = view.PostProcessing3D.renderScale < 1 and 1 or 0.67
    end
end
"""

VISITOR = """-- A visitor who walks from one work to the next, and looks at each for a while.
local works = { vec(3.6, 0, 2), vec(3.6, 0, -3), vec(3.6, 0, -8), vec(-3.4, 0, -8), vec(-3.4, 0, -3), vec(-3.4, 0, 2) }
local at, wait = 1, 0

function on_update(self, dt)
    local to = works[at] - self.position
    local far = vector.magnitude(to)
    if wait > 0 then
        wait = wait - dt
        self:look_at(self.position - vec(to.x > 0 and 1 or works[at].x, 0, 0)) -- to the wall
        if wait <= 0 then at = at % #works + 1 end
    elseif far < 0.05 then
        wait = 3
        self:play_clip("Idle")
    else
        if self.Animator3D.clip ~= "Walk" then self:play_clip("Walk") end
        self.position = self.position + to * math.min(1, dt * 1.2 / far)
        self:look_at(self.position - to)
    end
end
"""

SPIN = """-- Turns around, by so many degrees a second.
properties = { speed = 20 }

function on_update(self, dt)
    self.rotation_3d = vec(0, game.time() * properties.speed % 360, 0)
end
"""


def paint(color, rough=0.5, metal=0.0) -> str:
    return f"baseColor {vec(*color)} roughness {rough}" + (f" metallic {metal}" if metal else "")


def thing(name, mesh, pos, scale, look, *more, rot=(0, 0, 0, 1), parent="", solid=False, shadows=True) -> str:
    """`look` is a color with its roughness and metallic, or the name of a material's file."""
    material = f"materialAsset {s.asset(f'Materials/{look}.material')}" if isinstance(look, str) else f"material {{ {paint(*look)} }}"
    return s.entity(name, f"  MeshRenderer {{ mesh {mesh} {material}{'' if shadows else ' castShadows false'} }}", *(["  Collider3D { }"] if solid else []), *more, pos=pos, scale=scale, rot=rot, parent=parent)


def mirror(name, pos, size, degrees, look=((0.96, 0.97, 0.97), 0.015, 1), thick=0.12):
    """A mirror in a golden frame. At 0 degrees it looks along +Z."""
    w, h = size
    yield s.entity(name, pos=pos, rot=turn(UP, degrees))
    yield thing(f"{name} Glass", "Cube", (0, 0, 0), (w, h, 0.05), look, parent=name)
    for side, x, y, sw, sh in (("Top", 0, h / 2, w + thick * 2, thick), ("Bottom", 0, -h / 2, w + thick * 2, thick), ("Left", -w / 2 - thick / 2, 0, thick, h), ("Right", w / 2 + thick / 2, 0, thick, h)):
        yield thing(f"{name} {side}", "Cube", (x, y, 0.03), (sw, sh, 0.13), GOLD, parent=name)


def plinth(name, x, z, high=0.9):
    yield thing(f"{name} Plinth", "Cube", (x, high / 2, z), (0.95, high, 0.95), ((0.86, 0.84, 0.8), 0.35), solid=True)
    yield thing(f"{name} Slab", "Cube", (x, high + 0.03, z), (1.08, 0.06, 1.08), ((0.86, 0.84, 0.8), 0.35))
    yield s.entity(name, pos=(x, high + 0.06, z), rot=turn(UP, -90 if x > 0 else 0))


def works():
    """Four works along the right wall, each of a few plain shapes. They look at the mirrors."""
    side = (0, 0, 1)
    yield from plinth("Cat", 4.9, 2)
    blue = ((0.08, 0.24, 0.72), 0.25)
    yield from (thing("Cat Body", "Capsule", (0, 0.42, -0.06), (0.52, 0.44, 0.5), blue, parent="Cat"), thing("Cat Head", "Sphere", (0, 0.95, 0.08), (0.46, 0.4, 0.42), blue, parent="Cat"),
                thing("Cat Left Ear", "Cone", (-0.13, 1.17, 0.08), (0.15, 0.2, 0.12), blue, rot=turn(side, 12), parent="Cat"), thing("Cat Right Ear", "Cone", (0.13, 1.17, 0.08), (0.15, 0.2, 0.12), blue, rot=turn(side, -12), parent="Cat"),
                thing("Cat Left Eye", "Sphere", (-0.09, 0.98, 0.27), (0.07, 0.09, 0.05), "glow", parent="Cat"), thing("Cat Right Eye", "Sphere", (0.09, 0.98, 0.27), (0.07, 0.09, 0.05), "glow", parent="Cat"),
                thing("Cat Tail", "Capsule", (0.3, 0.2, -0.2), (0.1, 0.32, 0.1), blue, rot=turn(side, -70), parent="Cat"))
    yield from plinth("Totem", 4.9, -3)
    for i, (mesh, up, size, color) in enumerate((("Cylinder", 0.15, (0.62, 0.3, 0.62), (0.9, 0.3, 0.12)), ("Sphere", 0.55, (0.54, 0.54, 0.54), (0.96, 0.72, 0.1)), ("Cube", 0.98, (0.36, 0.36, 0.36), (0.1, 0.52, 0.42)), ("Sphere", 1.3, (0.3, 0.3, 0.3), (0.88, 0.86, 0.8)), ("Cone", 1.62, (0.3, 0.36, 0.3), (0.84, 0.16, 0.24)))):
        yield thing(f"Totem {i + 1}", mesh, (0, up, 0), size, (color, 0.4), rot=turn(UP, 45 if mesh == "Cube" else 0), parent="Totem")
    yield from plinth("Bird", 4.9, -8)
    pink = ((0.92, 0.3, 0.42), 0.35)
    yield from (thing("Bird Leg", "Cylinder", (0.05, 0.34, 0), (0.04, 0.68, 0.04), BRASS, parent="Bird"), thing("Bird Body", "Sphere", (0, 0.8, -0.04), (0.4, 0.38, 0.62), pink, rot=turn((1, 0, 0), -14), parent="Bird"),
                thing("Bird Neck", "Capsule", (0, 1.13, 0.27), (0.1, 0.32, 0.1), pink, rot=turn((1, 0, 0), 12), parent="Bird"), thing("Bird Head", "Sphere", (0, 1.44, 0.34), (0.19, 0.18, 0.22), pink, parent="Bird"),
                thing("Bird Beak", "Cone", (0, 1.41, 0.5), (0.09, 0.2, 0.09), ((0.12, 0.1, 0.1), 0.4), rot=turn((1, 0, 0), 105), parent="Bird"))
    yield from plinth("Flame", 4.9, -13)
    for i in range(7):  # slabs that turn as they go up
        yield thing(f"Flame {i + 1}", "Cube", (0, 0.12 + i * 0.2, 0), (0.62 - i * 0.07, 0.18, 0.62 - i * 0.07), ((0.95 - i * 0.02, 0.24 + i * 0.09, 0.06), 0.3), rot=turn(UP, i * 14), parent="Flame")


def hall():
    long, middle = NEAR - FAR, (NEAR + FAR) / 2
    green, dark, white = ((0.05, 0.2, 0.18), 0.75), ((0.07, 0.05, 0.045), 0.35), ((0.86, 0.83, 0.76), 0.8)
    red = ((0.32, 0.05, 0.07), 0.8)
    yield thing("Floor", "Cube", (0, -0.1, middle), (WIDE * 2, 0.2, long), "floor", solid=True)
    yield thing("Carpet", "Cube", (0, 0.006, middle), (1.9, 0.02, long - 1.4), ((0.42, 0.035, 0.05), 1))
    for x in (-0.86, 0.86):
        yield thing(f"Carpet Edge {x}", "Cube", (x, 0.009, middle), (0.07, 0.02, long - 1.4), ((0.72, 0.5, 0.16), 0.9))
    yield thing("Ceiling", "Cube", (0, HIGH + 0.1, middle), (WIDE * 2, 0.2, long), white)
    for name, x, z, w, d, look in (("Left Wall", -WIDE - 0.1, middle, 0.2, long, green), ("Right Wall", WIDE + 0.1, middle, 0.2, long, red), ("End Wall", 0, FAR - 0.1, WIDE * 2, 0.2, green), ("Start Wall", 0, NEAR + 0.1, WIDE * 2, 0.2, green)):
        yield thing(name, "Cube", (x, HIGH / 2, z), (w, HIGH, d), look, solid=True)
        dx, dz = (0.06 if x < 0 else -0.06 if x > 0 else 0) * 2, (0.06 if z == FAR - 0.1 else -0.06 if z == NEAR + 0.1 else 0) * 2
        for part, up, tall, color in (("Panel", 0.4, 0.8, dark), ("Rail", 0.83, 0.05, GOLD), ("Cornice", HIGH - 0.14, 0.28, white), ("Cornice Rail", HIGH - 0.32, 0.05, GOLD)):
            yield thing(f"{name} {part}", "Cube", (x + dx, up, z + dz), (w, tall, d), color)
    for name, x, y, w, h, out, look in (("Door Frame", 0, 1.55, 2.5, 3.1, 0.2, GOLD), ("Left Door", -0.56, 1.45, 1.1, 2.9, 0.26, dark), ("Right Door", 0.56, 1.45, 1.1, 2.9, 0.26, dark), ("Left Handle", -0.12, 1.3, 0.05, 0.34, 0.36, BRASS), ("Right Handle", 0.12, 1.3, 0.05, 0.34, 0.36, BRASS)):
        yield thing(name, "Cube", (x, y, NEAR - out / 2), (w, h, out), look)
    for x in (-3.1, 3.1):  # columns of brass, which mirror too
        for z in (4.5, -0.5, -5.5, -10.5):
            yield thing(f"Column {x} {z}", "Cylinder", (x, HIGH / 2, z), (0.34, HIGH, 0.34), BRASS, solid=True)
            for part, up in (("Foot", 0.09), ("Head", HIGH - 0.42)):
                yield thing(f"Column {part} {x} {z}", "Cube", (x, up, z), (0.52, 0.18, 0.52), dark)
    for i, z in enumerate((4.5, -1.5, -7.5, -13)):  # lamps on rods
        yield thing(f"Rod {i + 1}", "Cylinder", (0, HIGH - 0.45, z), (0.03, 0.9, 0.03), BRASS)
        yield thing(f"Lamp {i + 1}", "Sphere", (0, HIGH - 1.05, z), (0.42, 0.42, 0.42), "lamp", shadows=False)
        yield s.entity(f"Light {i + 1}", "  Light { kind Point color (1 0.84 0.62) intensity 17 range 15 shadowStart 0.4 }", pos=(0, HIGH - 1.05, z))


def floor(x, y):
    """Four tiles of dark marble, black and green, with veins."""
    black = (x < 128) == (y < 128)
    k = math.sin(x * math.tau / 128 + 2.2 * math.sin(y * math.tau / 128 + 1) + 1.1 * math.sin((x + y) * math.tau / 128 * 2))
    vein = max(0, 1 - abs(k) * 9) * 0.55
    if min(x % 128, y % 128) < 1:
        return (12, 12, 12, 255)
    r, g, b = (13, 14, 16) if black else (30, 58, 50)
    return tuple(round(c + (170 - c) * vein * 0.5) for c in (r, g, b)) + (255,)


def main() -> None:
    walker = (f"  MeshRenderer {{ model {s.asset('Models/explorer.glb')} material {{ baseColor (1 1 1) }} }}", '  Animator3D { clip "Idle" }')
    middle = (NEAR + FAR) / 2
    things = [
        s.entity("Main Camera", "  CameraComponent { mode Perspective fovYDegrees 58 farPlane 80 bloomStrength 0.25 }", "  PostProcessing3D { tracedReflections 1 renderScale 0.67 ambientOcclusion 0.8 contrast 1.04 vignette 0.2 }",
                 s.script("follow"), pos=(0, 2.1, 6.6), tag="MainCamera"),
        s.entity("Explorer", *walker, "  Collider3D { shape Capsule radius 0.27 height 1.3 offset (0 0.65 0) friction 0 }", "  CharacterController3D { }", s.script("walk"), pos=(0, 0.05, 3.4), rot=turn(UP, 180), tag="Player"),
        s.entity("Visitor", walker[0].replace("(1 1 1)", "(0.55 0.75 1)"), walker[1], s.script("visitor"), pos=(3.6, 0, 0)),
        s.entity("Surroundings", "  Environment3D { skyTop (0.05 0.05 0.07) skyHorizon (0.1 0.09 0.1) skyGround (0.03 0.03 0.03) clouds 0 ambientSky (0.36 0.33 0.3) ambientGround (0.2 0.17 0.15) ambientStrength 0.7 fogDensity 0 sunGlow 0 }"),
        s.entity("Bounced Light", f"  GlobalIllumination {{ size {vec(WIDE * 2, HIGH, NEAR - FAR)} spacing 1 intensity 1 }}", pos=(0, HIGH / 2, middle)),
        s.entity("Probe", f"  ReflectionProbe {{ size {vec(WIDE * 2, HIGH, NEAR - FAR)} }}", pos=(0, 2, -2)),
        *hall(), *works(),
        *mirror("Great Mirror", (0, 2.5, FAR + 0.12), (5.6, 3.6), 0, thick=0.2),
        *mirror("Clear Mirror", (-WIDE + 0.12, 2.35, 2), (2.6, 2.7), 90),
        *mirror("Copper Mirror", (-WIDE + 0.12, 2.35, -3), (2.6, 2.7), 90, ((0.98, 0.55, 0.34), 0.03, 1)),
        *mirror("Blue Mirror", (-WIDE + 0.12, 2.35, -8), (2.6, 2.7), 90, ((0.35, 0.55, 0.95), 0.03, 1)),
        *mirror("Satin Mirror", (-WIDE + 0.12, 2.35, -13), (2.6, 2.7), 90, ((0.94, 0.94, 0.94), 0.22, 1)),
        thing("Ball Stand", "Cylinder", (0, 0.3, -8.6), (0.9, 0.6, 0.9), ((0.1, 0.08, 0.07), 0.3), solid=True),
        thing("Ball Ring", "Cylinder", (0, 0.63, -8.6), (0.66, 0.08, 0.66), GOLD),
        thing("Gazing Ball", "Sphere", (0, 1.3, -8.6), (1.35, 1.35, 1.35), ((0.97, 0.97, 0.97), 0.01, 1)),
        s.entity("Mobile", s.script("spin", speed=24), pos=(0, 3.5, 1.5)),
        thing("Mobile Rod", "Cylinder", (0, 0.95, 0), (0.02, 1.9, 0.02), BRASS, parent="Mobile"),
        thing("Mobile Bar", "Cylinder", (0, 0, 0), (0.025, 2, 0.025), BRASS, rot=turn((0, 0, 1), 90), parent="Mobile"),
    ]
    for i, color in enumerate(((0.95, 0.25, 0.15), (0.98, 0.78, 0.15), (0.12, 0.55, 0.85), (0.2, 0.7, 0.4))):
        x, down = -1 + i * 2 / 3, 0.35 + 0.22 * math.sin(i * 2.2 + 1)
        things += [thing(f"Mobile Wire {i + 1}", "Cylinder", (x, -down / 2, 0), (0.012, down, 0.012), BRASS, parent="Mobile"), thing(f"Mobile Ball {i + 1}", "Sphere", (x, -down - 0.12, 0), (0.26,) * 3, (color, 0.2), parent="Mobile")]
    things += [
        s.entity("Compare", s.script("compare")),
        s.entity("Interface", "  UiCanvas { resolution (1280 720) order 0 }"),
        s.entity("Way", rect((26, 34), (700, 40), (0, 0), (0, 0.5)), words("1  Traced: all of the hall, as it is now", 22, "Left"), parent="Interface"),
        s.entity("Keys", rect((26, 62), (700, 30), (0, 0), (0, 0.5)), words("1, 2 and 3: other ways to make them     F: finer, and slower", 16, "Left", (1, 1, 1, 0.7)), parent="Interface"),
        s.entity("Hint", rect((0, -30), (1000, 40), (0.5, 1)), words("WASD: walk     Shift: run     Drag, or Q and E: look around", 18), parent="Interface"),
    ]
    s.scene(*things)
    for name, text in (("walk", WALK), ("follow", FOLLOW), ("compare", COMPARE.replace("view.PostProcessing3D", 'scene.find("Main Camera").PostProcessing3D')), ("visitor", VISITOR), ("spin", SPIN)):
        s.file(f"Scripts/{name}.lua", text)
    s.file("Textures/floor.png", png(256, 256, floor))
    s.file("Materials/floor.material", f"base_color = 1 1 1\nbase_color_texture = Textures/floor.png\nroughness = 0.09\ntiling = {WIDE} {NEAR - FAR >> 1}\n")
    s.file("Materials/lamp.material", "base_color = 1 0.9 0.75\nroughness = 1\nemissive = 1 0.8 0.55\nemissive_strength = 4\n")
    s.file("Materials/glow.material", "base_color = 1 0.8 0.3\nroughness = 0.4\nemissive = 1 0.7 0.2\nemissive_strength = 1.6\n")
    s.explorer()
    s.font()
    s.project()


if __name__ == "__main__":
    main()
