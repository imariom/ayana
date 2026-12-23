-- Keeps the ball in the picture, a little ahead of it.
local ball

function on_start(self)
    ball = scene.find("Ball")
end

function on_late_update(self, dt)
    local to = ball.position + vec(1.5, 1.9, 9)
    self.position = self.position + (to - self.position) * math.min(1, dt * 4)
end
