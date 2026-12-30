#!/usr/bin/env python3
"""Writes samples/Workbench (TODO 7.2, D-409): parcels ride belts to be pushed into the right bins. The belts are a package, with a component, a
panel, a tool and an Inspector section of its own, and the game takes mods: two are in the sample's Mods folder.

    gen_workbench.py
"""

import math

import gen_threshold as t
from gen_atrium import aim, look
from kit import Sample, num, rect, vec, words

s = Sample("Workbench")
PACKAGE = "Packages/workshop.belts"
BINS = [(-2.0, "Red", (0.9, 0.22, 0.16), "Cube"), (1.0, "Green", (0.2, 0.72, 0.3), "Cylinder"), (4.0, "Blue", (0.18, 0.45, 0.95), "Sphere")]
AMBER, INK, LIGHT = (1, 0.76, 0.32, 1), (0.09, 0.08, 0.1, 0.9), (0.27, 0.24, 0.28, 1)

# --- The package ---

BELT = """-- A belt, 2 long: what has a Rigidbody 3D and lies on it is carried along its right side (the X axis).
properties = {
    speed = range(1.6, 0, 6),
    forwards = true,
}

local slats, along = {}, 0

function on_start(self)
    for i = 1, 5 do slats[i] = self:find_child("Slat " .. i) end
end

-- For other scripts: scene.find("Belt"):script("belt").reverse()
function reverse()
    properties.forwards = not properties.forwards
end

function on_fixed_update(self, dt)
    local way = self.right
    local want = if properties.forwards then properties.speed else -properties.speed
    for _, it in physics.overlap_box_3d(self.position + vec(0, 0.65, 0), vec(2, 0.4, 0.9), self.rotation_3d) do
        if it:has("RigidBody3D") then
            local v = it.velocity
            it.velocity = v + way * (want - vector.dot(v, way)) * math.min(1, dt * 12) -- across it, and up, they stay free
        end
    end
end

function on_update(self, dt)
    along = (along + (if properties.forwards then properties.speed else -properties.speed) * dt) % 0.4
    for i, slat in slats do slat.local_position = vec(-1 + (i - 1) * 0.4 + along, 0.405, 0) end
end
"""

