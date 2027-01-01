#!/usr/bin/env python3
"""Writes samples/NightWatch (TODO 7.3 d, D-413): an explorer takes three star maps from a walled observatory, past guards that see, hear and search.

    gen_nightwatch.py

The explorer's model isn't written by it: it's the one tools/samples/make_explorer.py made, as in Dust Relay.
"""

import math

import gen_highland as h
import gen_threshold as t
from gen_atrium import SIZE, aim, heights_to_normals, look
from gen_atrium import png as whole_png
from gen_dustrelay import notes
from gen_highland import step, tiled
from kit import Sample, num, rect, turn, vec, words

s = Sample("NightWatch")
GOLD, INK, LIGHT, PALE = (1, 0.8, 0.42, 1), (0.05, 0.06, 0.1, 0.88), (0.17, 0.2, 0.3, 1), (0.72, 0.8, 1, 0.9)
UP = (0, 1, 0)
START = (0, 0, 17.4)
MAPS = [(15.5, -15.5), (-15.5, -14), (0, 0)]
LAMPS = [(0, 13), (-13, 6), (13, 3.5), (9.5, -12), (-9, -14.5), (0, 2.6)]
ROUTES = {"North Round": [(-15, -10.6), (-5, -10.6), (5, -10.6), (16, -10.6), (12, -16.6), (-10, -16.6)],
          "Yard Round": [(-8, 9.5), (8, 9.5), (8, 0), (8, -7.4), (-8, -7.4), (-8, 0)],
          "East Round": [(16, 12), (16, -6), (11.5, -6), (11.5, 12)]}

# --- What the guards do ---

GUARD_TREE = """# What each guard of the observatory does. The higher steps come first: whoever sees someone leaves their round.
value round = none   # the points it goes around: guard.lua sets it
value help = none    # where another guard called from

choose
    sees  # Chase
        always
            cooldown 6
                do call
        walk_to target speed=4.6 near=1.25
        do catch wait=true
    knows  # Where did they go?
        walk_to target speed=4 near=0.8
        look_around 80 seconds=3
        forget
    clue  # What was that?
        look_at clue turn=220
        wait 0.7
        walk_to clue speed=2.4 near=0.8
        look_around 70 seconds=3.5
        forget
    if help  # Coming!
        walk_to help speed=3.8 near=1.5
        look_around 80 seconds=3
        set help none
    sequence  # On its round
        patrol round speed=1.7
        chance 40
        look_around 50 seconds=2.6
"""

GUARD = """-- A guard. What it does is in Guard.behavior; here's what only this game knows: calling the others, catching, and how it looks.
-- The Senses and the Behavior Tree are on this object, which faces where it goes. The model looks the other way, so it's on a child.
local model, lantern, round, before, going = nil, nil, nil, nil, 0
local CALM, UNSURE, SURE = vec(1, 0.78, 0.45), vec(1, 0.55, 0.12), vec(1, 0.16, 0.1)

function on_start(self)
    model, lantern, before = self:find_child(self.name .. " Model"), self:find_child(self.name .. " Lantern"), self.position
    round = scene.find((self.name:gsub("Guard", "Round")))
    ai.set(self, "round", round)
end

-- Back to its round, as if nothing had been.
function home(self)
    senses.forget(self)
    ai.restart(self)
    ai.set(self, "round", round)
    self.position = scene.find(round.name .. " 1").position
    before = self.position
end

-- "do call": those near enough come to help.
function call(self)
    audio.play("Sounds/call.wav", 0.5)
    for _, other in scene.find_all("Guard") do
        if other ~= self and vector.magnitude(other.position - self.position) < 17 then ai.set(other, "help", senses.place(self)) end
    end
end

-- "do catch wait=true": it goes on once the thief is back at the gate.
function catch(self)
    events.emit("caught", self)
    timer.after(1.2, function() ai.finish(self) end)
end

function on_update(self, dt)
    if dt == 0 then return end
    local moved = self.position - before
    before = self.position
    going += (math.sqrt(moved.x ^ 2 + moved.z ^ 2) / dt - going) * math.min(1, dt * 10)
    local clip = if going > 3 then "Run" elseif going > 0.3 then "Walk" else "Idle"
    if model.Animator3D.clip ~= clip then model:play_clip(clip, 0.2) end
    -- Its lantern says how sure it is.
    local want = if senses.target(self) then SURE elseif senses.how(self) ~= "" then UNSURE else CALM
    local now = lantern.Light.color
    lantern.Light.color = now + (want - now) * math.min(1, dt * 8)
end
"""

