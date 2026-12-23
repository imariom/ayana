-- Goes up while the ball is on it, and down again after: a slider's motor, turned around.
properties = { speed = 1.6 }

local ball

function on_start(self)
    ball = scene.find("Ball")
end

function on_update(self, dt)
    local off = ball.position - self.position
    local on = math.abs(off.x) < 0.7 and off.y > 0 and off.y < 1.5
    self.Joint3D.motorSpeed = if on then properties.speed else -properties.speed
end
