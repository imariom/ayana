-- Flies a slow loop over the whole world (Expanse, D-288), so cells keep coming in ahead and going behind.
local t = 0
function on_update(self, dt)
    t = t + dt * 0.05
    local r = 120
    local x, z = 160 + math.cos(t) * r, 160 + math.sin(t) * r
    local nx, nz = 160 + math.cos(t + 0.35) * r, 160 + math.sin(t + 0.35) * r
    self.position = vec(x, 18, z)
    self:look_at(vec(nx, 6, nz))
end
