-- Pathfinding parity (tests/gameplay/path): the same as Driver.cs and Driver.cpp. A wall of solid tiles stands at
-- x 5 from y -3 to 3; the walkers go from the left of it to the right.
local function r(x: number): number return math.floor(x * 10 + 0.5) end
local function p(v): string return `({r(v.x)},{r(v.y)})` end
local function fails(fn): boolean return not pcall(fn) end

local map, walker, runner, stopper
local walkerDone, runnerDone = false, false

function on_start(self)
    map, walker, runner, stopper = scene.find("Map"), scene.find("Walker"), scene.find("Runner"), scene.find("Stopper")
    local way = path.find(map, vec(0.5, 0.5, 0), vec(9.5, 0.5, 0))
    local straight = path.find(map, vec(0.5, 0.5, 0), vec(9.5, 0.5, 0), false)
    print(`parity: diagonal path {#way} points, first x10 {p(way[1])}, last x10 {p(way[#way])}; without diagonals {#straight}`)
    print(`parity: into the wall {path.find(map, vec(0.5, 0.5, 0), vec(5.5, 0.5, 0)) == nil}, same cell {#path.find(map, vec(0.2, 0.2, 0), vec(0.8, 0.8, 0))}`)
    print(`parity: no tilemap fails {fails(function() path.find(self, vec(0, 0, 0), vec(1, 1, 0)) end)}, speed 0 fails {fails(function() walker:walk_to(map, vec(9.5, 0.5, 0), 0) end)}`)
    print(`parity: walk into the wall {walker:walk_to(map, vec(5.5, 0.5, 0), 4)}, walking {walker:walking()}`)
    print(`parity: walker goes {walker:walk_to(map, vec(9.5, 0.5, 0), 4)}, runner goes {runner:walk_to(map, vec(9.5, 2.5, 0), 3)}, stopper goes {stopper:walk_to(map, vec(9.5, -2.5, 0), 2)}`)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 30 then
        stopper:stop_walking()
        print(`parity: frame 30 stopper stopped at x10 {p(stopper.position)}, walking {stopper:walking()}`)
    end
    if f == 31 then print(`parity: frame 31 stopper still at x10 {p(stopper.position)}`) end
    if not walkerDone and not walker:walking() then
        walkerDone = true
        print(`parity: walker arrived by frame {f} at x10 {p(walker.position)}`)
    end
    if not runnerDone and not runner:walking() then
        runnerDone = true
        print(`parity: runner arrived by frame {f} near x10 {p(runner.position)}, still {r(runner.velocity.x)} {r(runner.velocity.y)}`)
    end
    if walkerDone and runnerDone then game.quit() end
end
