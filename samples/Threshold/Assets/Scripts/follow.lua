-- The game's own camera, behind the explorer.
local who

function on_start(self)
    who = scene.find("Explorer")
end

function on_late_update(self, dt)
    local to = who.position + vec(0, 2.6, 5.2)
    self.position = self.position + (to - self.position) * math.min(1, dt * 4)
end
