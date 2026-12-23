-- Slides aside when the explorer comes near, and shuts behind them.
local who, shut

function on_start(self)
    who, shut = scene.find("Explorer"), self.position
end

function on_update(self, dt)
    local near = vector.magnitude(who.position - vec(shut.x, 0, shut.z)) < 1.7
    local to = if near then shut + vec(0, 0, 1.45) else shut
    self.position = self.position + (to - self.position) * math.min(1, dt * 6)
end
