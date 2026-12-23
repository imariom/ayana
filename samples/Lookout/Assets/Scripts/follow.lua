-- The camera, before the porch: it goes along with the explorer, slowly.
local who, from

function on_start(self)
    who, from = scene.find("Explorer"), self.position
end

function on_late_update(self, dt)
    local to = from + vec(who.position.x * 0.45, 0, (who.position.z - 2) * 0.35)
    self.position = self.position + (to - self.position) * math.min(1, dt * 1.5)
end
