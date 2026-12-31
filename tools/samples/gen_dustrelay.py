#!/usr/bin/env python3
"""Writes samples/DustRelay (TODO 7.1, D-403): one to four explorers carry power cells through a dust storm to a relay, on one computer or several.

    gen_dustrelay.py

The explorer's model isn't written by it: tools/samples/make_explorer.py made that once, from the project it comes from.
"""

import math
import os
import random

import gen_highland as h
import gen_threshold as t
from gen_atrium import SIZE, aim, heights_to_normals, look
from gen_atrium import png as whole_png
from gen_highland import mix, step, tiled
from kit import Sample, num, rect, vec, words

s = Sample("DustRelay")
SIDE, POINTS = h.SIDE, h.POINTS
CELLS = [(0, 24), (-52, 38), (48, -36), (62, 30), (-34, -58), (-70, -14), (22, 70), (12, -78), (-46, 74), (84, -8)]  # the first is straight ahead
TENTS = [(-30, 26), (36, 6), (-18, -36), (40, 58)]
COLORS = [(1, 0.62, 0.2), (0.25, 0.75, 1), (0.45, 1, 0.4), (1, 0.35, 0.65)]
AMBER, VIOLET, INK, LIGHT = (1, 0.72, 0.3, 1), (0.72, 0.5, 1, 1), (0.1, 0.075, 0.07, 0.86), (0.3, 0.22, 0.18, 1)


# --- The ground (only +, -, *, / and roots: the same numbers on every system) ---

def desert():
    soft, dunes, small, stone, rough = tiled(31, 4), tiled(32, 9), tiled(33, 26), tiled(34, 11), tiled(35, 40)
    heights = []
    for j in range(POINTS):
        for i in range(POINTS):
            u, v = i / (POINTS - 1) * 0.99999, j / (POINTS - 1) * 0.99999
            x, z = (i / (POINTS - 1) - 0.5) * SIDE, (j / (POINTS - 1) - 0.5) * SIDE
            ridge = 1 - abs(dunes(u, v) * 2 - 1)
            sand = 3 + soft(u, v) * 7 + ridge * ridge * 5 + small(u, v) * 0.7
            away = math.sqrt(x * x + z * z)
            clear = min([math.sqrt((x - a) ** 2 + (z - b) ** 2) for a, b in CELLS + TENTS] + [away - 8])
            pillar = step(0.69, 0.75, stone(u, v)) * step(7, 13, clear) * (9 + rough(u, v) * 7)
            rim = step(98, 122, away + (rough(u, v) - 0.5) * 14) * (26 + stone(u, v) * 26)
            flat = min(step(9, 24, away), 1)
            heights.append(mix(6.5, sand, flat) + pillar + rim)
    patchy = tiled(36, 20)
    layers = []
    for j in range(POINTS):
        for i in range(POINTS):
            def at(a, b):
                return heights[max(0, min(POINTS - 1, b)) * POINTS + max(0, min(POINTS - 1, a))]
            apart = SIDE / (POINTS - 1) * 2
            dx, dz = (at(i + 1, j) - at(i - 1, j)) / apart, (at(i, j + 1) - at(i, j - 1)) / apart
            x, z = (i / (POINTS - 1) - 0.5) * SIDE, (j / (POINTS - 1) - 0.5) * SIDE
            uneven = patchy(i / POINTS, j / POINTS)
            rock = step(0.6, 0.95, math.sqrt(dx * dx + dz * dz) + (uneven - 0.5) * 0.3)
            gravel = 1 - step(6, 13, math.sqrt(x * x + z * z) + uneven * 5)
            red = step(0.5, 0.8, uneven) * 0.7
            left, out = 1.0, [0.0] * 4
            for layer, much in ((2, rock), (3, gravel), (1, red), (0, 1.0)):
                out[layer] = left * much
                left -= out[layer]
            whole = [int(w * 255 + 0.5) for w in out]
            whole[whole.index(max(whole))] += 255 - sum(whole)
            layers.append(whole)
    return heights, layers


def picture(name, color, bumps):
    rows, high = bytearray(), []
    for y in range(SIZE):
        line = []
        for x in range(SIZE):
            c, up = color(x / SIZE, y / SIZE)
            rows += bytes(max(0, min(255, int(v * 255 + 0.5))) for v in c) + b"\xff"
            line.append(up * bumps)
        high.append(line)
    s.file(f"Terrain/{name}.png", whole_png(SIZE, SIZE, bytes(rows)))
    s.file(f"Terrain/{name}_normal.png", whole_png(SIZE, SIZE, heights_to_normals(high)), "texture.kind normal_map\n")


def pictures():
    a, b, c, d = tiled(41, 5), tiled(42, 18), tiled(43, 60), tiled(44, 128)

    def ripples(u, v):
        w = v * 14 + a(u, v) * 1.5 + b(u, v) * 0.35
        w -= int(w)
        return step(0, 0.7, w) * (1 - step(0.7, 1, w))

    def sand(u, v):
        up = ripples(u, v) * 0.7 + d(u, v) * 0.3
        return h.shade((0.52, 0.36, 0.22), (0.86, 0.67, 0.46), up * 0.65 + a(u, v) * 0.35), up

    def dust(u, v):
        up = b(u, v) * 0.5 + c(u, v) * 0.3 + d(u, v) * 0.2
        return h.shade((0.42, 0.24, 0.15), (0.74, 0.47, 0.31), up), up

    def rock(u, v):
        beds = v * 6 + a(u, v) * 1.4 + b(u, v) * 0.4
        bed = beds - int(beds)
        up = step(0, 0.2, bed) * (1 - bed * 0.5) * 0.45 + b(u, v) * 0.2 + c(u, v) * 0.2 + d(u, v) * 0.15
        return h.shade((0.24, 0.13, 0.09), (0.68, 0.41, 0.27), up), up

    def gravel(u, v):
        up = step(0.35, 0.65, c(u, v)) * 0.7 + d(u, v) * 0.3
        return h.shade((0.3, 0.22, 0.17), (0.62, 0.5, 0.4), up), up
    picture("sand", sand, 0.9)
    picture("dust", dust, 0.8)
    picture("rock", rock, 1.7)
    picture("gravel", gravel, 1.2)