THIEF = """-- The explorer. How loud their steps are and how well they're seen depends on how they go and on the light they're in.
properties = { walk = 2.7, run = 5.2, crouch = 1.5 }

local model, view, body, crouched, step, seen = nil, nil, nil, false, 0, 1
local going, spot = 0, nil

function on_start(self)
    model, view, body, spot = self:find_child("Look"), scene.find("Main Camera"), self.CharacterController3D, self.position
end

function on_fixed_update(self, dt)
    local want = if scene.find("Game"):script("game").playing() then input.action_vector("move") else vec(0, 0, 0)
    local a = math.rad(view.rotation_3d.y)
    local ahead = vec(-math.sin(a), 0, -math.cos(a))
    local move = vec(-ahead.z * want.x + ahead.x * want.y, 0, ahead.x * want.x + ahead.z * want.y)
    local speed = if crouched then properties.crouch elseif input.action_down("run") then properties.run else properties.walk
    self.velocity = vec(move.x * speed, self.velocity.y, move.z * speed)
    if vector.magnitude(move) > 0.1 then
        local facing = self.forward
        facing += (vector.normalize(move) + vec(facing.z, 0, -facing.x) * 0.02 - facing) * math.min(1, dt * 11)
        self:look_at(self.position + vec(facing.x, 0, facing.z))
    end
end

function on_update(self, dt)
    if dt == 0 then return end
    local game = scene.find("Game"):script("game")
    if not game.playing() then return end
    if input.action_pressed("crouch") then crouched = not crouched end
    local moved = self.position - spot
    spot = self.position
    going += (math.min(8, math.sqrt(moved.x ^ 2 + moved.z ^ 2) / dt) - going) * math.min(1, dt * 12)

    -- Steps: running is heard from far away, crouching isn't heard at all.
    step += dt * going
    if step > 1.5 then
        step = 0
        if not crouched then senses.noise(self.position, if going > 4 then 10 else 2.6, self) end
    end
    -- Low, and out of the light, one's hard to see. Behind something as high as one's middle, one isn't seen.
    local light = math.clamp(lighting.at(self.position + vec(0, 1, 0)) * 2.2, 0, 1)
    seen += ((0.4 + 0.6 * light) * (if crouched then 0.65 else 1) - seen) * math.min(1, dt * 6)
    self.Noticeable.visibility = seen
    self.Noticeable.middle = vec(0, if crouched then 0.7 else 1.25, 0)

    local clip = if crouched then (if going > 0.3 then "Crouch Walk" else "Crouch Idle")
        elseif going > 4 then "Run" elseif going > 0.3 then "Walk" else "Idle"
    if model.Animator3D.clip ~= clip then model:play_clip(clip, 0.18) end
    if input.action_pressed("throw") then game.throw() end
end

function visible() return seen end
"""

