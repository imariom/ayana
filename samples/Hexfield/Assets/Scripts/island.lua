-- An island that's another one each time, and a traveler who goes four steps a turn to its gems (Hexfield, D-377, D-380).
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