# --- The scripts ---

GAME = """-- The rules. Only the host runs them: everyone reads the values it sets on this object and on the explorers.
properties = { minutes = 5 }

local CELLS = { %(cells)s }
local TENTS = { %(tents)s }
local heroes = {} -- by player: { it, air, away, help, at }
local cells = {}
local ground, wait = nil, 0

local function on_ground(x, z)
    return ground:terrain_point(vec(x, 0, z)) + vec(0, 0.1, 0)
end

local function flat(a, b)
    return math.sqrt((a.x - b.x) ^ 2 + (a.z - b.z) ^ 2)
end

local function add_cell(at)
    table.insert(cells, scene.instantiate("Prefabs/Cell.prefab", at))
end

local function home(slot) -- the first stands straight before the first cell
    local x = ({ 0, 2.2, -2.2, 4.4 })[(slot - 1) %% 4 + 1]
    return on_ground(x, 7)
end

local function make(self, player)
    if heroes[player] then return end
    local used = {}
    for _, h in pairs(heroes) do used[h.slot] = true end
    local slot = 1
    while used[slot] do slot += 1 end
    local it = scene.instantiate("Prefabs/Explorer.prefab", home(slot))
    net.set_owner(it, player)
    net.set(it, "slot", slot)
    net.set(it, "air", 100)
    heroes[player] = { it = it, air = 100, away = 0, help = 0, at = it.position, slot = slot }
end

local function begin(self)
    for _, cell in cells do cell:destroy() end
    cells = {}
    for i = 1, net.player_count() do make(self, net.player_at(i)) end
    for _, h in pairs(heroes) do
        h.air, h.away, h.help = 100, 0, 0
        h.it.position = home(h.slot)
        net.set(h.it, "air", 100)
        net.set(h.it, "down", false)
        net.set(h.it, "carrying", false)
    end
    local needed = 3 + net.player_count()
    for i = 1, math.min(needed + 2, #CELLS) do add_cell(on_ground(CELLS[i].x, CELLS[i].z)) end
    net.set(self, "needed", needed)
    net.set(self, "done", 0)
    net.set(self, "left", properties.minutes * 60)
    net.set(self, "phase", "play")
    print("The storm is coming: " .. needed .. " cells to bring")
end

-- E: take the cell beside you, bring it to the relay, or put it down.
local function use(self, it)
    if net.get(self, "phase", "") ~= "play" or net.get(it, "down", false) then return end
    local who = net.player_name(net.owner(it))
    if not net.get(it, "carrying", false) then
        for i, cell in cells do
            if flat(cell.position, it.position) < 2.4 then
                table.remove(cells, i):destroy()
                net.set(it, "carrying", true)
                net.send_all("took", it)
                print(who .. " took a cell")
                return
            end
        end
        return
    end
    net.set(it, "carrying", false)
    if flat(it.position, vec(0, 0, 0)) > 7 then
        local ahead = -it.forward
        add_cell(on_ground(it.position.x + ahead.x, it.position.z + ahead.z))
        return
    end
    local done = net.get(self, "done", 0) + 1
    net.set(self, "done", done)
    net.send_all("brought", it)
    print(who .. " brought cell " .. done .. " of " .. net.get(self, "needed", 0))
    if done >= net.get(self, "needed", 0) then
        net.set(self, "phase", "won")
        net.send_all("over", true)
    end
end

function on_start(self)
    ground = scene.find("Desert")
    events.on("alone", function() begin(self) end) -- the menu's
    events.on("again", function() if net.is_host() then begin(self) end end)
    events.on("use", function(it) use(self, it) end)
    events.on("net_ready", function() if net.is_host() then begin(self) end end)
    events.on("net_player_joined", function(player)
        if not net.is_host() then return end
        print(net.player_name(player) .. " is here")
        make(self, player)
        if net.get(self, "phase", "") == "play" then -- one more to carry, one more to bring
            net.set(self, "needed", net.get(self, "needed", 0) + 1)
            for _, spot in CELLS do
                local free = flat(spot, vec(0, 0, 0)) > 30
                for _, cell in cells do free = free and flat(spot, cell.position) > 5 end
                if free then add_cell(on_ground(spot.x, spot.z)) break end
            end
        else
            begin(self)
        end
    end)
    events.on("net_player_left", function(player)
        local h = heroes[player]
        if not net.is_host() or not h then return end
        heroes[player] = nil -- the explorer leaves with them, but not what they carried
        if h.carrying then add_cell(on_ground(h.at.x, h.at.z)) end
    end)
end

local function breathe(self, h, storm, dt)
    local it, sheltered = h.it, flat(h.it.position, vec(0, 0, 0)) < 10
    h.at, h.carrying = it.position, net.get(it, "carrying", false)
    for _, tent in TENTS do sheltered = sheltered or flat(tent, it.position) < 5 end
    local helped = false
    for _, other in pairs(heroes) do
        if other ~= h and not net.get(other.it, "down", false) and flat(other.it.position, it.position) < 2.6 then helped = true end
    end
    net.set(it, "helped", helped)
    if net.get(it, "down", false) then
        h.away += dt
        h.help = if helped then h.help + dt else 0
        if h.help > 2 or h.away > 10 then
            if h.help <= 2 then it.position = home(h.slot) end -- nobody came: the relay's drone brings them back
            h.air, h.away, h.help = 60, 0, 0
            net.set(it, "down", false)
        end
    else
        h.air = math.clamp(h.air + (if sheltered then 20 else -(0.9 + storm * 1.5)) * dt, 0, 100)
        if h.air == 0 then
            net.set(it, "down", true)
            net.set(it, "carrying", false)
            if h.carrying then add_cell(on_ground(h.at.x, h.at.z)) end
            print(net.player_name(net.owner(it)) .. " is out of air")
        end
    end
    net.set(it, "air", math.ceil(h.air))
end

function on_update(self, dt)
    if not net.is_host() or net.get(self, "phase", "") ~= "play" then return end
    wait += dt
    if wait < 0.25 then return end
    local left = net.get(self, "left", 0) - wait
    for _, h in pairs(heroes) do breathe(self, h, 1 - left / (properties.minutes * 60), wait) end
    wait = 0
    net.set(self, "left", left)
    if left <= 0 then
        net.set(self, "phase", "lost")
        net.send_all("over", false)
    end
end
"""

