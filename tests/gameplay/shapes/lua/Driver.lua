-- Shapes parity (tests/gameplay/shapes): the same as Driver.cs and Driver.cpp. The track starts at x 10 and is scaled 2: from
-- (10, 0) to (16, 0), then up to (16, 8).
local function r(x: number): number return math.floor(x * 100 + 0.5) end
local function fails(fn): boolean return not pcall(fn) end
local function p(v): string return `({r(v.x)},{r(v.y)})` end

local track, ring, ground, ball, window, drop

function on_start(self)
    track, ring, ground, ball = scene.find("Track"), scene.find("Ring"), scene.find("Ground"), scene.find("Ball")
    print(`parity: length x100 {r(track:path_length())}, at 9 {p(track:path_position(9))} going {p(track:path_direction(9))}, past the end {p(track:path_position(99))}, before the start {p(track:path_position(-5))}`)
    print(`parity: nearest to (12,-3) x100 {r(track:path_nearest(vec(12, -3, 0)))}, to (20,5) x100 {r(track:path_nearest(vec(20, 5, 0)))}`)
    print(`parity: around a rectangle x100 {r(ring:path_length())}, at 5 {p(ring:path_position(5))}, once round and 5 {p(ring:path_position(17))}`)
    track:add_path_point(vec(10, 8, 0))
    print(`parity: points {track:path_points()}, the last {p(track:path_point(4))}, length x100 {r(track:path_length())}`)
    track:set_path_point(2, vec(20, 0, 0))
    track:remove_path_point(3)
    print(`parity: points {track:path_points()}, the second {p(track:path_point(2))}, the third {p(track:path_point(3))}`)
    print(`parity: point 0 fails {fails(function() track:path_point(0) end)}, point 4 fails {fails(function() track:set_path_point(4, vec(0, 0, 0)) end)}, a rectangle's points fail {fails(function() ring:path_points() end)}, no shape fails {fails(function() self:path_length() end)}`)
    track:clear_path()
    print(`parity: cleared {track:path_points()}, its length fails {fails(function() track:path_length() end)}`)
    track:add_path_point(vec(0, 0, 0), true)
    track:add_path_point(vec(4, 4, 0), true)
    track:add_path_point(vec(8, 0, 0), true)
    print(`parity: a curve is longer than its corners {track:path_length() > 11.32}, at its middle going {p(track:path_direction(track:path_length() / 2))}`)
    ring.Shape2D.rounding = 0.5
    print(`parity: rounded corners make it shorter, x100 {r(ring:path_length())}`)
    window, drop = scene.find("Window"), scene.find("Drop")
    track:set_path_width(2, 2.5)
    track:set_path_width(3, -1)
    print(`parity: widths x100 {r(track:path_width(1))}, {r(track:path_width(2))}, {r(track:path_width(3))}, point 4 fails {fails(function() track:path_width(4) end)}`)
    ring.Shape2D.gradientAngle = 45
    print(`parity: the gradient's direction {r(ring.Shape2D.gradientAngle)}, a hole {window.Shape2D.hole}`)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 60 then
        print(`parity: frame 60 ball on the ground at y x100 {r(ball.position.y)}`)
        print(`parity: frame 60 the drop rests in the hole at y x100 {r(drop.position.y)}`)
        window.local_position = vec(0, -2, 0) -- now open at the bottom
        ground:set_path_point(3, vec(4, 3, 0))
        ground:set_path_point(4, vec(-4, 3, 0))
        ball.position = vec(0, 5, 0)
    end
    if f == 140 then
        print(`parity: frame 140 the ground rose, ball at y x100 {r(ball.position.y)}`)
        print(`parity: frame 140 the drop fell out {drop.position.y < -4}`)
        game.quit()
    end
end
