-- Input actions parity (tests/gameplay/actions): the same as Driver.cs and Driver.cpp. Run 1 reads the project's
-- actions, then acts as a controls menu: it waits for a key and rebinds jump to it. game.restart() reloads the save
-- data; run 2 finds the rebind and resets it.
local function r(x: number): number return math.floor(x * 100 + 0.5) end
local function fails(fn): boolean return not pcall(fn) end

local runs = 0
local lastMove = ""
local rebound = false

function on_start(self)
    runs = save.get("runs", 0) + 1
    save.set("runs", runs)
    print(`parity: run {runs}`)
    if runs == 1 then
        input.reset_bindings()
        print(`parity: jump has {input.binding_count("jump")}: {input.binding("jump", 1)}, {input.binding("jump", 2)}, slot 3 '{input.binding("jump", 3)}'`)
        print(`parity: has move {input.has_action("move")}, nope {input.has_action("nope")}, steer 1 {input.binding("steer", 1)}, move 1 {input.binding("move", 1)}`)
        input.rebind("jump", 3, "Mouse_Right")
        print(`parity: added {input.binding_count("jump")}: {input.binding("jump", 3)}`)
        input.rebind("jump", 3, "")
        print(`parity: removed {input.binding_count("jump")}`)
        print(`parity: two keys fail {fails(function() input.rebind("jump", 1, "a/d") end)}, slot 0 fails {fails(function() input.rebind("jump", 0, "k") end)}, slot 4 fails {fails(function() input.rebind("jump", 4, "k") end)}`)
        print(`parity: unknown action fails {fails(function() input.rebind("nope", 1, "k") end)}, down too {fails(function() input.action_down("nope") end)}`)
        print(`parity: vector of a button fails {fails(function() input.action_vector("jump") end)}, axis of a vector fails {fails(function() input.axis("move") end)}`)
        print(`parity: stick on an axis fails {fails(function() input.rebind("steer", 1, "pad_left_stick") end)}, reserved save key fails {fails(function() save.set("@input.jump", "x") end)}`)
    else
        print(`parity: jump after restart {input.binding("jump", 1)}, {input.binding("jump", 2)}`)
        input.reset_bindings("jump")
        print(`parity: reset {input.binding("jump", 1)}`)
    end
end

function on_update(self, dt)
    if runs == 2 then
        game.quit()
        return
    end
    if input.action_pressed("jump") then print(`parity: jump pressed at {r(game.time()) // 10} tenths, down {input.action_down("jump")}`) end
    if input.action_released("jump") then print(`parity: jump released, down {input.action_down("jump")}`) end
    if input.action_pressed("fire") then print(`parity: fire pressed, axis {input.action_axis("fire")}`) end
    local m = input.action_vector("move")
    local move = `({r(m.x)},{r(m.y)}) horizontal {r(input.axis("horizontal"))} vertical {r(input.action_axis("vertical"))}`
    if move ~= lastMove then
        lastMove = move
        print(`parity: move x100 {move}`)
    end
    if not rebound and game.time() >= 1.0 then
        local key = input.last_pressed()
        if key ~= "" then
            rebound = true
            input.rebind("jump", 1, key)
            print(`parity: rebound jump to {input.binding("jump", 1)}, has {input.binding_count("jump")}, save hides it {save.get("@input.jump") == nil}`)
        end
    end
    if game.time() >= 1.7 then game.restart() end
end