EXPLORER = """-- One explorer. It's the same script for all of them: input is that of the player whose explorer this is.
properties = { run = 4.4, sprint = 6.4, carry = 2.6 }

local COLORS = { %(colors)s }
local ground, cell, lamp, dust, before, going, slot, mine = nil, nil, nil, nil, nil, 0, 0, false

function on_start(self)
    ground, cell, lamp, dust = scene.find("Desert"), self:find_child("Carried Cell"), self:find_child("Lamp"), self:find_child("Dust")
    before = self.position
end

-- Where it goes: from its player's input and its own state only, so that their computer and the host agree.
function on_fixed_update(self, dt)
    local yaw = math.rad(net.input(self, "yaw", 180)) -- where their camera looks
    local ahead = vec(-math.sin(yaw), 0, -math.cos(yaw))
    local want, velocity = input.action_vector("move"), self.velocity
    local move = vec(-ahead.z * want.x + ahead.x * want.y, 0, ahead.x * want.x + ahead.z * want.y)
    local down, carrying = net.get(self, "down", false), net.get(self, "carrying", false)
    local speed = properties.run
    if carrying then
        speed = if net.get(self, "helped", false) then properties.run else properties.carry -- two carry it faster
    elseif input.action_down("sprint") then
        speed = properties.sprint
    end
    if down then move = vec(0, 0, 0) end
    local up = velocity.y
    if self.CharacterController3D.onGround and not down and not carrying and input.action_pressed("jump") then up = 6.2 end
    self.velocity = vec(move.x * speed, up, move.z * speed)
    if vector.magnitude(move) > 0.1 then
        local facing = -self.forward -- the model looks along +Z
        facing += (vector.normalize(move) + vec(facing.z, 0, -facing.x) * 0.02 - facing) * math.min(1, dt * 11)
        self:look_at(self.position - vec(facing.x, 0, facing.z))
    end
    if net.is_host() and input.action_pressed("use") then events.emit("use", self) end
end

-- How it looks: on every computer, from how it moves there.
function on_update(self, dt)
    if net.mine(self) then
        local view = scene.find("Main Camera")
        net.set_input("yaw", view.rotation_3d.y)
    end
    local carrying, moved = net.get(self, "carrying", false), self.position - before
    before = self.position
    if cell.active ~= carrying then cell.active = carrying end
    if slot ~= net.get(self, "slot", 1) then
        slot = net.get(self, "slot", 1)
        lamp.Light.color = COLORS[(slot - 1) %% #COLORS + 1]
    end
    if dt == 0 then return end
    going += (math.min(12, math.sqrt(moved.x ^ 2 + moved.z ^ 2) / dt) - going) * math.min(1, dt * 12)
    local floor = ground:terrain_point(self.position)
    local clip = "Idle"
    if net.get(self, "down", false) then clip = "Crouch Idle"
    elseif floor and self.position.y - floor.y > 0.7 then clip = "Fall"
    elseif going > 5.4 then clip = "Sprint"
    elseif going > 3 then clip = "Run"
    elseif going > 0.4 then clip = "Walk" end
    if self.Animator3D.clip ~= clip then self:play_clip(clip, 0.18) end
    dust.ParticleEmitter3D.rate = if clip == "Sprint" then 26 elseif clip == "Run" then 14 else 0
end
"""