EXTENSION = """-- What the package adds to the editor (docs/EXTENSIONS.md): a panel, a tool, an Inspector section and a menu item.
local SCRIPT, PREFAB = "Packages/workshop.belts/Scripts/belt.lua", "Packages/workshop.belts/Prefabs/Belt.prefab"
local count, speed = 3, 1.6

local function belts()
    local out = {}
    for _, e in scene.find_all("Belt") do table.insert(out, e) end
    return out
end

local function reverse(list)
    for _, e in list do editor.set_property(e, SCRIPT, "forwards", not editor.property(e, SCRIPT, "forwards")) end
end

-- One after another, from the end of `last` or from `at`.
local function row(at, turn, many)
    local made = {}
    local a = math.rad(turn)
    for i = 1, many do
        local e = editor.create(PREFAB, at + vec(math.cos(a), 0, -math.sin(a)) * (i - 1) * 2)
        e.rotation_3d = vec(0, turn, 0)
        table.insert(made, e)
    end
    editor.select(made)
    return made
end

editor.panel { title = "Belts", icon = "rows", draw = function(ui)
    local all = belts()
    ui.heading(#all .. (if #all == 1 then " belt in this scene" else " belts in this scene"))
    local changed
    speed, changed = ui.number("Speed", speed, { min = 0, max = 6, step = 0.1, tip = "Of all of them, in units a second" })
    if changed then
        editor.step("Set the Belts' Speed", function()
            for _, e in all do editor.set_property(e, SCRIPT, "speed", speed) end
        end)
    end
    ui.row(2)
    if ui.button("Reverse all", { disabled = #all == 0 }) then
        editor.step("Reverse the Belts", function() reverse(all) end)
    end
    if ui.button("Select all", { disabled = #all == 0 }) then editor.select(all) end
    ui.separator()
    count = ui.number("How many", count, { min = 1, max = 12, step = 1 })
    if ui.button("Add a row", { icon = "rows", tip = "At the middle of the scene, along X" }) then
        editor.step("Add a Row of Belts", function() row(vec(0, 0, 0), 0, count) end)
    end
    ui.note("Or choose the Belt tool in the Scene view and click where each goes.")
end }

editor.inspector { title = "Belt", icon = "rows", script = SCRIPT, draw = function(ui, e)
    ui.row(2)
    if ui.button("Reverse") then editor.step("Reverse the Belt", function() reverse({ e }) end) end
    if ui.button("Add one after it") then
        editor.step("Add a Belt", function() row(e.position + e.right * 2, e.rotation_3d.y, 1) end)
    end
end }

editor.tool { name = "Belt", icon = "rows", help = "Click: a belt. With Alt: across",
    press = function(hit)
        if not hit then return end
        local p = hit.point
        row(vec(math.round(p.x), p.y, math.round(p.z)), if hit.alt then 90 else 0, 1)
    end,
    draw = function(view, hit)
        if not hit then return end
        local p = vec(math.round(hit.point.x), hit.point.y, math.round(hit.point.z))
        local along = if hit.alt then vec(0, 0, -1) else vec(1, 0, 0)
        view.line(p - along, p + along, "accent")
        view.circle(p + along, 0.15, "accent")
    end }

editor.menu { path = "Tools/Belts/Reverse Selected", run = function()
    local chosen = {}
    for _, e in editor.selection() do
        if e.tag == "Belt" then table.insert(chosen, e) end
    end
    reverse(chosen)
end, enabled = function() return #editor.selection() > 0 end }
"""

# --- The game ---

