-- Circles the countryside slowly, looking at its middle (Countryside, D-296).
local t = 0
function on_update(self, dt)
    t = t + dt * 0.05
    self.position = vec(math.cos(t) * 42, 24, math.sin(t) * 42)
    self:look_at(vec(0, 0, 0))
end