FOLLOW = """-- Follows this computer's own explorer. The mouse or the right stick looks around.
properties = { distance = 5.4, height = 1.55, speed = 0.12 }

local who, ground, turn, tilt = nil, nil, 180, -7

function on_start(self)
    ground = scene.find("Desert")
end

local function mine()
    for _, it in scene.find_all("Explorer") do
        if net.mine(it) then return it end
    end
    return nil
end

function on_late_update(self, dt)
    if not who or not who.exists then
        who = mine()
        turn, tilt = if who then 180 else turn, -7 -- behind it, wherever the menu's view had got to
    end
    if not who then -- the menu: around the relay, slowly
        turn += dt * 3
        local a = math.rad(turn)
        self.position = vec(math.sin(a) * 20, 12.5, math.cos(a) * 20)
        self:look_at(vec(0, 10, 0))
        return
    end
    if input.cursor_locked() then
        local m = input.mouse_delta()
        turn -= m.x * properties.speed
        tilt -= m.y * properties.speed
    end
    local pad = input.pad_stick("right")
    turn -= pad.x * 130 * dt
    tilt = math.clamp(tilt + pad.y * 90 * dt, -60, 40)
    local a, b = math.rad(turn), math.rad(tilt)
    local ahead = vec(-math.sin(a) * math.cos(b), math.sin(b), -math.cos(a) * math.cos(b))
    local eye = who.position + vec(0, properties.height, 0)
    local to = eye - ahead * properties.distance
    local hit = physics.cast_sphere(eye, to, 0.25, who)
    if hit then to = eye + (to - eye) * math.max(hit.fraction - 0.02, 0.1) end
    local floor = ground:terrain_point(to)
    if floor and to.y < floor.y + 0.4 then to = vec(to.x, floor.y + 0.4, to.z) end
    self.position = to
    self.rotation_3d = vec(tilt, turn, 0)
end
"""

MENU = """-- The menu, and what's on the screen while playing. Each computer has its own.
local COLORS = { %(colors)s }
local playing, view, rules, told, shown = false, nil, nil, "", 0

local function play(on)
    playing = on
    ui.show("Menu", not on)
    ui.show("Play", on)
    ui.hide("Pause")
    ui.hide("End")
    input.set_cursor_locked(on)
end

local function say(text)
    ui.set_text("Say", text)
    shown = 4
end

local function named()
    local name = scene.find("Name Field").UiTextInput.text
    save.set("name", name)
    return if name == "" then "Explorer" else name
end

function on_start(self)
    view, rules = scene.find("Main Camera"), scene.find("Game")
    scene.find("Name Field").UiTextInput.text = save.get("name", "")
    scene.find("Address Field").UiTextInput.text = save.get("address", "")
    play(net.online())
    ui.set_text("Status", net.problem()) -- why the last game ended
    events.on("net_ready", function()
        play(true)
        if net.is_host() and net.player() == 1 then
            local port = net.port()
            told = "Others join at " .. net.address() .. (if port == 7777 then "" else ":" .. port)
            say(told)
        end
    end)
    events.on("net_ended", function() scene.load("Scenes/Main.scene") end)
    events.on("net_player_joined", function(player) say(net.player_name(player) .. " is here") end)
    events.on("net_player_left", function(player) say(net.player_name(player) .. " left") end)
    events.on("net:took", function() audio.play("Sounds/take.wav", 0.5) end)
    events.on("net:brought", function(it)
        audio.play("Sounds/bring.wav", 0.7)
        say(net.player_name(net.owner(it)) .. " brought a cell")
    end)
    events.on("net:over", function(won) audio.play(if won then "Sounds/won.wav" else "Sounds/lost.wav", 0.7) end)
end

-- The buttons.
function host(self)
    if not net.host(4, 7777, "", named()) then ui.set_text("Status", net.problem()) end
end

function join(self)
    local address = scene.find("Address Field").UiTextInput.text
    save.set("address", address)
    ui.set_text("Status", "Looking for the game...")
    if not net.join(address, "", named()) then ui.set_text("Status", net.problem()) end
end

function alone(self)
    play(true)
    events.emit("alone")
end

function resume(self)
    ui.hide("Pause")
    input.set_cursor_locked(true)
end

function again(self)
    ui.hide("End")
    input.set_cursor_locked(true)
    events.emit("again")
end

function leave(self)
    net.leave()
    scene.load("Scenes/Main.scene")
end

-- Where something is, on the bar at the top: in the middle is straight ahead.
local function mark(name, at)
    local e = ui.find(name)
    if not at then ui.hide(name) return end
    ui.show(name)
    local to, ahead = at - view.position, view.forward
    local turn = math.deg(math.atan2(ahead.x * to.z - ahead.z * to.x, ahead.x * to.x + ahead.z * to.z))
    e.UiRect.position = vec(math.clamp(turn * 3.2, -290, 290), 0, 0)
end

function on_update(self, dt)
    if not playing then return end
    shown = math.max(0, shown - dt)
    if shown == 0 then ui.set_text("Say", "") end
    if input.pressed("escape") or input.pad_pressed("start") then
        ui.show("Pause")
        ui.set_text("Pause Text", told)
        input.set_cursor_locked(false)
    end
    local left, phase = math.max(0, math.ceil(net.get(rules, "left", 0))), net.get(rules, "phase", "")
    ui.set_text("Cells", net.get(rules, "done", 0) .. " of " .. net.get(rules, "needed", 0) .. " cells")
    ui.set_text("Clock", string.format("%%d:%%02d until the storm arrives", left // 60, left %% 60))
    local ended = phase == "won" or phase == "lost"
    if ended ~= scene.find("End Shown").active then
        scene.find("End Shown").active = ended
        ui.show("End", ended)
        input.set_cursor_locked(not ended)
        ui.set_text("End Title", if phase == "won" then "The relay is on" else "The storm was faster")
        ui.set_text("End Text", if net.is_host() then "" else "Whoever hosts can start again")
        ui.show("Again", net.is_host())
    end

    -- Everyone, in their color, and the marks on the bar.
    local me, row = nil, 0
    for _, it in scene.find_all("Explorer") do
        row += 1
        local color = COLORS[(net.get(it, "slot", 1) - 1) %% #COLORS + 1]
        local label, about = ui.find("Player " .. row), ""
        if net.get(it, "down", false) then about = "  (needs help)" elseif net.get(it, "carrying", false) then about = "  (carrying)" end
        ui.set_text("Player " .. row, (if net.online() then net.player_name(net.owner(it)) else "You") .. about)
        label.UiText.color = { x = color.x, y = color.y, z = color.z, w = 1 }
        ui.find("Mark " .. row).UiImage.color = { x = color.x, y = color.y, z = color.z, w = 1 }
        if net.mine(it) then me = it end
        mark("Mark " .. row, if net.mine(it) then nil else it.position)
    end
    for i = row + 1, 4 do
        ui.set_text("Player " .. i, "")
        ui.hide("Mark " .. i)
    end
    mark("Relay Mark", vec(0, 0, 0))
    local near, best = nil, 1e9
    for _, cell in scene.find_all("Cell") do
        local far = vector.magnitude(cell.position - view.position)
        if far < best then near, best = cell.position, far end
    end
    mark("Cell Mark", near)
    if not me then return end
    ui.set_value("Air", net.get(me, "air", 100) / 100)
    local hint, home = "", math.sqrt(me.position.x ^ 2 + me.position.z ^ 2) < 7
    if net.get(me, "down", false) then hint = "Out of air. A friend beside you helps you up"
    elseif net.get(me, "carrying", false) then hint = if home then "E: give it to the relay" else "Carry it to the relay. With a friend beside you it's faster"
    elseif near and vector.magnitude(near - me.position) < 2.6 then hint = "E: take the cell"
    elseif net.get(me, "air", 100) < 30 then hint = "Your air is low: go to a tent or to the relay" end
    ui.set_text("Hint", hint)
end
"""

