-- 2D physics parity (tests/gameplay/physics): the same as Driver.cs and Driver.cpp. Bodies step at 1/60 s.
local function r(x: number): number return math.floor(x * 100 + 0.5) end
local function fails(fn): boolean return not pcall(fn) end

local ball, ground, spinner, door, weight, spring, breaker
local landed = false
local highest = -1

function on_start(self)
    ball, ground, spinner = scene.find("Ball"), scene.find("Ground"), scene.find("Spinner")
    door, weight, spring, breaker = scene.find("Door"), scene.find("Weight"), scene.find("Spring"), scene.find("Breaker")
    print(`parity: ball mass x100 {r(ball.mass)}, ground mass {ground.mass}, joints on {door.Joint2D.enabled} {breaker.Joint2D.enabled}`)
    local down = physics.cast_circle(vec(0, 8, 0), vec(0, -2, 0), 0.25)
    print(`parity: circle cast down hits {down.entity.name} at y x100 {r(down.point.y)}, normal y {r(down.normal.y)}`)
    local across = physics.cast_box(vec(20, 3, 0), vec(-20, 3, 0), vec(0.5, 0.5, 0))
    print(`parity: box cast left hits {across.entity.name}, fraction x100 {r(across.fraction)}`)
    print(`parity: nothing there {physics.cast_circle(vec(30, 30, 0), vec(31, 30, 0), 0.5) == nil}, radius 0 fails {fails(function() physics.cast_circle(vec(0, 0, 0), vec(1, 0, 0), 0) end)}`)
    print(`parity: force on the ground fails {fails(function() ground:apply_force(vec(1, 0, 0)) end)}, no contacts yet {ball:contact_count()}`)
    spinner:apply_angular_impulse(0.5)
end

function on_fixed_update(self, dt)
    spinner:apply_torque(0.1) -- keeps pushing
end

function on_update(self, dt)
    local f = game.frame()
    local c = ball:contact_with(ground)
    if c and not landed then
        landed = true
        print(`parity: ball landed by frame {f}, at x100 ({r(c.point.x)},{r(c.point.y)}), normal ({r(c.normal.x)},{r(c.normal.y)}), count {ball:contact_count()}, other {ball:contact(1).entity.name}`)
    end
    if landed and f < 150 then highest = math.max(highest, ball.position.y) end
    if f == 2 then print(`parity: frame 2 breaker joint {breaker.Joint2D.enabled}`) end
    if f == 60 then
        print(`parity: frame 60 door angle {math.floor(door:joint_angle())}, spinner turning {spinner.angular_velocity > 0}`)
        print(`parity: rope length x100 {r(weight:joint_length())}, spring length x100 {r(spring:joint_length())}, weight y x100 {r(weight.position.y)}`)
        spinner.angular_velocity = 0
        print(`parity: spinner stopped {spinner.angular_velocity}`)
    end
    if f == 150 then
        print(`parity: bounced back up {highest > 1}, breaker fell {breaker.position.y < 2}`)
        game.quit()
    end
end
