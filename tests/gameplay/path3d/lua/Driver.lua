-- 3D navigation parity (tests/gameplay/path3d): the same as Driver.cs and Driver.cpp. A wall stands at x 0 from z -10 to 6.
local function r(x: number): number return math.floor(x * 2 + 0.5) end
local function p(v): string return `({r(v.x)},{r(v.z)})` end
local function fails(fn): boolean return not pcall(fn) end

local map, walker, hero, stopper
local walkerDone, heroDone = false, false

function on_start(self)
    map, walker, hero, stopper = scene.find("Map"), scene.find("Walker"), scene.find("Hero"), scene.find("Stopper")
    local way = path.find(map, vec(-5, 0, 0), vec(5, 0, 0))
    print(`parity: round the wall {#way} points, last x2 {p(way[#way])}; in the open {#path.find(map, vec(-5, 0, 0), vec(-5, 0, 5))}`)
    print(`parity: to the island {path.find(map, vec(5, 0, 0), vec(15, 0, 0)) == nil}`)
    print(`parity: no mesh fails {fails(function() path.find(self, vec(0, 0, 0), vec(1, 0, 1)) end)}, speed 0 fails {fails(function() walker:walk_to(map, vec(5, 0, 0), 0) end)}`)
    print(`parity: walk to the island {walker:walk_to(map, vec(15, 0, 0), 4)}, walking {walker:walking()}`)
    print(`parity: walker goes {walker:walk_to(map, vec(4, 0, 4), 4)}, hero goes {hero:walk_to(map, vec(5, 0, 8), 3)}, stopper goes {stopper:walk_to(map, vec(-8, 0, 8), 2)}`)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 60 then
        stopper:stop_walking()
        print(`parity: stopper on its way {stopper.position.z > -7.5}, walking {stopper:walking()}`)
    end
    if f == 90 then print(`parity: stopper still {stopper.position.z < -5.5}`) end
    if not walkerDone and not walker:walking() then
        walkerDone = true
        print(`parity: walker arrived at x2 {p(walker.position)}`)
    end
    if not heroDone and not hero:walking() then
        heroDone = true
        print(`parity: hero arrived at x2 {p(hero.position)}, still {r(hero.CharacterController3D.velocity.x)}`)
    end
    if walkerDone and heroDone and f > 90 then game.quit() end
end