STORM = """-- The storm around the camera, thicker as the time runs out. It only looks: each computer makes its own.
local view, rules, sky, sun, now = nil, nil, nil, nil, 0.25

function on_start(self)
    view, rules, sky, sun = scene.find("Main Camera"), scene.find("Game"), scene.find("Sky"), scene.find("Sun")
end

function on_late_update(self, dt)
    local phase = net.get(rules, "phase", "")
    local want = if phase == "won" then 0 elseif phase == "" then 0.25 else 1 - net.get(rules, "left", 300) / 300
    now += (want - now) * math.min(1, dt * 0.5)
    self.position = view.position + vec(-16, 1, -4) + view.forward * 8
    self.ParticleEmitter3D.rate = 60 + now * 420
    sky.Environment3D.fogDensity = 0.006 + now * 0.05
    sun.Light.intensity = 3 - now * 1.9
    self.AudioSource.volume = 0.18 + now * 0.6
end
"""

RELAY = """-- The relay's sockets, one for each cell it needs, and its light when it's on.
local rules, seen = nil, ""

function on_start(self)
    rules = scene.find("Game")
end

function on_update(self, dt)
    local done, needed, phase = net.get(rules, "done", 0), net.get(rules, "needed", 4), net.get(rules, "phase", "")
    local now = done .. "/" .. needed .. phase
    if now == seen then return end
    seen = now
    for i = 1, 8 do
        scene.find("Socket " .. i).active = i <= needed
        scene.find("Charge " .. i).active = i <= done
    end
    scene.find("Beam").active = phase == "won"
end
"""


# --- The scene ---

def mesh(kind, material, **more) -> str:
    look_ = f"materialAsset {s.asset(f'Materials/{material}.material')}" if isinstance(material, str) else f"material {{ baseColor {vec(*material[:3])} roughness {num(material[3])} metallic {num(material[4])} }}"
    return f"  MeshRenderer {{ mesh {kind} {look_}{''.join(f' {k} {v}' for k, v in more.items())} }}"


METAL, DARK, CLOTH = (0.42, 0.4, 0.4, 0.45, 0.8), (0.12, 0.11, 0.12, 0.5, 0.7), (0.55, 0.36, 0.2, 0.95, 0)


def prefab(name: str, *things: str) -> None:
    s.file(f"Prefabs/{name}.prefab", f'# Ayana scene (docs/DECISIONS.md D-034)\nayana-scene 2\nname "{name}"\n\n' + "\n\n".join(things) + "\n")


