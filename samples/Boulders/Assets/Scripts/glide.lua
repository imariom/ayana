-- Glides low through the valley in a wide loop (Boulders, D-289): rocks pass close by, in full detail, and far ones
-- stand on the horizon in a few clusters each.
local t = 0
function on_update(self, dt)
    t = t + dt * 0.04
    local r = 60
    local x, z = math.cos(t) * r, math.sin(t * 2) * r * 0.5
    local nx, nz = math.cos(t + 0.1) * r, math.sin((t + 0.1) * 2) * r * 0.5
    self.position = vec(x, 3.5, z)
    self:look_at(vec(nx, 2.5, nz))
end