GAME = """-- The rules: three maps, then out by the gate. A guard who catches you brings you back to it.
local taken, caught, time, pebbles, on, over = 0, 0, 0, 5, false, false
local me, gate, hint = nil, nil, ""
local START = vec(%(start)s)

function playing() return on end

local function menu(open)
    on = not open and not over
    input.set_cursor_locked(on)
end

local function say(text)
    hint = text
    timer.after(4, function() if hint == text then hint = "" end end)
end

function on_start(self)
    me, gate = scene.find("Explorer"), scene.find("Gate")
    ui.show("Menu", true)
    ui.show("Play", false)
    menu(true)
    events.on("caught", function()
        if not on then return end
        on = false
        caught += 1
        audio.play("Sounds/caught.wav", 0.7)
        screen.fade(1, 0.5)
        timer.after(1, function()
            me.position, me.velocity = START, vec(0, 0, 0)
            for _, guard in scene.find_all("Guard") do
                guard:script("guard").home(guard)
            end
            screen.fade(0, 0.6)
            on = true
            say("Back at the gate. The maps are still yours")
        end)
    end)
end

function start(self) -- the menu's button
    ui.show("Menu", false)
    ui.show("Play", true)
    menu(false)
    say("Three star maps are in there. Don't be seen")
end

function resume(self)
    ui.show("Pause", false)
    menu(false)
    game.resume()
end

function again(self)
    game.resume()
    game.restart()
end

-- A pebble lands where you look, and whoever hears it goes to see.
function throw()
    if pebbles == 0 then return say("No pebbles left") end
    pebbles -= 1
    local view = scene.find("Main Camera")
    local from = me.position + vec(0, 1.4, 0)
    local ahead = vector.normalize(vec(view.forward.x, 0, view.forward.z))
    local to = from + ahead * 11
    local hit = physics.cast_sphere(from, to, 0.1, me)
    if hit then to = from + (to - from) * math.max(hit.fraction - 0.03, 0) end
    local stone = scene.find("Pebble")
    stone.active = true
    stone.position = from
    local seconds = 0.15 + vector.magnitude(to - from) / 16
    tween.to(stone, "position", vec(to.x, 0.08, to.z), seconds, { ease = "in" })
    timer.after(seconds, function()
        senses.noise(vec(to.x, 0.2, to.z), 13)
        audio.play("Sounds/pebble.wav", 0.6)
    end)
end

local function flat(a, b) return math.sqrt((a.x - b.x) ^ 2 + (a.z - b.z) ^ 2) end

function on_update(self, dt)
    if input.pressed("escape") and on then
        ui.show("Pause", true)
        menu(true)
        game.pause()
    end
    if not on then return end
    time += dt
    local near = nil
    for _, map in scene.find_all("Map") do
        if flat(map.position, me.position) < 1.7 then near = map end
    end
    if near and input.action_pressed("use") then
        near:destroy()
        taken += 1
        audio.play("Sounds/take.wav", 0.6)
        say(if taken == 3 then "That's all of them. Out, by the gate" else "A star map. " .. 3 - taken .. " to go")
    end
    local out = flat(me.position, vec(0, 0, 19)) < 1.8
    if taken == 3 and out and input.action_pressed("use") then
        over, on = true, false
        input.set_cursor_locked(false)
        audio.play("Sounds/won.wav", 0.7)
        ui.show("End", true)
        ui.set_text("End Text", string.format("%%d:%%02d, and caught %%s", time // 60, time %% 60,
            if caught == 0 then "never" elseif caught == 1 then "once" else caught .. " times"))
    end

    local sure, hunted = 0, false
    for _, guard in scene.find_all("Guard") do
        sure = math.max(sure, senses.sure(guard, me))
        hunted = hunted or senses.target(guard) ~= nil
    end
    ui.set_text("Maps", taken .. " of 3 maps")
    ui.set_text("Pebbles", pebbles .. " pebbles")
    ui.set_value("Seen", me:script("explorer").visible())
    ui.set_value("Sure", sure)
    ui.set_text("Alarm", if hunted then "They're after you" elseif sure > 0.05 then "Someone sees something" else "")
    ui.set_text("Hint", if near and near.exists then "E: take the map"
        elseif out and taken == 3 then "E: leave" elseif hint ~= "" then hint else "")
end

function result() return { taken = taken, caught = caught, pebbles = pebbles, playing = on, over = over } end
"""

FOLLOW = """-- Follows the explorer. The mouse or the right stick looks around.
properties = { distance = 5.6, height = 1.5, speed = 0.12 }

local who, rules, turn, tilt = nil, nil, 0, -22

function on_start(self)
    who, rules = scene.find("Explorer"), scene.find("Game")
end

function on_late_update(self, dt)
    if not rules:script("game").playing() and scene.find("Menu").active then -- over the roofs, slowly
        local a = math.rad(time() * 4)
        self.position = vec(math.sin(a) * 25, 17, math.cos(a) * 25)
        self:look_at(vec(0, 0, 0))
        return
    end
    if input.cursor_locked() then
        local m = input.mouse_delta()
        turn -= m.x * properties.speed
        tilt -= m.y * properties.speed
    end
    local pad = input.pad_stick("right")
    turn -= pad.x * 130 * dt
    tilt = math.clamp(tilt + pad.y * 90 * dt, -70, 25)
    local a, b = math.rad(turn), math.rad(tilt)
    local ahead = vec(-math.sin(a) * math.cos(b), math.sin(b), -math.cos(a) * math.cos(b))
    local eye = who.position + vec(0, properties.height, 0)
    local to = eye - ahead * properties.distance
    local hit = physics.cast_sphere(eye, to, 0.25, who)
    if hit then to = eye + (to - eye) * math.max(hit.fraction - 0.02, 0.12) end
    self.position = vec(to.x, math.max(to.y, 0.3), to.z)
    self.rotation_3d = vec(tilt, turn, 0)
end
"""