GAME = """-- Parcels come along the belt. Push each into the bin of its color and shape: 1, 2 and 3, or a click on a pusher.
-- Mods add kinds of parcel: scene.find("Game"):script("game").add_kind({ prefab = "...", bin = 1, points = 2 }). Without a bin, any will do.
properties = { parcels = 24, first_wait = 2.6, last_wait = 1.5 }

local BINS = { %(bins)s }
local kinds, there, pushers, ready = {}, {}, {}, {}
local score, sorted, sent, wait, playing, dice = 0, 0, 0, 0, false, 7

function add_kind(kind)
    table.insert(kinds, kind)
end

function result() -- for mods and tests
    return { score = score, sorted = sorted, sent = sent, kinds = #kinds, playing = playing }
end

local function roll(most) -- the same parcels in every game
    dice = (dice * 1103515245 + 12345) %% 2147483648
    return dice // 65536 %% most + 1
end

local function show()
    ui.set_text("Score", score .. (if score == 1 then " point" else " points"))
    ui.set_text("Left", (properties.parcels - sent) .. " to come")
end

local function begin()
    for _, p in there do p.it:destroy() end
    there, score, sorted, sent, wait, playing, dice = {}, 0, 0, 0, 0.5, true, 7
    ui.hide("End")
    show()
end

local function push(i)
    if not playing or ready[i] > 0 then return end
    ready[i] = 0.45
    local x, plate = BINS[i], pushers[i]
    tween.stop_all(plate)
    plate.position = vec(x, 0.72, 0.85)
    tween.to(plate, "position.z", -0.25, 0.12, { ease = "out", on_done = function() tween.to(plate, "position.z", 0.85, 0.28, { ease = "in_out" }) end })
    audio.play("Sounds/push.wav", 0.5)
    for _, p in there do
        local at = p.it.position
        if not p.pushed and math.abs(at.x - x) < 0.75 and math.abs(at.z) < 0.6 then
            p.pushed = true
            p.it.velocity = vec((x - at.x) * 1.6, 2.4, -3.6)
        end
    end
end

function on_start(self)
    for i = 1, #BINS do pushers[i], ready[i] = scene.find("Pusher " .. i), 0 end
    for _, kind in json.decode(assets.read_text("Data/parcels.json")) do add_kind(kind) end
    begin()
end

function again(self) begin() end

local function counted(p, i)
    p.counted = true
    local good = i and (not p.kind.bin or p.kind.bin == i)
    if good then
        score += p.kind.points or 1
        sorted += 1
        local lamp = scene.find("Bin Lamp " .. i)
        lamp.Light.intensity = 14
        tween.to(lamp, "Light.intensity", 1.5, 0.7)
    end
    audio.play(if good then "Sounds/good.wav" else "Sounds/bad.wav", 0.5)
    ui.set_text("Say", if good then "" elseif i then "The wrong bin" else "Missed one")
    p.it:destroy(1.2)
    show()
end

function on_update(self, dt)
    for i = 1, #BINS do
        ready[i] -= dt
        if input.pressed(tostring(i)) then push(i) end
    end
    if input.mouse_pressed("left") and not scene.find("Mods").active then
        local ray = camera.screen_ray(input.mouse_position())
        local hit = physics.raycast_3d(ray.origin, ray.origin + ray.direction * 60, nil, nil, true)
        for i, plate in pushers do
            if hit and hit.entity == plate then push(i) end
        end
    end
    if not playing then return end
    wait -= dt
    if wait <= 0 and sent < properties.parcels then
        wait = properties.first_wait + (properties.last_wait - properties.first_wait) * sent / properties.parcels
        sent += 1
        local kind = kinds[roll(#kinds)]
        table.insert(there, { it = scene.instantiate(kind.prefab, vec(-6.4, 1.9, 0)), kind = kind })
        show()
    end
    local waiting = {}
    for _, p in there do
        local at = p.it.position
        if at.z < -1.25 and p.pushed then
            local best = nil
            for i, x in BINS do
                if math.abs(at.x - x) < 1.1 then best = i end
            end
            counted(p, best)
        elseif at.x > 7.2 or at.y < -1 then
            counted(p, nil)
        end
        if not p.counted then table.insert(waiting, p) end
    end
    there = waiting
    if sent == properties.parcels and #there == 0 then
        playing = false
        ui.show("End")
        ui.set_text("End Text", sorted .. " of " .. sent .. " parcels in the right bin, " .. score .. " points")
    end
end
"""

MENU = """-- The Mods page: which there are, and which are used from the next start (docs/MODS.md).
local ROWS = 4

local function show()
    local many = mods.count()
    for i = 1, ROWS do
        local id = mods.id(i)
        ui.show("Mod " .. i, id ~= "")
        if id ~= "" then
            ui.set_text("Mod Name " .. i, mods.name(id) .. "  " .. mods.version(id))
            local state = if mods.enabled(id) then "On" else "Off"
            if mods.enabled(id) ~= mods.used(id) then state ..= if mods.problem(id) ~= "" then ": can't be used" else ", from the next start" end
            ui.set_text("Mod State " .. i, state)
        end
    end
    ui.set_text("Mods Text", if many > 0 then "Choose one to switch it on or off." elseif mods.folder() ~= "" then "None yet. They go in the folder below." else "This run of the game takes no mods.")
    ui.set_text("Mods Folder", mods.folder())
end

function open_mods(self)
    ui.show("Mods")
    show()
end

function close_mods(self) ui.hide("Mods") end

function switch(self, sender)
    local id = mods.id(tonumber(string.match(sender.name, "%d+")))
    mods.set_enabled(id, not mods.enabled(id))
    show()
end
"""

# --- The mods ---

GOLD = """-- One more kind of parcel. Any bin takes it, for five points.
function on_start(self)
    scene.find("Game"):script("game").add_kind({ name = "Gold", prefab = "Mods/workshop.gold/Prefabs/Gold.prefab", points = 5 })
end
"""

