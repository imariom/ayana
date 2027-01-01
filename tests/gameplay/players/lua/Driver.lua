-- Players parity (tests/gameplay/players): the same as Driver.cs and Driver.cpp. Prints whenever who moves, or how, changes.
local function r(x: number): number return math.floor(x * 100 + 0.5) end
local function v(p): string return `({r(p.x)},{r(p.y)})` end
local function fails(fn): boolean return not pcall(fn) end

local last, frames = "", 0

function on_start(self)
    print(`parity: at first '{input.devices(1)}', '{input.devices(2)}', '{input.devices(4)}'`)
    print(`parity: player 5 fails {fails(function() input.action_down("jump", 5) end)}, 0 fails {fails(function() input.devices(0) end)}, a wheel fails {fails(function() input.set_devices(1, "wheel") end)}`)
end

function on_update(self, dt)
    frames += 1
    local now = `1 {v(input.action_vector("move", 1))} 2 {v(input.action_vector("move", 2))} anyone {v(input.action_vector("move"))} sideways {r(input.axis("horizontal", 2))}`
    if now ~= last then print(`parity: {now}`) end
    last = now
    for player = 1, 2 do
        if input.action_pressed("jump", player) then print(`parity: {player} jumps, down {input.action_down("jump", player)}`) end
        if input.action_released("jump", player) then print(`parity: {player} lands`) end
    end
    if input.last_device() ~= "" then print(`parity: on {input.last_device()}`) end
    if frames == 42 then
        input.set_devices(1, "keyboard_left")
        input.set_devices(2, "Keyboard_Right, pad1")
        print(`parity: now '{input.devices(1)}', '{input.devices(2)}'`)
    end
    if input.last_device() == "pad1" then
        input.set_devices(1, "pad2")
        input.set_devices(2, "")
        print(`parity: joined '{input.devices(1)}', '{input.devices(2)}'`)
    end
    if frames == 100 then game.quit() end
end
