#!/usr/bin/env python3
"""Writes the Hexfield sample (TODO 6.4 and 6.7, D-377, D-380): an island that's another one each time, on a board of hexagons or of diamonds, and a
traveler who goes four steps a turn to find its gems.

    python tools/samples/gen_hexfield.py

Writes samples/Hexfield/. Run it again after changing something here; the output is the same every time.
"""

import math
import random

from kit import Sample, png, rect, vec, words

s = Sample("Hexfield")
SIDE = 9  # how much of a block's side shows, in pixels

# The grounds, by their place in the picture: a top and the side under it.
GROUNDS = [((112, 178, 92), (138, 100, 70)), ((132, 194, 100), (138, 100, 70)), ((232, 208, 142), (196, 164, 108)), ((78, 150, 206), (58, 116, 176)), ((92, 166, 216), (58, 116, 176))]


class Hexagon:
    """A cell with a point on top, 32 by 37 pixels."""
    name, wide, high, foot = "hex", 32, 37, 13

    @staticmethod
    def within(x, y, inset=0.0):
        dx, dy = abs(x - 16), abs(y - 18.5)
        return dx <= 16 - inset and dy <= (18.5 - inset) * (1 - dx / (2 * (16 - inset) + 1e-6)) + 0.01


class Diamond:
    """An isometric cell, 32 by 16 pixels."""
    name, wide, high, foot = "iso", 32, 16, 5

    @staticmethod
    def within(x, y, inset=0.0):
        return abs(x - 16) / 16 + abs(y - 8) / 8 <= 1.02 - inset / 9