# --- The scene ---

def mesh(kind, material, **more) -> str:
    return f"  MeshRenderer {{ mesh {kind} materialAsset {s.asset(f'Materials/{material}.material')}{''.join(f' {k} {v}' for k, v in more.items())} }}"


def body(look_=(1, 1, 1)) -> str:
    return f"  MeshRenderer {{ model {s.asset('Models/Explorer.glb')} material {{ baseColor {vec(*look_)} }} }}\n  Animator3D {{ clip \"Idle\" startAnywhere true }}"


def block(name, at, size, material, y=None):
    """A wall or a crate that stands still: one can't walk or see through it."""
    x, z = at
    return s.entity(name, mesh("Cube", material), "  Collider3D { }", pos=(x, size[1] / 2 if y is None else y, z), scale=size)


def walls():
    """Name, middle, size (along x, high, along z)."""
    yield "Wall North", (0, -20), (41, 3.4, 1), "stone"
    yield "Wall West", (-20, 0), (1, 3.4, 41), "stone"
    yield "Wall East", (20, 0), (1, 3.4, 41), "stone"
    yield "Wall South 1", (-11.25, 20), (17.5, 3.4, 1), "stone"
    yield "Wall South 2", (11.25, 20), (17.5, 3.4, 1), "stone"
    # The observatory in the middle, with a door at the west and one at the east.
    yield "House North", (0, -4.5), (10, 3.2, 0.5), "house"
    yield "House South", (0, 4.5), (10, 3.2, 0.5), "house"
    for side, x in (("West", -4.75), ("East", 4.75)):
        yield f"House {side} 1", (x, -2.9), (0.5, 3.2, 2.7), "house"
        yield f"House {side} 2", (x, 2.9), (0.5, 3.2, 2.7), "house"
    yield "Screen", (0, 15), (6.4, 2.6, 0.6), "stone"  # who starts at the gate is not seen from the yard
    # Walls that make corners.
    yield "Inner Wall 1", (-14.2, -8.4), (10.6, 2.6, 0.6), "stone"
    yield "Inner Wall 2", (14.4, -8.4), (3.2, 2.6, 0.6), "stone"
    yield "Inner Wall 3", (13.7, 7), (0.6, 2.6, 5), "stone"
    yield "Inner Wall 4", (-12.4, 12.6), (0.6, 2.6, 6.4), "stone"


def stone_for(size, kind) -> str:
    """The stones are as large on a long wall as on a short one: each length has a material of its own."""
    return f"{kind}_{round(max(size[0], size[2]))}"


def hedges():
    """Low enough to look over, high enough to hide behind when crouching."""
    return [((-5, 12.2), (5.6, 1.1, 0.9)), ((5, 12.2), (5.6, 1.1, 0.9)), ((-10.2, 3.5), (0.9, 1.1, 6)), ((10.2, 6.5), (0.9, 1.1, 4.4)), ((-15, -2), (5, 1.1, 0.9)), ((-6.2, -12.8), (6, 1.1, 0.9)),
            ((3.5, -13.4), (5, 1.1, 0.9)), ((13.2, -13.2), (0.9, 1.1, 3.6)), ((-16.4, 4.6), (0.9, 1.1, 5)), ((15.2, -2.6), (3.6, 1.1, 0.9)), ((-12.4, -12), (0.9, 1.1, 3))]


CRATES = [(-7, 6.6), (6.6, 5.9), (17.8, 9.2), (-17.8, 9.4), (17.9, -17.8), (-17.9, -17.6), (-1.6, -7), (17.6, 2.2)]


