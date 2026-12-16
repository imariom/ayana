-- Character Controller 2D parity (tests/gameplay/characters): the same as Driver.cs and Driver.cpp.
local function r(x: number): number return math.floor(x * 100 + 0.5) end

local hero, rider, lift, swimmer
local offset = 0

local function show(label, e)
    local c = e.CharacterController2D
    local on = if c.onGround then c.ground.name else "nothing"
    print(`parity: {label} at x100 ({r(e.position.x)},{r(e.position.y)}) on {on}, normal x100 ({r(c.groundNormal.x)},{r(c.groundNormal.y)}), wall {c.onWall}, speed x100 ({r(e.velocity.x)},{r(e.velocity.y)})`)
end

function on_start(self)
    hero, rider, lift, swimmer = scene.find("Hero"), scene.find("Rider"), scene.find("Lift"), scene.find("Swimmer")
    lift.velocity = vec(2, 0, 0)
    local c = hero.CharacterController2D
    print(`parity: max slope {c.maxSlope}, step x100 {r(c.stepHeight)}, on ground {c.onGround}`)
end

function on_fixed_update(self, dt)
    hero.velocity = vec(5, hero.velocity.y, 0)
    swimmer.CharacterController2D.velocity = vec(2, 1, 0)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 40 then
        show("hero walking", hero)
        show("rider", rider)
        offset = rider.position.x - lift.position.x
    end
    if f == 60 then show("hero on the step", hero) end
    if f == 110 then show("hero on the slope", hero) end
    if f == 120 then
        print(`parity: rider rode along {math.abs(rider.position.x - lift.position.x - offset) < 0.01}`)
        rider.CharacterController2D.fallThrough = true
    end
    if f == 200 then
        show("hero at the wall", hero)
        show("rider dropped", rider)
        show("swimmer", swimmer)
        hero.velocity = vec(0, 8, 0)
    end
    if f == 210 then print(`parity: hero jumped {hero.position.y > 1} {hero.CharacterController2D.onGround}`) end
    if f == 290 then
        show("hero landed", hero)
        game.quit()
    end
end