NIGHT = """-- The lights are out, but for those of the bench. (Its walls are darker too: see Replace/Materials.)
function on_start(self)
    scene.find("Sun").Light.intensity = 0.12
    scene.find("Sky").Environment3D.ambientStrength = 0.12
    for i = 1, 3 do scene.find("Bin Lamp " .. i).Light.range = 6 end
end
"""


def mesh(kind, material, **more) -> str:
    look_ = f"materialAsset {asset(material)}" if isinstance(material, str) else f"material {{ baseColor {vec(*material[:3])} roughness {num(material[3])} metallic {num(material[4])} }}"
    return f"  MeshRenderer {{ mesh {kind} {look_}{''.join(f' {k} {v}' for k, v in more.items())} }}"


def asset(path: str) -> str:
    """A file of the game by its name in Materials, or of a package or a mod by its whole path."""
    return s.asset(path if "/" in path else f"Materials/{path}.material")


def inside(path: str, data) -> None:
    """A file of the package's Assets."""
    s.write(f"{PACKAGE}/Assets/{path}", data)
    s.write(f"{PACKAGE}/Assets/{path}.meta", f"ayana-meta 1\nguid {s.guid('asset', f'{PACKAGE}/{path}')}\n")


def prefab(name: str, *things: str) -> str:
    return f'# Ayana scene (docs/DECISIONS.md D-034)\nayana-scene 2\nname "{name}"\n\n' + "\n\n".join(things) + "\n"


def material(color, roughness=0.6, metallic=0.0, glow=None, much=1.0) -> str:
    return f"base_color = {' '.join(map(num, color))}\nroughness = {num(roughness)}\nmetallic = {num(metallic)}\n" + (f"emissive = {' '.join(map(num, glow))}\nemissive_strength = {num(much)}\n" if glow else "")


def belt_script() -> str:
    return f'  Scripts {{ entries [ {{ id {s.guid("script", "belt")} language Lua path "{PACKAGE}/Scripts/belt.lua" className "" enabled true properties [ ] }} ] }}'


def belt(name: str, pos=(0, 0, 0), parts=None) -> list:
    rubber, metal = f"{PACKAGE}/Materials/rubber.material", f"{PACKAGE}/Materials/frame.material"
    out = [s.entity(name, "  Collider3D { shape Box size (2 0.4 1) offset (0 0.2 0) friction 0.05 }", belt_script(), pos=pos, tag="Belt"),
           ]
    for part, *rest in ([("Bed", mesh("Cube", rubber), (0, 0.2, 0), (2, 0.38, 0.9))]
                        + [(f"Rail {k}", mesh("Cube", metal), (0, 0.2, z), (2, 0.44, 0.06)) for k, z in ((1, -0.48), (2, 0.48))]
                        + [(f"Slat {i + 1}", mesh("Cube", metal), (-1 + i * 0.4, 0.405, 0), (0.05, 0.015, 0.86)) for i in range(5)]):
        what, at, size = rest
        # Children are named as in the prefab: the script looks for them by name. Their ids come from the belt's name too.
        text = s.entity(f"{name}/{part}", what, pos=at, scale=size, parent=name)
        out.append(text.replace(f'name "{name}/{part}"', f'name "{part}"'))
    return out


def parcel(name: str, shape: str, look_: str) -> str:
    size = (0.52, 0.52, 0.52)
    return prefab(name, s.entity(name, mesh(shape, look_), "  RigidBody3D { mass 1 }", "  Collider3D { shape Box size (1 1 1) friction 0.3 }", scale=size, tag="Parcel"))


