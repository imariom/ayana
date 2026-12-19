-- Weather over the pixel world (Sandfall, D-298): sand pours from three spouts, water runs into the lake, and every few
-- seconds a tree catches fire. Cells are painted with paint_cells and read with pixel_at, in world units.
local t, lit = 0, 0
local trees = nil

-- The wood in the world, found once: a point on each tree, from the left.
local function findTrees(world)
    local found, last = {}, -10
    for x = 1, 63, 0.5 do
        for y = 40, 10, -0.5 do
            if world:pixel_at(vec(x, y, 0)) == "wood" then
                if x - last > 3 then table.insert(found, vec(x, y, 0)) end
                last = x
                break
            end
        end
    end
    return found
end

local pour = 0

function on_update(self, dt)
    t = t + dt
    if not trees or #trees == 0 then trees = findTrees(self) end
    -- The spouts pour at the world's own pace, 60 times a second, however fast the frames come.
    pour = pour + dt
    while pour >= 1 / 60 do
        pour = pour - 1 / 60
        for i, x in ipairs({ 10, 24, 52 }) do
            self:paint_cells(vec(x + math.sin(t * 1.7 + i) * 2, 62, 0), 0.15, "sand")
        end
        if t % 8 < 4 then self:paint_cells(vec(40 + math.sin(t) * 3, 60, 0), 0.25, "water") end
    end
    if lit < #trees and t > 3 + lit * 5 then
        lit = lit + 1
        self:paint_cells(trees[lit], 0.6, "fire")
    end
end