def prefabs():
    prefab("Explorer",
           s.entity("Explorer", f"  MeshRenderer {{ model {s.asset('Models/Explorer.glb')} material {{ baseColor (1 1 1) }} }}", '  Animator3D { clip "Idle" }',
                    "  Collider3D { shape Capsule radius 0.32 height 1.8 offset (0 0.9 0) friction 0 }", "  CharacterController3D { maxSlope 50 gravityScale 1.6 }",
                    "  NetworkObject { }", s.script("explorer", run=4.4, sprint=6.4, carry=2.6), tag="Explorer"),
           s.entity("Lamp", "  Light { kind Point color (1 0.62 0.2) intensity 5 range 7 shadows false }", pos=(0, 1.7, -0.5), parent="Explorer"),
           s.entity("Dust", '  ParticleEmitter3D { rate 0 maxParticles 200 shape Sphere spawnSize (0.25 0.1 0.25) lifetime (0.6 1.3) speed (0.2 0.9) direction (0 1 0) spread 70 '
                    "startColor (0.8 0.6 0.42 0.3) endColor (0.8 0.6 0.42 0) startSize 0.25 endSize 0.9 blend Alpha lit true }", pos=(0, 0.1, 0), parent="Explorer"),
           s.entity("Carried Cell", mesh("Cylinder", "cell"), pos=(0, 1.32, -0.5), rot=(0, 0, 0.7071, 0.7071), scale=(0.26, 0.5, 0.26), parent="Explorer", active=False),
           *(s.entity(f"Carried Cap {k}", mesh("Cylinder", DARK), pos=(0, y, 0), scale=(1.35, 0.16, 1.35), parent="Carried Cell") for k, y in ((1, -0.5), (2, 0.5))))
    prefab("Cell",
           s.entity("Cell", "  NetworkObject { movement false }", tag="Cell"),
           s.entity("Cell Base", mesh("Cylinder", DARK), pos=(0, 0.08, 0), scale=(0.62, 0.16, 0.62), parent="Cell"),
           s.entity("Cell Core", mesh("Cylinder", "cell"), pos=(0, 0.45, 0), scale=(0.34, 0.6, 0.34), parent="Cell"),
           s.entity("Cell Top", mesh("Cylinder", DARK), pos=(0, 0.79, 0), scale=(0.46, 0.1, 0.46), parent="Cell"),
           s.entity("Cell Light", "  Light { kind Point color (0.65 0.4 1) intensity 9 range 9 shadows false }", pos=(0, 1.2, 0), parent="Cell"))


def interface():
    whole = "  UiRect { anchorMin (0 0) anchorMax (1 1) pivot (0.5 0.5) position (0 0) size (0 0) }"

    def image(color) -> str:
        return f"  UiImage {{ color {vec(*color)} }}"

    def button(name, text, where, parent, function):
        yield s.entity(name, where, image(LIGHT), f'  UiButton {{ hoverColor (1.4 1.4 1.4 1) focusedColor (1.4 1.4 1.4 1) onClick {{ target {s.guid("Interface")} method "{function}" }} }}', parent=parent)
        yield s.entity(f"{name} Label", whole, words(text, 20), parent=name)

    def field(name, y, empty, submit=""):
        yield s.entity(name, rect((0, y), (400, 46), (0.5, 0), (0.5, 0)), image((0, 0, 0, 0.45)),
                       f'  UiTextInput {{ text "" placeholder "{empty}" maxLength 40 textElement {s.guid(name + " Text")}{submit} }}', "  UiButton { }", parent="Menu")
        yield s.entity(f"{name} Text", "  UiRect { anchorMin (0 0) anchorMax (1 1) pivot (0.5 0.5) position (0 0) size (-28 0) }", words("", 20, "Left"), parent=name)
    top = (0.5, 0)
    yield s.entity("Interface", "  UiCanvas { resolution (1280 720) order 0 }", s.script("menu"))
    # While playing.
    yield s.entity("Play", whole, parent="Interface", active=False)
    yield s.entity("Bar", rect((0, 20), (620, 10), top, top), image((0, 0, 0, 0.45)), parent="Play")
    yield s.entity("Bar Middle", rect((0, 0), (2, 18)), image((1, 1, 1, 0.5)), parent="Bar")
    for i in range(1, 5):
        yield s.entity(f"Mark {i}", rect((0, 0), (10, 10)), image((1, 1, 1, 1)), parent="Bar", active=False)
    yield s.entity("Cell Mark", rect((0, 0), (10, 18)), image(VIOLET), parent="Bar")
    yield s.entity("Relay Mark", rect((0, 0), (16, 18)), image(AMBER), parent="Bar")
    yield s.entity("Cells", rect((0, 40), (400, 34), top, top), words("", 24, "Center", AMBER), parent="Play")
    yield s.entity("Clock", rect((0, 72), (500, 26), top, top), words("", 16), parent="Play")
    for i in range(1, 5):
        yield s.entity(f"Player {i}", rect((24, -6 + i * 26), (420, 26), (0, 0), (0, 0)), words("", 18, "Left"), parent="Play")
    yield s.entity("Air Label", rect((24, -46), (200, 24), (0, 1), (0, 1)), words("Air", 16, "Left"), parent="Play")
    yield s.entity("Air Back", rect((24, -28), (240, 14), (0, 1), (0, 1)), image((0, 0, 0, 0.5)), parent="Play")
    yield s.entity("Air", whole.replace("size (0 0)", "size (-4 -4)"), f"  UiProgressBar {{ value 1 fill {s.guid('Air Fill')} }}", parent="Air Back")
    yield s.entity("Air Fill", whole, image((0.55, 0.85, 1, 1)), parent="Air")
    yield s.entity("Say", rect((0, 130), (900, 40), top, top), words("", 22), parent="Play")
    yield s.entity("Hint", rect((0, -90), (900, 40), (0.5, 1), (0.5, 1)), words("", 22), parent="Play")
    yield s.entity("Keys", rect((-24, -20), (560, 28), (1, 1), (1, 1)), words("WASD: go   Shift: sprint   Space: jump   E: take, give   Esc: menu", 14, "Right", (1, 1, 1, 0.65)), parent="Play")
    # The menu.
    yield s.entity("Menu", rect((0, 0), (480, 500)), image(INK), parent="Interface")
    yield s.entity("Title", rect((0, 26), (440, 52), top, top), words("Dust Relay", 40, "Center", AMBER), parent="Menu")
    yield s.entity("About", rect((0, 82), (420, 50), top, top), words("Bring the power cells to the relay before the storm arrives.", 16), parent="Menu")
    yield from field("Name Field", 146, "Your name")
    yield from button("Host", "Host a game", rect((0, 204), (400, 50), top, top), "Menu", "host")
    yield from field("Address Field", 280, "The host's address", f' onSubmit {{ target {s.guid("Interface")} method "join" }}')
    yield from button("Join", "Join it", rect((0, 334), (400, 50), top, top), "Menu", "join")
    yield from button("Alone", "Play alone", rect((0, 402), (400, 50), top, top), "Menu", "alone")
    yield s.entity("Status", rect((0, -10), (440, 30), (0.5, 1), (0.5, 1)), words("", 15, "Center", AMBER), parent="Menu")
    # Escape, and the end.
    for name, title in (("Pause", "Dust Relay"), ("End", "")):
        yield s.entity(name, rect((0, 0), (440, 260)), image(INK), parent="Interface", active=False)
        yield s.entity(f"{name} Title", rect((0, 24), (420, 44), top, top), words(title, 30, "Center", AMBER), parent=name)
        yield s.entity(f"{name} Text", rect((0, 70), (420, 30), top, top), words("", 16), parent=name)
        first = ("Resume", "Go on", "resume") if name == "Pause" else ("Again", "Play again", "again")
        yield from button(first[0], first[1], rect((0, 112), (360, 50), top, top), name, first[2])
        yield from button(f"{name} Leave", "Leave", rect((0, 178), (360, 50), top, top), name, "leave")
    yield s.entity("End Shown", active=False)


