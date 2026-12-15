-- Raw input parity (tests/gameplay/input): the same as Driver.cs and Driver.cpp. case.json injects the keys,
-- mouse, wheel and two gamepads; this prints what scripts see, on each edge.
local function r(x: number): number return math.floor(x + 0.5) end
local function fails(fn): boolean return not pcall(fn) end

local shiftSeen = false
local stickSeen = false

function on_start(self)
    print(`parity: pads {input.pad_count()}, pad 1 {input.pad_connected(1)}, cursor visible {input.cursor_visible()}, locked {input.cursor_locked()}`)
    input.set_cursor_visible(false)
    input.set_cursor_locked(true)
    print(`parity: after set visible {input.cursor_visible()}, locked {input.cursor_locked()}`)
    input.set_cursor_visible(true)
    input.set_cursor_locked(false)
    print(`parity: names f12 {input.down("f12")}, kp_enter {input.down("kp_enter")}, page_up {input.down("page_up")}, Left_Ctrl {input.down("Left_Ctrl")}`)
    print(`parity: unknown key fails {fails(function() input.down("f13") end)}, mouse button fails {fails(function() input.mouse_down("side") end)}`)
    print(`parity: pad 5 fails {fails(function() input.pad_down("a", 5) end)}, pad button fails {fails(function() input.pad_down("z") end)}`)
    print(`parity: axis fails {fails(function() input.pad_axis("left_z") end)}, stick fails {fails(function() input.pad_stick("middle") end)}`)
end

function on_update(self, dt)
    if input.pressed("space") then
        print(`parity: space pressed, down {input.down("space")}, any {input.any_pressed()}`)
    end
    if input.released("space") then
        print(`parity: space released, down {input.down("space")}`)
    end
    if input.down("shift") and not shiftSeen then
        shiftSeen = true
        print(`parity: shift down, left_shift {input.down("left_shift")}, right_shift {input.down("right_shift")}`)
    end
    local d = input.mouse_delta()
    if d.x ~= 0 or d.y ~= 0 then
        local p = input.mouse_position()
        local w = input.mouse_world()
        print(`parity: mouse at ({r(p.x)},{r(p.y)}), delta ({r(d.x)},{r(d.y)}), world x100 ({r(w.x * 100)},{r(w.y * 100)})`)
    end
    if input.mouse_pressed("left") then
        print(`parity: mouse left pressed, down {input.mouse_down("left")}, right {input.mouse_down("right")}, any {input.any_pressed()}`)
    end
    if input.mouse_released("left") then
        print(`parity: mouse left released, down {input.mouse_down("left")}`)
    end
    local wh = input.wheel()
    if wh.x ~= 0 or wh.y ~= 0 then
        print(`parity: wheel ({r(wh.x)},{r(wh.y)})`)
    end
    if input.pad_pressed("a") then
        print(`parity: pad a pressed, any {input.pad_pressed("a")}, pad 1 {input.pad_pressed("a", 1)}, pad 2 {input.pad_pressed("a", 2)}, down {input.pad_down("a")}`)
        print(`parity: pads {input.pad_count()}, connected 1 {input.pad_connected(1)}, 2 {input.pad_connected(2)}, 3 {input.pad_connected(3)}`)
        print(`parity: rumble with no rumble support {input.rumble(0.5, 1, 0.2)}`)
    end
    if input.pad_pressed("b") then
        print(`parity: pad b pressed, pad 1 {input.pad_pressed("b", 1)}, pad 2 {input.pad_pressed("b", 2)}`)
    end
    if input.pad_released("a", 1) then
        print(`parity: pad a released, down {input.pad_down("a")}`)
    end
    if input.pad_released("b") then
        print(`parity: pad b released, pad 2 {input.pad_released("b", 2)}`)
    end
    if not stickSeen and input.pad_axis("left_x") ~= 0 then
        stickSeen = true
        local s1, s2, sa = input.pad_stick("left", 1), input.pad_stick("left", 2), input.pad_stick("left")
        print(`parity: left_x x10 any {r(input.pad_axis("left_x") * 10)}, pad 1 {r(input.pad_axis("left_x", 1) * 10)}, pad 2 {r(input.pad_axis("left_x", 2) * 10)}`)
        print(`parity: stick x10 pad 1 ({r(s1.x * 10)},{r(s1.y * 10)}), pad 2 ({r(s2.x * 10)},{r(s2.y * 10)}), any ({r(sa.x * 10)},{r(sa.y * 10)}), right ({r(input.pad_stick("right").x * 10)},{r(input.pad_stick("right").y * 10)})`)
    end
    if stickSeen and input.pad_axis("left_x", 1) == 0 and input.pad_axis("left_y", 2) == 0 then
        stickSeen = false
        print(`parity: sticks back, stick pad 1 x10 {r(input.pad_stick("left", 1).x * 10)}`)
        game.quit()
    end
end