def scene():
    yield s.entity("Main Camera", "  CameraComponent { mode Perspective fovYDegrees 58 farPlane 200 bloomStrength 0.35 }", s.script("follow", distance=5.6, height=1.5, speed=0.12), pos=(0, 17, 25), rot=look(0, -34))
    # What an owl sees of the grounds, ten times a second: a camera that draws into a picture, which the interface shows (D-451).
    yield s.entity("Owl", f"  CameraComponent {{ mode Orthographic3D viewHeight 42 farPlane 80 drawsInto {s.asset('Textures/owl.picture')} pictureWidth 320 pictureHeight 320 picturesPerSecond 10 }}", pos=(0, 40, 0), rot=look(0, -90))
    yield s.entity("Game", s.script("game"))
    yield s.entity("Moon", "  Light { color (0.55 0.68 1) intensity 1.1 shadowDistance 60 }", rot=aim((0.5, -0.8, 0.35)))
    yield s.entity("Sky", "  Environment3D { skyTop (0.05 0.08 0.19) skyHorizon (0.16 0.22 0.38) skyGround (0.01 0.012 0.02) ambientSky (0.24 0.31 0.5) ambientGround (0.13 0.13 0.17) ambientStrength 0.75 fogColor (0.13 0.18 0.31) fogDensity 0.012 clouds 0.15 cloudColor (0.05 0.07 0.13) sunGlow 0.2 }")
    yield s.entity("Post Processing", "  PostProcessing3D { ambientOcclusion 0.7 contrast 1.05 vignette 0.3 }")
    yield s.entity("Ground", mesh("Cube", "paving"), "  Collider3D { }", pos=(0, -0.5, 0), scale=(60, 1, 60))
    yield s.entity("Navigation", "  NavigationMesh { agentRadius 0.4 agentHeight 1.8 stepHeight 0.2 area (39 4 39) }")
    yield s.entity("Night", f"  AudioSource {{ clip {s.asset('Sounds/night.wav')} volume 0.25 loop true playOnStart true }}")

    for name, at, size, material in walls():
        yield block(name, at, size, stone_for(size, material))
        yield s.entity(f"{name} Top", mesh("Cube", "plaster"), pos=(at[0], size[1] + 0.07, at[1]), scale=(size[0] + 0.16, 0.16, size[2] + 0.16))
    for i, (at, size) in enumerate(hedges(), 1):
        yield block(f"Hedge {i}", at, size, "leaves")
    for i, (x, z) in enumerate(CRATES, 1):
        yield s.entity(f"Crate {i}", mesh("Cube", "wood"), "  Collider3D { }", pos=(x, 0.6, z), rot=turn(UP, i * 23 % 40 - 20), scale=(1.2, 1.2, 1.2))
    for i, (x, z) in enumerate([(-20, 20), (20, 20), (-20, -20), (20, -20), (-2.5, 20), (2.5, 20)], 1):
        yield block(f"Pillar {i}", (x, z), (1.5, 4, 1.5), "plaster")
    yield s.entity("Gate", pos=(0, 0, 20))
    for i in range(9):
        yield s.entity(f"Bar {i + 1}", mesh("Cylinder", "iron"), pos=(-1.6 + i * 0.4, 1.5, 0), scale=(0.07, 3, 0.07), parent="Gate")
    yield s.entity("Gate Top", mesh("Cube", "iron"), "  Collider3D { size (1 26 1) offset (0 -12.5 0) }", pos=(0, 3, 0), scale=(3.6, 0.12, 0.12), parent="Gate")
    # The dome over the observatory's rim, open to the sky, and the telescope.
    for i in range(12):
        a = math.radians(i * 30)
        yield s.entity(f"Rib {i + 1}", mesh("Cube", "iron"), pos=(math.sin(a) * 3.6, 3.9, math.cos(a) * 3.6), rot=lean(a + math.pi, 38), scale=(0.14, 2.2, 0.14))
    yield s.entity("Telescope Foot", mesh("Cylinder", "iron"), "  Collider3D { shape Capsule radius 0.5 height 1 }", pos=(0, 0.6, -2.6), scale=(0.7, 1.2, 0.7))
    yield s.entity("Telescope", mesh("Cylinder", "brass"), pos=(0, 2.1, -2.2), rot=turn((1, 0, 0), 38), scale=(0.5, 3.2, 0.5))

    for i, (x, z) in enumerate(LAMPS, 1):
        yield s.entity(f"Lamp {i}", mesh("Cylinder", "iron"), pos=(x, 1.3, z), scale=(0.12, 2.6, 0.12))
        yield s.entity(f"Lamp {i} Light", mesh("Sphere", "glow", castShadows="false"), "  Light { kind Point color (1 0.72 0.4) intensity 20 range 8.5 shadows false }", pos=(x, 2.7, z), scale=(0.3, 0.3, 0.3))
    for i, (x, z) in enumerate(MAPS, 1):
        yield s.entity(f"Stand {i}", mesh("Cylinder", "plaster"), "  Collider3D { shape Capsule radius 0.5 height 1 }", pos=(x, 0.45, z), scale=(0.7, 0.9, 0.7))
        yield s.entity(f"Map {i}", "  Light { kind Point color (0.45 0.65 1) intensity 4 range 4.5 shadows false }", pos=(x, 1.05, z), tag="Map")
        yield s.entity(f"Map {i} Roll", mesh("Cylinder", "map"), rot=turn((0, 0, 1), 90), scale=(0.16, 0.7, 0.16), parent=f"Map {i}")

    yield s.entity("Explorer", "  Collider3D { shape Capsule radius 0.32 height 1.8 offset (0 0.9 0) friction 0 }", "  CharacterController3D { maxSlope 50 gravityScale 1.6 }",
                   "  Noticeable { middle (0 1.25 0) }", s.script("explorer", walk=2.7, run=5.2, crouch=1.5), pos=START, tag="Player")
    yield s.entity("Look", body(), rot=turn(UP, 180), parent="Explorer")
    yield s.entity("Pebble", mesh("Sphere", "plaster"), scale=(0.16, 0.13, 0.16), active=False)

    for (route, points), way in zip(ROUTES.items(), (90, 0, 0)):
        guard = route.replace("Round", "Guard")
        yield s.entity(route)
        for i, (x, z) in enumerate(points, 1):
            yield s.entity(f"{route} {i}", pos=(x, 0, z), parent=route)
        x, z = points[0]
        yield s.entity(guard, "  SensesComponent { sight 13 angle 95 nearby 1.4 noticeAfter 0.9 memory 7 }", f"  BehaviorTree {{ behavior {s.asset('Guard.behavior')} }}",
                       "  NavigationAgent { radius 0.4 height 1.8 }", s.script("guard"), pos=(x, 0, z), rot=turn(UP, way), tag="Guard")
        yield s.entity(f"{guard} Model", body((2.4, 1.7, 1)), rot=turn(UP, 180), parent=guard)
        # Its light goes about as far and as wide as it sees.
        yield s.entity(f"{guard} Lantern", "  Light { kind Spot color (1 0.78 0.45) intensity 150 range 16 spotAngle 84 spotSoftness 0.6 shadowStart 0.6 }", pos=(0, 1.75, -0.35), rot=turn((1, 0, 0), -14), parent=guard)
        yield s.entity(f"{guard} Lamp", mesh("Sphere", "glow", castShadows="false"), pos=(0.34, 1.2, -0.3), scale=(0.13, 0.18, 0.13), parent=guard)
    yield from interface()


