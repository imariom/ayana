-- Glides the raft round the lake, low in the water, leaving a wake (Waterside, D-294).
local t = 0
function on_update(self, dt)
    t = t + dt * 0.35
    self.position = vec(math.cos(t) * 4, -0.05, math.sin(t) * 4)
    self:look_at(vec(math.cos(t + 0.1) * 4, -0.05, math.sin(t + 0.1) * 4))
end