def interface():
    whole = "  UiRect { anchorMin (0 0) anchorMax (1 1) pivot (0.5 0.5) position (0 0) size (0 0) }"
    top, end = (0.5, 0), (0.5, 1)

    def image(color) -> str:
        return f"  UiImage {{ color {vec(*color)} }}"

    def button(name, text, where, parent, target, function, active=True):
        yield s.entity(name, where, image(LIGHT), f'  UiButton {{ hoverColor (1.4 1.4 1.4 1) focusedColor (1.4 1.4 1.4 1) onClick {{ target {s.guid(target)} method "{function}" }} }}', parent=parent, active=active)
        if text:
            yield s.entity(f"{name} Label", whole, words(text, 18), parent=name)
    yield s.entity("Interface", "  UiCanvas { resolution (1280 720) order 0 }", s.script("menu"))
    yield s.entity("Score", rect((0, 20), (400, 44), top, top), words("", 32, "Center", AMBER), parent="Interface")
    yield s.entity("Left", rect((0, 62), (400, 26), top, top), words("", 16), parent="Interface")
    yield s.entity("Say", rect((0, 96), (600, 32), top, top), words("", 20), parent="Interface")
    yield s.entity("Keys", rect((0, -18), (800, 28), end, end), words("1, 2, 3, or a click on a pusher: into the bin of the same color and shape", 15, "Center", (1, 1, 1, 0.75)), parent="Interface")
    yield from button("Mods Button", "Mods", rect((-20, 20), (110, 40), (1, 0), (1, 0)), "Interface", "Interface", "open_mods")
    yield s.entity("End", rect((0, -40), (520, 190)), image(INK), parent="Interface", active=False)
    yield s.entity("End Title", rect((0, 20), (480, 40), top, top), words("The last parcel", 28, "Center", AMBER), parent="End")
    yield s.entity("End Text", rect((0, 66), (480, 30), top, top), words("", 17), parent="End")
    yield from button("Again", "Play again", rect((0, -22), (260, 46), end, end), "End", "Game", "again")
    yield s.entity("Mods", rect((0, 0), (620, 430)), image(INK), parent="Interface", active=False)
    yield s.entity("Mods Title", rect((0, 20), (580, 40), top, top), words("Mods", 28, "Center", AMBER), parent="Mods")
    yield s.entity("Mods Text", rect((0, 62), (580, 28), top, top), words("", 16), parent="Mods")
    for i in range(4):
        yield from button(f"Mod {i + 1}", "", rect((0, 104 + i * 52), (560, 44), top, top), "Mods", "Interface", "switch", active=False)
        for part, align, pos, a in (("Name", "Left", 16, 0), ("State", "Right", -16, 1)):
            yield s.entity(f"Mod {part} {i + 1}", rect((pos, 0), (300, 30), (a, 0.5), (a, 0.5)), words("", 16, align), parent=f"Mod {i + 1}")
    yield s.entity("Mods Folder", rect((0, -72), (580, 24), end, end), words("", 11, "Center", (1, 1, 1, 0.6)), parent="Mods")
    yield from button("Mods Close", "Back", rect((0, -20), (260, 44), end, end), "Mods", "Interface", "close_mods")