def lean(way, degrees):
    half = math.radians(degrees) / 2
    return (math.cos(way) * math.sin(half), 0, -math.sin(way) * math.sin(half), math.cos(half))


def interface():
    whole = "  UiRect { anchorMin (0 0) anchorMax (1 1) pivot (0.5 0.5) position (0 0) size (0 0) }"

    def image(color) -> str:
        return f"  UiImage {{ color {vec(*color)} }}"

    def button(name, text, y, parent, function):
        yield s.entity(name, rect((0, y), (360, 50), top, top), image(LIGHT), f'  UiButton {{ hoverColor (1.4 1.4 1.4 1) focusedColor (1.4 1.4 1.4 1) onClick {{ target {s.guid("Game")} method "{function}" }} }}', parent=parent)
        yield s.entity(f"{name} Label", whole, words(text, 20), parent=name)

    def bar(name, label, y, color):
        yield s.entity(f"{name} Label", rect((24, y), (200, 22), (0, 1), (0, 1)), words(label, 15, "Left"), parent="Play")
        yield s.entity(f"{name} Back", rect((24, y + 18), (220, 12), (0, 1), (0, 1)), image((0, 0, 0, 0.5)), parent="Play")
        yield s.entity(name, whole.replace("size (0 0)", "size (-4 -4)"), f"  UiProgressBar {{ value 0 fill {s.guid(name + ' Fill')} }}", parent=f"{name} Back")
        yield s.entity(f"{name} Fill", whole, image(color), parent=name)
    top = (0.5, 0)
    yield s.entity("Interface", "  UiCanvas { resolution (1280 720) order 0 }")
    yield s.entity("Play", whole, parent="Interface", active=False)
    yield s.entity("Maps", rect((0, 20), (400, 34), top, top), words("", 24, "Center", GOLD), parent="Play")
    yield s.entity("Pebbles", rect((0, 52), (400, 26), top, top), words("", 16), parent="Play")
    yield s.entity("Alarm", rect((0, 92), (600, 34), top, top), words("", 22, "Center", (1, 0.5, 0.35, 1)), parent="Play")
    yield s.entity("Owl's Frame", rect((-20, 20), (188, 188), (1, 0), (1, 0)), image(INK), parent="Play")
    yield s.entity("Owl's Eye", whole.replace("size (0 0)", "size (-8 -8)"), f"  UiImage {{ texture {s.asset('Textures/owl.picture')} color (1 1 1 1) }}", parent="Owl's Frame")
    yield from bar("Seen", "How well you're seen", -84, PALE)
    yield from bar("Sure", "How sure they are", -42, (1, 0.42, 0.25, 1))
    yield s.entity("Hint", rect((0, -90), (900, 40), (0.5, 1), (0.5, 1)), words("", 22), parent="Play")
    yield s.entity("Keys", rect((-24, -20), (640, 28), (1, 1), (1, 1)), words("WASD: go   Shift: run   C: crouch   Q: throw a pebble   E: take   Esc: menu", 14, "Right", (1, 1, 1, 0.65)), parent="Play")
    yield s.entity("Menu", rect((0, 0), (480, 300)), image(INK), parent="Interface")
    yield s.entity("Title", rect((0, 28), (440, 52), top, top), words("Night Watch", 40, "Center", GOLD), parent="Menu")
    yield s.entity("About", rect((0, 88), (420, 84), top, top), words("Three star maps are kept in the old observatory.\nTheir guards see, hear, and come to look.\nTake the maps, and leave by the gate.", 16), parent="Menu")
    yield from button("Start", "Go in", 206, "Menu", "start")
    for name, title in (("Pause", "Night Watch"), ("End", "The stars are yours")):
        yield s.entity(name, rect((0, 0), (440, 250)), image(INK), parent="Interface", active=False)
        yield s.entity(f"{name} Title", rect((0, 24), (420, 44), top, top), words(title, 30, "Center", GOLD), parent=name)
        yield s.entity(f"{name} Text", rect((0, 70), (420, 30), top, top), words("", 16), parent=name)
    yield from button("Resume", "Go on", 112, "Pause", "resume")
    yield from button("Pause Again", "Start again", 176, "Pause", "again")
    yield from button("End Again", "Play again", 140, "End", "again")


