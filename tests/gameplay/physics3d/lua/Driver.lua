-- 3D physics parity (tests/gameplay/physics3d): the same as Driver.cs and Driver.cpp. Bodies step at 1/60 s; numbers are x100.
local function r(x: number): number return math.floor(x * 100 + 0.5) end
local function v(p: Vec3): string return `({r(p.x)},{r(p.y)},{r(p.z)})` end
local function fails(fn): boolean return not pcall(fn) end
local ball, crate, floor

function on_start(self)
    ball, crate, floor = scene.find("Ball"), scene.find("Crate"), scene.find("Floor")
    print(`parity: masses {r(ball.mass)} {r(crate.mass)} {floor.mass}, gravity {v(physics.gravity_3d())}`)
    local hit = physics.raycast_3d(vec(0, 10, 0), vec(0, -10, 0), ball)
    print(`parity: ray down past the ball hits {hit.entity.name} at {v(hit.point)}, normal {v(hit.normal)}`)
    print(`parity: with triggers {physics.raycast_3d(vec(0, 10, 0), vec(0, -10, 0), ball, -1, true).entity.name}, nothing up there {physics.raycast_3d(vec(0, 10, 0), vec(0, 20, 0)) == nil}`)
    local fat = physics.cast_sphere(vec(-10, 0.6, 0), vec(10, 0.6, 0), 0.5)
    print(`parity: sphere cast hits {fat.entity.name}, fraction {r(fat.fraction)}`)
    print(`parity: near the crate {#physics.overlap_sphere(vec(4, 1, 0), 0.4)}, in a box {#physics.overlap_box_3d(vec(2, 1, 0), vec(6, 1, 1), vec(0, 0, 0), crate)}`)
    print(`parity: force on the floor fails {fails(function() floor:apply_force(vec(1, 0, 0)) end)}, radius 0 fails {fails(function() physics.cast_sphere(vec(0, 0, 0), vec(1, 0, 0), 0) end)}`)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 90 then
        local c = ball:contact_with(floor)
        print(`parity: frame 90 ball at {v(ball.position)}, contacts {ball:contact_count()}, normal {v(c.normal)}`)
        crate:apply_impulse(vec(2, 3, 0))
        print(`parity: crate pushed to {v(crate.velocity)}`)
        crate.angular_velocity_3d = vec(0, 90, 0)
        print(`parity: crate turning {v(crate.angular_velocity_3d)}`)
        physics.set_gravity_3d(vec(0, 0, 0))
        ball.velocity = vec(0, 1, 0)
    end
    if f == 150 then
        print(`parity: frame 150 ball y {r(ball.position.y)}, crate turned {math.floor(crate.rotation_3d.y / 10 + 0.5) * 10}, gravity {v(physics.gravity_3d())}`)
        game.quit()
    end
end

function on_fixed_update(self, dt)
    if game.frame() > 120 then ball:apply_torque_3d(vec(0, 0, 0.1)) end
end
