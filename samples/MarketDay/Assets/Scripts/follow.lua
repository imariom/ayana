-- The camera, above and behind the shopper.
function on_late_update(self, dt)
    local at = scene.find("Shopper").position
    self.position = self.position + (at + vec(0, 4.9, 7.6) - self.position) * math.min(1, dt * 4)
    self:look_at(self.position + vec(0, -3.1, -8.2))
end