# --- Pictures ---

def picture(name, color, bumps):
    rows, high = bytearray(), []
    for y in range(SIZE):
        line = []
        for x in range(SIZE):
            c, up = color(x / SIZE, y / SIZE)
            rows += bytes(max(0, min(255, int(v * 255 + 0.5))) for v in c) + b"\xff"
            line.append(up * bumps)
        high.append(line)
    s.file(f"Textures/{name}.png", whole_png(SIZE, SIZE, bytes(rows)))
    s.file(f"Textures/{name}_normal.png", whole_png(SIZE, SIZE, heights_to_normals(high)), "texture.kind normal_map\n")


def pictures():
    soft, small, fine = tiled(51, 5), tiled(52, 22), tiled(53, 90)

    def slabs(across, down, seam, low, high):
        def color(u, v):
            row = int(v * down)
            a, b = u * across + (row % 2) * 0.5, v * down
            col = int(a) % across
            a, b = a - int(a), b - int(b)
            edge = min(min(a, 1 - a) * down / across, min(b, 1 - b))
            own = tiled_value(row * 7 + col * 13)
            up = step(0, seam, edge) * (0.75 + own * 0.15) + small(u, v) * 0.08 + fine(u, v) * 0.06
            return h.shade(low, high, min(1, up * 0.8 + soft(u, v) * 0.1 + own * 0.12)), up
        return color

    def leaves(u, v):
        up = step(0.35, 0.7, small(u, v)) * 0.6 + fine(u, v) * 0.4
        return h.shade((0.05, 0.1, 0.05), (0.25, 0.42, 0.18), up), up

    def planks(u, v):
        b = v * 4
        b -= int(b)
        up = step(0, 0.06, min(b, 1 - b)) * 0.8 + fine(u, v) * 0.1 + small(u * 0.99, v) * 0.1
        return h.shade((0.16, 0.1, 0.06), (0.5, 0.35, 0.22), up * 0.7 + soft(u, v) * 0.3), up
    picture("paving", slabs(4, 4, 0.05, (0.13, 0.14, 0.17), (0.5, 0.52, 0.56)), 1.6)
    picture("stone", slabs(3, 6, 0.09, (0.15, 0.15, 0.17), (0.56, 0.54, 0.52)), 2.2)
    picture("leaves", leaves, 2.4)
    picture("wood", planks, 1.6)