def scene():
    yield s.entity("Main Camera", "  CameraComponent { mode Perspective fovYDegrees 46 farPlane 80 bloomStrength 0.25 }", pos=(0, 6.2, 9.9), rot=look(0, -28))
    yield s.entity("Sun", "  Light { color (1 0.93 0.82) intensity 1.5 shadowDistance 30 }", rot=aim((0.45, -1, -0.5)))
    yield s.entity("Sky", "  Environment3D { skyTop (0.4 0.45 0.55) skyHorizon (0.75 0.72 0.7) skyGround (0.35 0.3 0.28) ambientSky (0.62 0.64 0.7) ambientGround (0.4 0.34 0.3) ambientStrength 0.42 }")
    yield s.entity("Post Processing", "  PostProcessing3D { ambientOcclusion 0.8 contrast 1.05 saturation 1.05 vignette 0.2 }")
    yield s.entity("Game", s.script("game", parcels=24, first_wait=2.6, last_wait=1.5))
    # The bench and the wall behind it.
    yield s.entity("Bench", mesh("Cube", "bench"), "  Collider3D { shape Box size (1 1 1) friction 0.8 }", pos=(0, -0.2, -0.6), scale=(19, 0.4, 6.4))
    yield s.entity("Wall", mesh("Cube", "wall"), pos=(0, 3, -4.6), scale=(30, 14, 0.4))
    yield s.entity("Bench Front", mesh("Cube", "drawer"), pos=(0, -3.4, -0.8), scale=(18.4, 6, 6))
    for i in range(6):
        x, y = -6 + i % 3 * 6, -1.35 - i // 3 * 1.7
        yield s.entity(f"Drawer {i + 1}", mesh("Cube", "bench"), pos=(x, y, 2.25), scale=(5.6, 1.5, 0.12))
        yield s.entity(f"Handle {i + 1}", mesh("Cube", "metal"), pos=(x, y + 0.2, 2.36), scale=(1.2, 0.12, 0.14))
    for i, x in enumerate((-6, -2, 2, 6)):
        yield s.entity(f"Shelf Post {i + 1}", mesh("Cube", "bench"), pos=(x, 1.6, -4.2), scale=(0.2, 3.2, 0.2))
    yield s.entity("Shelf", mesh("Cube", "bench"), pos=(0, 2.4, -3.9), scale=(13, 0.14, 1))
    for i, (x, w, h, c) in enumerate(((-5.2, 0.9, 0.7, "red"), (-4, 0.6, 0.9, "cardboard"), (-0.9, 1.1, 0.6, "cardboard"), (0.5, 0.6, 0.6, "green"), (3.2, 0.8, 0.8, "cardboard"), (4.6, 0.7, 0.5, "blue"))):
        yield s.entity(f"Box {i + 1}", mesh("Cube", c), pos=(x, 2.47 + h / 2, -3.9), scale=(w, h, 0.7))
    # The belts: the package's prefab, seven of them.
    for i in range(7):
        yield from belt(f"Belt {i + 1}", pos=(-6 + i * 2, 0, 0))
    yield s.entity("Hopper", mesh("Cube", "metal"), pos=(-6.4, 2.7, -0.75), scale=(1.1, 1.3, 0.12))
    for k, x in ((1, -7), (2, -5.8)):
        yield s.entity(f"Hopper Side {k}", mesh("Cube", "metal"), pos=(x, 2.7, 0), scale=(0.12, 1.3, 1.6))
    # Pushers in front, bins behind.
    for i, (x, name, color, shape) in enumerate(BINS, 1):
        low = name.lower()
        yield s.entity(f"Pusher {i}", mesh("Cube", low), "  Collider3D { shape Box size (1 1 1) sensor true }", pos=(x, 0.72, 0.85), scale=(1.2, 0.5, 0.14))
        yield s.entity(f"Pusher Base {i}", mesh("Cube", "metal"), pos=(x, 0.25, 1.35), scale=(0.5, 0.5, 0.7))
        for part, at, size in (("Floor", (x, 0.05, -2.2), (1.8, 0.1, 1.6)), ("Back", (x, 0.5, -3), (1.8, 1, 0.1)), ("Front", (x, 0.16, -1.4), (1.8, 0.32, 0.1)),
                               ("Left", (x - 0.9, 0.4, -2.2), (0.1, 0.8, 1.7)), ("Right", (x + 0.9, 0.4, -2.2), (0.1, 0.8, 1.7))):
            yield s.entity(f"Bin {part} {i}", mesh("Cube", low if part != "Floor" else "metal"), "  Collider3D { shape Box size (1 1 1) friction 0.8 }", pos=at, scale=size)
        yield s.entity(f"Bin Sign {i}", mesh(shape, low), pos=(x, 1.42, -3.1), scale=(0.5, 0.5, 0.5))
        yield s.entity(f"Bin Lamp {i}", f"  Light {{ kind Point color {vec(*color)} intensity 1.5 range 3.5 shadows false }}", pos=(x, 1.5, -2.2))
    yield from interface()