def scene(heights):
    def at(x, z, up=0.0):
        return (x, h.height_at(heights, x, z) + up, z)

    def layer(name, file, size, rough):
        return f'{{ name "{name}" texture {s.asset(f"Terrain/{file}.png")} normalMap {s.asset(f"Terrain/{file}_normal.png")} size {num(size)} roughness {num(rough)} }}'
    ground = at(0, 0)[1]
    yield s.entity("Main Camera", "  CameraComponent { mode Perspective fovYDegrees 58 farPlane 400 bloomStrength 0.3 }", s.script("follow", distance=5.4, height=1.55, speed=0.12), pos=(0, 12.5, 20), rot=look(180, -10))
    yield s.entity("Desert", f"  Terrain3D {{ asset {s.asset('Terrain/desert.terrain')} size {vec(SIDE, SIDE)} height {num(h.UP)} depth {num(h.DOWN)} layers [ {layer('Sand', 'sand', 5, 0.95)} {layer('Dust', 'dust', 6, 0.95)} {layer('Rock', 'rock', 10, 0.85)} {layer('Gravel', 'gravel', 3, 0.9)} ] blend 0.3 variation 0.16 }}",
                   "  Collider3D { shape Terrain friction 0.8 }")
    yield s.entity("Game", "  NetworkObject { movement false }", s.script("game", minutes=5))
    yield s.entity("Sun", "  Light { color (1 0.78 0.55) intensity 2.6 shadowDistance 90 }", rot=aim((-0.6, -0.55, 0.45)))
    yield s.entity("Sky", "  Environment3D { skyTop (0.5 0.42 0.38) skyHorizon (0.84 0.64 0.46) skyGround (0.6 0.42 0.3) clouds 0.5 cloudColor (0.86 0.7 0.56) ambientSky (0.68 0.56 0.48) ambientGround (0.42 0.3 0.22) ambientStrength 0.95 fogColor (0.8 0.59 0.41) fogDensity 0.013 fogOnEffects true sunGlow 0.8 }")
    yield s.entity("Post Processing", "  PostProcessing3D { ambientOcclusion 0.7 contrast 1.05 saturation 1.05 vignette 0.22 }")
    yield s.entity("Storm", '  ParticleEmitter3D { rate 160 maxParticles 4000 shape Box spawnSize (24 12 44) lifetime (1.6 2.6) speed (12 19) direction (1 0 0.22) spread 7 '
                   "startColor (0.86 0.65 0.46 0.13) endColor (0.86 0.65 0.46 0) startSize 0.5 endSize 2.4 blend Alpha }",
                   f"  AudioSource {{ clip {s.asset('Sounds/wind.wav')} volume 0.3 loop true playOnStart true }}", s.script("storm"), pos=(0, 12, 0))
    # The relay.
    yield s.entity("Relay", s.script("relay"), pos=(0, ground, 0))
    yield s.entity("Relay Base", mesh("Cylinder", METAL), "  Collider3D { shape Capsule radius 0.5 height 1 }", pos=(0, 0.2, 0), scale=(5, 0.7, 5), parent="Relay")
    yield s.entity("Relay Mast", mesh("Cylinder", DARK), pos=(0, 6, 0), scale=(0.5, 12, 0.5), parent="Relay")
    for i in range(3):
        a = math.radians(i * 120)
        yield s.entity(f"Relay Leg {i + 1}", mesh("Cylinder", METAL), pos=(math.sin(a) * 1.1, 2.6, math.cos(a) * 1.1), rot=lean(a, -22), scale=(0.18, 5.4, 0.18), parent="Relay")
    yield s.entity("Relay Dish", mesh("Sphere", METAL), pos=(0, 9.4, 0.9), rot=lean(0, 60), scale=(3.4, 0.7, 3.4), parent="Relay")
    yield s.entity("Relay Lamp", mesh("Sphere", "amber"), "  Light { kind Point color (1 0.66 0.3) intensity 60 range 26 shadows false }", pos=(0, 12.3, 0), scale=(0.7, 0.7, 0.7), parent="Relay")
    for i in range(8):
        a = math.radians(i * 45 + 22.5)
        x, z = math.sin(a) * 1.85, math.cos(a) * 1.85
        yield s.entity(f"Socket {i + 1}", mesh("Cylinder", DARK), pos=(x, 0.62, z), scale=(0.6, 0.2, 0.6), parent="Relay")
        yield s.entity(f"Charge {i + 1}", mesh("Cylinder", "cell"), pos=(x, 1, z), scale=(0.34, 0.6, 0.34), parent="Relay", active=False)
    yield s.entity("Beam", mesh("Cylinder", "amber", castShadows="false"), pos=(0, 62, 0), scale=(0.5, 100, 0.5), parent="Relay", active=False)
    # The tents.
    for i, (x, z) in enumerate(TENTS, 1):
        yield s.entity(f"Tent {i}", pos=at(x, z))
        yield s.entity(f"Tent {i} Roof", mesh("Cone", CLOTH), pos=(0, 3, 0), scale=(6.4, 1.7, 6.4), parent=f"Tent {i}")
        for k in range(4):
            a = math.radians(45 + k * 90)
            yield s.entity(f"Tent {i} Pole {k + 1}", mesh("Cylinder", DARK), pos=(math.sin(a) * 2.5, 1.1, math.cos(a) * 2.5), scale=(0.1, 2.6, 0.1), parent=f"Tent {i}")
        yield s.entity(f"Tent {i} Lamp", mesh("Sphere", "air"), "  Light { kind Point color (0.5 0.8 1) intensity 16 range 13 shadows false }", pos=(0, 1.9, 0), scale=(0.3, 0.3, 0.3), parent=f"Tent {i}")
    # Stones.
    rng, n = random.Random(8), 0
    while n < 90:
        x, z = rng.uniform(-100, 100), rng.uniform(-100, 100)
        if min(math.sqrt((x - a) ** 2 + (z - b) ** 2) for a, b in CELLS + TENTS + [(0, 0)]) < 6 or abs(x) < 4 and 0 < z < 26:
            continue
        n += 1
        size, tone = rng.uniform(0.3, 1.5), rng.uniform(0.8, 1.15)
        yield s.entity(f"Stone {n}", mesh("Sphere", (0.4 * tone, 0.25 * tone, 0.17 * tone, 0.95, 0)), pos=at(x, z, size * 0.1), rot=lean(rng.uniform(0, 6.28), rng.uniform(-25, 25)),
                       scale=(size * rng.uniform(1, 1.6), size * 0.75, size))
    yield from interface()