def grounds(cell) -> bytes:
    noise = [[random.Random(x * 97 + y * 1013).random() for x in range(32)] for y in range(64)]

    def pixel(px, y):
        kind, x = px // 32, px % 32
        top, side = GROUNDS[kind]
        water = kind >= 3
        y -= 3 if water else 0  # it lies lower
        if cell.within(x + 0.5, y + 0.5):
            if water:
                wave = y % 7 == 3 and (x // 5 + y // 7 + kind) % 3 == 0
                return tuple(min(255, c + (36 if wave else 0)) for c in top) + (255,)
            k = 1.1 if not cell.within(x + 0.5, y + 0.5, 1.6) and y < cell.high / 2 else 0.94 if noise[y % 64][x] < 0.14 else 1.0
            return tuple(min(255, int(c * k)) for c in top) + (255,)
        for down in range(1, SIDE + 1 - (3 if water else 0)):  # below its edge: the side, darker to the right
            if y - down >= 0 and cell.within(x + 0.5, y - down + 0.5):
                k = (1.0 if x < 16 else 0.82) * (0.9 if noise[y % 64][x] < 0.2 else 1.0)
                return tuple(int(c * k) for c in side) + (255,)
        return (0, 0, 0, 0)
    return png(32 * len(GROUNDS), cell.high + SIDE, pixel)


def marks(cell) -> bytes:
    """Where one can go; the chosen cell; and one that's see-through, for the water that can't be walked on."""
    def pixel(px, y):
        kind, x = px // 32, px % 32
        if kind == 2 or not cell.within(x + 0.5, y + 0.5, 1.5):
            return (0, 0, 0, 0)
        edge = not cell.within(x + 0.5, y + 0.5, 3.2)
        return (255, 244, 170, 235 if edge else 70) if kind == 0 else (255, 255, 255, 255 if edge else 120)
    return png(96, cell.high, pixel)


HIGH = 58  # of the things that stand on a cell


def thing(cell, kinds) -> bytes:
    """Some of a mountain, a pine, a round tree, a gem and the traveler, each with its foot in the middle of its cell."""
    def shade(c, k):
        return tuple(max(0, min(255, int(v * k))) for v in c) + (255,)

    def pixel(px, y):
        kind, x = kinds[px // 32], px % 32 + 0.5
        up = HIGH - cell.foot - y - 0.5  # above the ground
        dx = x - 16
        ground = (dx / 11) ** 2 + (up / (11 * cell.high / cell.wide)) ** 2 < (1 if kind < 3 else 0.35)
        shadow = (30, 50, 40, 90) if ground else (0, 0, 0, 0)
        if kind == 0:
            for cx, tall, half in ((-3, 31, 11), (6, 20, 8.5)):
                e = (dx - cx) / half
                if -4 * (1 - e * e) < up < tall * (1 - abs(e)) and abs(e) < 1:
                    snow = up > tall * 0.62 + 2 * math.sin(x * 1.9)
                    return shade((240, 244, 250) if snow else (146, 146, 160), 1.0 if dx < cx + 1.5 * math.sin(up * 0.7) else 0.76)
        elif kind == 1:
            for low, tall, half in ((18, 16, 6), (11, 16, 8), (4, 15, 10)):
                if low <= up < low + tall and abs(dx) < half * (1 - (up - low) / tall):
                    return shade((58, 130, 96), 1.12 if dx < -1 else 0.88)
            if 0 <= up < 6 and abs(dx) < 1.8:
                return shade((110, 76, 56), 1)
        elif kind == 2:
            for cx, cy, r in ((-3, 17, 7.5), (5, 15, 6.5), (1, 23, 6.5)):
                if (dx - cx) ** 2 + (up - cy) ** 2 < r * r:
                    return shade((104, 176, 84), 1.14 if up - cy - (dx - cx) > 1 else 0.9)
            if 0 <= up < 12 and abs(dx) < 1.9:
                return shade((120, 84, 60), 1)
        elif kind == 3:
            e = abs(dx) / 6.5 + abs(up - 13) / 9
            if e < 1:
                return shade((255, 130, 160) if dx + (up - 13) * 0.3 < 0 else (214, 70, 116), 1.25 if e < 0.35 else 1.0)
        else:
            if (dx * dx + (up - 25) ** 2) < 26:  # head, with a hat over it
                return shade((250, 214, 176) if up < 27 else (86, 58, 120), 1.0 if dx < 2 else 0.86)
            if 27.5 <= up < 29.5 and abs(dx) < 8.5:
                return shade((86, 58, 120), 1.15)
            if 3 <= up < 21 and abs(dx) < 3.5 + (21 - up) * 0.28:
                return shade((222, 92, 72) if up < 17 else (246, 200, 92), 1.0 if dx < 2 else 0.84)
            if 0 <= up < 3 and 1 < abs(dx) < 5:
                return shade((70, 48, 52), 1)
        return shadow
    return png(32 * len(kinds), HIGH, pixel)


def things(cell) -> bytes:
    return thing(cell, (0, 1, 2, 3))


class Middle(Hexagon):
    foot = HIGH // 2  # a sprite's place is its middle


GAME = """-- An island that's another one each time, and a traveler who goes four steps a turn to its gems (Hexfield, D-377, D-380).
-- The rules know nothing of the board's shape: cell_neighbor says which cells are next to one, six on hexagons and four on diamonds.
properties = { seed = 3 }

local WIDE, HIGH, STEPS, GEMS = 24, 15, 4, 5
local GRASS, SAND, WATER = 0, 2, 3 -- in the picture of the grounds; two of each but the sand
local MOUNTAIN, PINE, TREE, GEM = 0, 1, 2, 3 -- in the picture of the things
local MARK, CHOSEN, CLEAR = 0, 1, 2

local boards, now = {}, 1 -- the two boards, with the same island on them
local traveler, here
local gems, reach = {}, {} -- by cell: true, and how many steps away it is
local alone, waited = false, 0 -- whether the traveler finds the way without the player

-- For others to read.
turns, found, islands = 0, 0, 0

local function key(x, y) return y * 1000 + x end

local function is_land(x, y)
    if x < 0 or y < 0 or x >= WIDE or y >= HIGH then return false end
    local mark = levels.get("island", x, y)
    return mark == "." or mark == ","
end

-- Every cell that can be walked to, with its steps: outwards from the first, one step at a time.
local function walk_out(board, from, most)
    local steps, edge = { [key(from.x, from.y)] = 0 }, { from }
    for n = 1, most do
        local further = {}
        for _, cell in edge do
            for side = 1, now == 1 and 6 or 4 do
                local to = board:cell_neighbor(cell.x, cell.y, side)
                local k = key(to.x, to.y)
                if not steps[k] and is_land(to.x, to.y) then
                    steps[k] = n
                    table.insert(further, to)
                end
            end
        end
        if #further == 0 then break end
        edge = further
    end
    return steps
end

local function show_reach()
    local board = boards[now]
    reach = walk_out(board, here, STEPS)
    board:clear_tiles("Marks")
    for k, n in reach do
        if n > 0 then board:set_tile(k % 1000, k // 1000, MARK, "Marks") end
    end
    ui.set_text("Status", string.format("Island %d     Turn %d     Gems %d / %d", properties.seed, turns, found, GEMS))
end

-- Height from smooth noise, lower towards the edge, so that there's sea all around.
local function make_plan(seed)
    levels.start("island", WIDE, HIGH, seed, "~")
    for y = 0, HIGH - 1 do
        for x = 0, WIDE - 1 do
            local ax, ay = (x + 0.5) / WIDE * 2 - 1, (y + 0.5) / HIGH * 2 - 1
            local height = levels.noise_at(x, y, seed, 7, 3) + 0.3 - 0.62 * math.max(ax * ax, ay * ay) - 0.12 * (ax * ax + ay * ay)
            local mark = "~"
            if height > 0.72 then mark = "^" elseif height > 0.38 then mark = "." elseif height > 0.3 then mark = "," end
            if mark == "." and levels.noise_at(x, y, seed + 1000, 4, 2) > 0.56 and levels.random("island") < 0.7 then mark = "t" end
            levels.set("island", x, y, mark)
        end
    end
end

local function lay(board)
    for _, layer in { "Ground", "Solid", "Marks" } do board:clear_tiles(layer) end
    for y = 0, HIGH - 1 do
        for x = 0, WIDE - 1 do
            local mark = levels.get("island", x, y)
            local other = (x * 7 + y * 13) % 5 < 2 and 1 or 0 -- a little change from cell to cell
            if mark == "~" then
                board:set_tile(x, y, WATER + other, "Ground")
                board:set_tile(x, y, CLEAR, "Shore") -- the marks' see-through picture: only there to be solid
            else
                board:set_tile(x, y, mark == "," and SAND or GRASS + other, "Ground")
                if mark == "^" then board:set_tile(x, y, MOUNTAIN, "Solid") end
                if mark == "t" then board:set_tile(x, y, PINE + other, "Solid") end
            end
        end
    end
end

local function place_gems()
    for _, board in boards do
        board:clear_tiles("Gems")
        for k in gems do board:set_tile(k % 1000, k // 1000, GEM, "Gems") end
    end
end

local function stand()
    local board = boards[now]
    for i, b in boards do b.active = i == now end
    traveler.position = board:cell_center(here.x, here.y)
    local middle = (board:cell_center(0, 0) + board:cell_center(WIDE - 1, HIGH - 1)) / 2
    local camera_object = scene.find("Camera")
    camera_object.position = vec(middle.x, middle.y - 0.3, 0)
    camera_object.CameraComponent.viewHeight = now == 1 and 15.2 or 12.4
end

-- One with enough land for the traveler and all the gems, on both boards. Looking for it takes a while on a slow computer, so it stops at each
-- yield, and goes on in the next frame.
local function new_island(seed)
    while true do
        make_plan(seed)
        coroutine.yield()
        local best, land = nil, nil
        for _ = 1, 12 do
            local cell = levels.pick("island", ".")
            if not cell then break end
            now = 1
            local steps = walk_out(boards[1], cell, 200)
            now = 2 -- four neighbors: what can be reached so can be reached on hexagons too
            local fewer, both = walk_out(boards[2], cell, 200), {}
            for k, n in fewer do
                if steps[k] and n > 5 then table.insert(both, k) end
            end
            table.sort(both) -- pairs of a table come in no order, and the same seed has to give the same island
            if not land or #both > #land then best, land = cell, both end
            coroutine.yield()
        end
        if land and #land >= 45 then
            here, gems = best, {}
            local left = GEMS
            while left > 0 do
                local k = land[levels.random_int("island", 1, #land)]
                if not gems[k] then gems[k], left = true, left - 1 end
            end
            break
        end
        seed += 1
    end
    for _, board in boards do
        lay(board)
        coroutine.yield()
    end
    properties.seed, turns, found = seed, 0, 0
    islands += 1
    place_gems()
    print("Island " .. seed)
end

local making -- while an island is made

local function start(seed, shape)
    making = coroutine.create(function()
        new_island(seed)
        now = shape
        stand()
        show_reach()
        ui.show("Done", false)
    end)
end

function on_start(self)
    boards = { scene.find("Hexagons"), scene.find("Diamonds") }
    traveler = scene.find("Traveler")
    start(properties.seed, 1)
end

local function go(cell)
    local board = boards[now]
    turns += 1
    board:clear_tiles("Marks")
    board:set_tile(cell.x, cell.y, CHOSEN, "Marks")
    traveler:walk_to(board, board:cell_center(cell.x, cell.y), 5)
    here = cell
end

-- Towards the nearest gem: as far along the way there as one turn goes.
local function next_step()
    local board = boards[now]
    local steps, nearest = walk_out(board, here, 200), nil
    for k in gems do
        if not nearest or steps[k] < steps[nearest] or steps[k] == steps[nearest] and k < nearest then nearest = k end
    end
    if not nearest then return end
    local way = path.find(board, traveler.position, board:cell_center(nearest % 1000, nearest // 1000))
    return board:cell_at(way[math.min(#way, STEPS)])
end

local arrived = true

function on_update(self, dt)
    if input.pressed("a") then alone = not alone end
    if making then
        local fine, wrong = coroutine.resume(making)
        if not fine then error(wrong) end
        if coroutine.status(making) == "dead" then making = nil end
        return
    end
    if input.pressed("n") then
        traveler:stop_walking()
        arrived = true
        return start(properties.seed + 1, now)
    end
    if traveler:walking() then
        arrived = false
        -- A gem that's walked over is found, too.
        local at = boards[now]:cell_at(traveler.position)
        local k = key(at.x, at.y)
        if gems[k] and vector.magnitude(boards[now]:cell_center(at.x, at.y) - traveler.position) < 0.3 then
            gems[k] = nil
            found += 1
            place_gems()
        end
        return
    end
    if not arrived then
        arrived, waited = true, 0
        local k = key(here.x, here.y)
        if gems[k] then
            gems[k] = nil
            found += 1
            place_gems()
        end
        show_reach()
        if found == GEMS then
            ui.set_text("Done", "All gems in " .. turns .. " turns. N: another island")
            ui.show("Done", true)
            print("All gems in " .. turns .. " turns")
        end
    end
    if input.pressed("tab") then -- the same island on the other board
        now = 3 - now
        stand()
        show_reach()
    end
    waited += dt
    if alone then
        if waited > 0.4 then
            local cell = next_step()
            if cell then go(cell) end
        end
    elseif input.mouse_pressed("left") then
        local cell = boards[now]:cell_at(input.mouse_world())
        if (reach[key(cell.x, cell.y)] or 0) > 0 then go(cell) end
    end
end
"""


def main() -> None:
    def layer(name, cell, sheet, count, size, order, offset=0.0, sort="", solid=False):
        """`size`: the picture's height in pixels. A cell is one unit wide, 32 pixels."""
        return (f'{{ name "{name}" sortingLayer "{sort}" order {order} collision {str(solid).lower()} tileset {s.asset(f"Tiles/{cell.name}-{sheet}.png")} columns {count} rows 1 tileWidth 32 tileHeight {size} '
                f"tileSize {vec(1, size / 32)} tileOffset {vec(0, offset)} }}")

    def board(name, cell, grid, active):
        layers = [layer("Ground", cell, "ground", len(GROUNDS), cell.high + SIDE, 0, -SIDE / 32), layer("Shore", cell, "marks", 3, cell.high, 1, solid=True), layer("Marks", cell, "marks", 3, cell.high, 2),
                  layer("Solid", cell, "things", 4, HIGH, 0, sort="Standing", solid=True), layer("Gems", cell, "things", 4, HIGH, 1, sort="Standing")]
        return s.entity(name, f"  Tilemap {{ tileset {s.asset(f'Tiles/{cell.name}-ground.png')} columns {len(GROUNDS)} rows 1 grid {grid} layers [ {' '.join(layers)} ] }}", active=active)
    s.scene(
        s.entity("Camera", "  CameraComponent { mode Orthographic2D viewHeight 15.2 pixelPerfect false }", tag="MainCamera"),
        s.entity("Sea", f"  Shape2D {{ kind Rectangle size (400 400) color {vec(0.2, 0.42, 0.64, 1)} order -10 }}"),
        board("Hexagons", Hexagon, "Hexagonal", True),
        board("Diamonds", Diamond, "Isometric", False),
        s.entity("Traveler", f"  SpriteRenderer {{ texture {s.asset('Tiles/traveler.png')} pixelsPerUnit 32 sortingLayer \"Standing\" order 2 }}"),
        s.entity("Game", s.script("island", seed=3)),
        s.entity("Interface", "  UiCanvas { resolution (1280 720) order 0 }"),
        s.entity("Status", rect((0, 28), (800, 40), (0.5, 0)), words("", 24), parent="Interface"),
        s.entity("Hint", rect((0, -26), (1100, 40), (0.5, 1)), words("Click a yellow cell to go there     N: another island     Tab: hexagons or diamonds     A: let it go by itself", 17), parent="Interface"),
        s.entity("Done", rect((0, 72), (800, 50), (0.5, 0)), words("", 30, color=(1, 0.95, 0.6, 1)), parent="Interface", active=False),
    )
    s.file("Scripts/island.lua", GAME)
    for cell in (Hexagon, Diamond):
        for name, make in (("ground", grounds), ("marks", marks), ("things", things)):
            s.file(f"Tiles/{cell.name}-{name}.png", make(cell))
    s.file("Tiles/traveler.png", thing(Middle, (4,)))
    s.font()
    s.project("sorting_layer.Default = order\nsorting_layer.Standing = y\n")


if __name__ == "__main__":
    main()
