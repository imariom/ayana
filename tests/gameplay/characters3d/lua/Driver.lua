-- 3D character parity (tests/gameplay/characters3d): the same as Driver.cs and Driver.cpp. Numbers are x10.
local function r(x: number): number return math.floor(x * 10 + 0.5) end
local function v(p: Vec3): string return `({r(p.x)},{r(p.y)},{r(p.z)})` end
local hero, rider, lift

local function state(e): string
    local c = e.CharacterController3D
    return `{e.name} at {v(e.position)} moving {v(e.velocity)} ground {c.onGround} {if c.ground then c.ground.name else "-"} wall {c.onWall}`
end

function on_start(self)
    hero, rider, lift = scene.find("Hero"), scene.find("Rider"), scene.find("Lift")
    print(`parity: start {state(hero)}`)
end

function on_fixed_update(self, dt)
    local f = game.frame()
    if f < 30 then return end
    local speed = if f < 210 then 3 else 0
    hero.velocity = vec(speed, hero.velocity.y, 0)
    lift.position += vec(0, if f < 90 then 0.02 else 0, 0.01)
end

function on_update(self, dt)
    local f = game.frame()
    hero.rotation_3d = vec(0, f * 3, 0)
    if f == 29 or f == 60 or f == 200 then print(`parity: frame {f} {state(hero)}`) end
    if f == 100 then print(`parity: frame 100 {state(rider)}`) end
    if f == 220 then hero.velocity = vec(0, 5, 0) end
    if f == 235 then print(`parity: jumping {hero.position.y > 1.6} {hero.CharacterController3D.onGround}`) end
    if f == 290 then
        print(`parity: landed {state(hero)}, turned {r(hero.rotation_3d.y)}`)
        game.quit()
    end
end
