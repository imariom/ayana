-- 3D rotation parity (tests/gameplay/rotation3d): the same as Driver.cs and Driver.cpp. Numbers are printed x10.
local function r(x: number): number return math.floor(x * 10 + 0.5) end
local function v(p: Vec3): string return `({r(p.x)},{r(p.y)},{r(p.z)})` end
local function fails(fn): boolean return not pcall(fn) end

local ship, body

function on_start(self)
    ship, body = scene.find("Ship"), scene.find("Body")
    print(`parity: start {v(ship.rotation_3d)} forward {v(ship.forward)} right {v(ship.right)} up {v(ship.up)}`)
    ship.rotation_3d = vec(20, 40, 10)
    print(`parity: set {v(ship.rotation_3d)} rotation {r(ship.rotation)}`)
    ship.rotation = 70
    print(`parity: Z alone {v(ship.rotation_3d)} rotation {r(ship.rotation)} forward {v(ship.forward)} right {v(ship.right)} up {v(ship.up)}`)
    ship.rotation_3d = vec(90, 0, 0)
    ship.rotation = 45
    ship.rotation = 45
    print(`parity: lying flat {v(ship.rotation_3d)}`)
    ship:look_at(vec(10, 0, 0))
    print(`parity: at +X {v(ship.rotation_3d)} forward {v(ship.forward)} up {v(ship.up)}`)
    ship:look_at(vec(3, 4, -12))
    print(`parity: at a point {v(ship.rotation_3d)} forward {v(ship.forward)}`)
    ship:look_at(vec(0, -5, 0))
    print(`parity: straight down forward {v(ship.forward)} up {v(ship.up)}`)
    ship:look_at(vec(0, 0, -5), vec(1, 0, 0))
    print(`parity: its top to +X {v(ship.rotation_3d)} up {v(ship.up)}`)
    ship:look_at(ship.position)
    print(`parity: at itself {v(ship.rotation_3d)}, no up fails {fails(function() ship:look_at(vec(1, 0, 0), vec(0, 0, 0)) end)}`)

    local turret, gun = scene.find("Turret"), scene.find("Gun")
    gun:set_parent(turret)
    gun.rotation_3d = vec(30, 0, 0)
    print(`parity: under a turned parent {v(gun.rotation_3d)} forward {v(gun.forward)}`)
    gun:look_at(vec(5, 1, 9))
    print(`parity: it looks at +Z, forward {v(gun.forward)} up {v(gun.up)}`)
    turret.rotation_3d = vec(0, 0, 0)
    print(`parity: its parent turned back, forward {v(gun.forward)}`)

    body.rotation_3d = vec(30, -50, 10)
    body.angular_velocity = 90
end

function on_update(self, dt)
    if game.frame() == 60 then
        local a = body.rotation_3d
        print(`parity: the body keeps x {r(a.x)} y {r(a.y)} and turned {a.z > 80 and a.z < 120}`)
        game.quit()
    end
end
