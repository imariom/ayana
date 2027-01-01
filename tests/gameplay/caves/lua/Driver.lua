-- A terrain with a cave, asked by scripts (tests/gameplay/caves): the same as Driver.cs and Driver.cpp.
local ground
local frames = 0

local function under(x: number, y: number, z: number): string
    local p = ground:terrain_point(vec(x, y, z))
    return if p then string.format("%.1f", p.y) else "none"
end

local function meets(from: vector, to: vector): string
    local hit = physics.raycast_3d(from, to)
    return if hit then string.format("%.1f", vector.magnitude(hit.point - from)) else "nothing"
end

function on_start(self)
    ground = scene.find("Ground")
end

function on_update(self, dt)
    frames += 1
    if frames == 5 then
        print(`parity: on the hill {under(0, 20, 0)}, in the cave {under(0, 0, 0)}, beside it {under(0, 0, 12)}, in the hole {under(20.5, 20, 20.5)}`)
        print(`parity: on the hill {ground:terrain_layer(vec(0, 5, 0))}, in the cave {ground:terrain_layer(vec(0, -2, 0))}`)
        print(`parity: down on the hill {meets(vec(0, 20, 0), vec(0, -20, 0))}, in the cave {meets(vec(0, 0, 0), vec(0, -20, 0))}, along it {meets(vec(0, 0, 0), vec(30, 0, 0))}, through the hole {meets(vec(20.5, 20, 20.5), vec(20.5, -20, 20.5))}`)
        ground.Terrain3D.caveWalls = "Moss"
        print(`parity: now {ground:terrain_layer(vec(0, -2, 0))}`)
    end
    if frames == 10 then game.quit() end
end