def tiled_value(n: int) -> float:
    """0 to 1, a different one for each n."""
    return (n * 2654435761 % 4294967296) / 4294967296


def material(name, text) -> None:
    s.file(f"Materials/{name}.material", text)


def main() -> None:
    pictures()
    for name, tiles, rough in (("paving", 14, 0.9), ("leaves", 1.6, 0.95), ("wood", 1, 0.8)):
        material(name, f"base_color = 1 1 1\nroughness = {num(rough)}\nbase_color_texture = {s.asset(f'Textures/{name}.png')}\nnormal_texture = {s.asset(f'Textures/{name}_normal.png')}\ntiling = {num(tiles)} {num(tiles)}\n")
    for kind, size, high in sorted({(kind, round(max(w[0], w[2])), w[1]) for _, _, w, kind in walls()}):
        material(f"{kind}_{size}", f"base_color = {'1 1 1' if kind == 'stone' else '1 0.86 0.66'}\nroughness = 0.95\nbase_color_texture = {s.asset('Textures/stone.png')}\nnormal_texture = {s.asset('Textures/stone_normal.png')}\ntiling = {num(size / 2.4)} {num(high / 2.4)}\n")
    material("plaster", "base_color = 0.62 0.6 0.58\nroughness = 0.9\n")
    material("iron", "base_color = 0.1 0.11 0.13\nroughness = 0.5\nmetallic = 0.8\n")
    material("brass", "base_color = 0.75 0.55 0.25\nroughness = 0.35\nmetallic = 0.9\n")
    material("glow", "base_color = 1 0.8 0.5\nroughness = 0.5\nemissive = 1 0.68 0.32\nemissive_strength = 5\n")
    material("map", "base_color = 0.8 0.85 1\nroughness = 0.6\nemissive = 0.35 0.55 1\nemissive_strength = 1.6\n")
    s.file("Textures/owl.picture", "# What the owl above the grounds sees: its camera draws into it.\n")
    s.file("Guard.behavior", GUARD_TREE)
    s.file("Scripts/game.lua", GAME % {"start": ", ".join(num(v) for v in START)})
    for name, text in (("guard", GUARD), ("explorer", THIEF), ("follow", FOLLOW)):
        s.file(f"Scripts/{name}.lua", text)
    s.file("Sounds/night.wav", t.rush(5, 6, 0.002, 0.02, lambda at: 0.7 + 0.3 * math.sin(6.2831853 * at)))
    s.file("Sounds/pebble.wav", t.rush(6, 0.16, 0.2, 0.9, lambda at: (1 - at) ** 3))
    s.file("Sounds/take.wav", notes((523.25, 783.99), 0.5, 0.08))
    s.file("Sounds/call.wav", notes((330, 440), 0.45, 0.12))
    s.file("Sounds/caught.wav", notes((220, 174.61, 130.81), 1.4, 0.2))
    s.file("Sounds/won.wav", notes((261.63, 329.63, 392, 523.25, 659.26), 2.2, 0.16))
    s.font()
    s.write("Assets/Models/Explorer.glb.meta", f"ayana-meta 1\nguid {s.guid('asset', 'Models/Explorer.glb')}\n")
    s.scene(*scene())
    s.project("action.use = button: e, pad_x\naction.run = button: shift, pad_left_shoulder\naction.crouch = button: c, pad_b\naction.throw = button: q, pad_right_shoulder\n")


if __name__ == "__main__":
    main()