def lean(way, degrees):
    """Tipped by `degrees` towards `way`, in radians around."""
    half = math.radians(degrees) / 2
    return (math.cos(way) * math.sin(half), 0, -math.sin(way) * math.sin(half), math.cos(half))


# --- Sounds ---

def notes(them, seconds, each):
    rate, out = t.RATE, []
    for i in range(int(rate * seconds)):
        now, v = i / rate, 0.0
        for k, f in enumerate(them):
            at = now - k * each
            if at > 0:
                v += min(1, at * 200) * max(0, 1 - at / (seconds - k * each)) ** 2 * (math.sin(6.2831853 * f * at) + 0.25 * math.sin(12.5663706 * f * at))
        out.append(v)
    return t.wav(out)


def main() -> None:
    heights, layers = desert()
    pictures()
    s.file("Terrain/desert.terrain", h.terrain_file(heights, layers))
    spots = {"cells": ", ".join(f"vec({x}, 0, {z})" for x, z in CELLS), "tents": ", ".join(f"vec({x}, 0, {z})" for x, z in TENTS),
             "colors": ", ".join(f"vec({', '.join(num(c) for c in color)})" for color in COLORS)}
    for name, text in (("game", GAME), ("explorer", EXPLORER), ("menu", MENU)):
        s.file(f"Scripts/{name}.lua", text % spots)
    for name, text in (("follow", FOLLOW), ("storm", STORM), ("relay", RELAY)):
        s.file(f"Scripts/{name}.lua", text)
    for name, color, glow, much in (("cell", "0.35 0.2 0.8", "0.5 0.24 1", 1.5), ("amber", "1 0.7 0.35", "1 0.6 0.22", 5), ("air", "0.6 0.85 1", "0.45 0.8 1", 3)):
        s.file(f"Materials/{name}.material", f"base_color = {color}\nroughness = 0.5\nemissive = {glow}\nemissive_strength = {num(much)}\n")
    s.file("Sounds/wind.wav", t.rush(3, 6, 0.004, 0.05, lambda at: 0.72 + 0.28 * math.sin(6.2831853 * at) * math.sin(12.5663706 * at)))
    s.file("Sounds/take.wav", notes((440, 660), 0.4, 0.07))
    s.file("Sounds/bring.wav", notes((392, 523.25, 783.99), 0.9, 0.09))
    s.file("Sounds/won.wav", notes((261.63, 329.63, 392, 523.25, 659.26), 2.2, 0.16))
    s.file("Sounds/lost.wav", notes((220, 174.61, 130.81), 1.8, 0.3))
    s.font()
    s.write("Assets/Models/Explorer.glb.meta", f"ayana-meta 1\nguid {s.guid('asset', 'Models/Explorer.glb')}\n")
    prefabs()
    s.scene(*scene(heights))
    s.project("action.use = button: e, pad_x\naction.sprint = button: shift, pad_left_shoulder\naction.jump = button: space, pad_a\n")


if __name__ == "__main__":
    main()
