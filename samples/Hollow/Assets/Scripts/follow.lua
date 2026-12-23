-- The camera above the explorer.
local who

function on_start(self)
    who = scene.find("Explorer")
end

function on_late_update(self, dt)
    local to = who.position + vec(0, 8.2, 6.4)
    self.position = self.position + (to - self.position) * math.min(1, dt * 3)
end