def tone(them, seconds, each, volume=0.5) -> bytes:
    out = []
    for i in range(int(t.RATE * seconds)):
        now, v = i / t.RATE, 0.0
        for k, f in enumerate(them):
            at = now - k * each
            if at > 0:
                v += min(1, at * 300) * max(0, 1 - at / (seconds - k * each)) ** 3 * math.sin(6.2831853 * f * at)
        out.append(v * volume)
    return t.wav(out)


def package() -> None:
    s.write(f"{PACKAGE}/package.ayana", "id = workshop.belts\nname = Belts\nversion = 1.0\ndescription = Belts that carry whatever lies on them, and a panel, a tool and an Inspector section to lay them with\n"
            "author = Ayana\nlicense = MIT\n")
    s.write(f"{PACKAGE}/Editor/belts.lua", EXTENSION)
    inside("Scripts/belt.lua", BELT)
    inside("Materials/rubber.material", material((0.07, 0.07, 0.08), 0.9))
    inside("Materials/frame.material", material((0.5, 0.52, 0.55), 0.4, 0.7))
    inside("Prefabs/Belt.prefab", prefab("Belt", *belt("Belt")))


def mods() -> None:
    gold = "Mods/workshop.gold"
    s.write(f"{gold}/package.ayana", "id = workshop.gold\nname = Gold Parcels\nversion = 1.0\ndescription = Any bin takes a gold parcel, for five points\nauthor = Ayana\n")
    s.write(f"{gold}/Assets/Scripts/main.lua", GOLD)
    s.write(f"{gold}/Assets/Materials/gold.material", material((1, 0.72, 0.2), 0.25, 1, (1, 0.6, 0.1), 0.35))
    s.write(f"{gold}/Assets/Prefabs/Gold.prefab", parcel("Gold", "Cube", "GOLD").replace(asset("GOLD"), f'"{gold}/Materials/gold.material"'))
    night = "Mods/workshop.night"
    s.write(f"{night}/package.ayana", "id = workshop.night\nname = Night Shift\nversion = 1.0\ndescription = The same bench, after dark\nauthor = Ayana\n")
    s.write(f"{night}/Assets/Scripts/main.lua", NIGHT)
    s.write(f"{night}/Replace/Materials/wall.material", material((0.09, 0.11, 0.2), 0.95))


def main() -> None:
    package()
    mods()
    for name, color in (("bench", (0.42, 0.25, 0.13)), ("drawer", (0.2, 0.13, 0.09)), ("wall", (0.36, 0.45, 0.46)), ("cardboard", (0.66, 0.5, 0.33))):
        s.file(f"Materials/{name}.material", material(color, 0.85))
    s.file("Materials/metal.material", material((0.42, 0.44, 0.48), 0.45, 0.8))
    kinds = []
    for i, (_, name, color, shape) in enumerate(BINS, 1):
        s.file(f"Materials/{name.lower()}.material", material(color, 0.5))
        s.file(f"Prefabs/{name}.prefab", parcel(name, shape, name.lower()))
        kinds.append(f'  {{ "name": "{name}", "prefab": "Prefabs/{name}.prefab", "bin": {i}, "points": 1 }}')
    s.file("Data/parcels.json", "[\n" + ",\n".join(kinds) + "\n]\n")
    s.file("Scripts/game.lua", GAME % {"bins": ", ".join(num(x) for x, *_ in BINS)})
    s.file("Scripts/menu.lua", MENU)
    s.file("Sounds/push.wav", tone((95, 70), 0.18, 0.03, 0.8))
    s.file("Sounds/good.wav", tone((523.25, 783.99), 0.45, 0.07))
    s.file("Sounds/bad.wav", tone((185, 138.6), 0.5, 0.12))
    s.font()
    s.scene(*scene())
    s.project("mods = on\n")


if __name__ == "__main__":
    main()
