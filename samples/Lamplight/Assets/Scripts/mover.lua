-- A platform that rises when its lever is pulled: a bridge that stays up, or a lift that goes on up and down.

properties = {
    lever = "Bridge Lever",
    rise = 4.0,
    speed = 2.5,
    comes_back = false,
    wait = 1.5, -- seconds at each end
}

local low, going, waited = 0, 1, 0

function on_start(self)
    low = self.position.y
end

function on_fixed_update(self, step)
    self.velocity = vec(0, 0, 0)
    if not game.state[properties.lever] then return end
    if waited > 0 then
        waited = waited - step
        return
    end
    local goal = if going > 0 then low + properties.rise else low
    local left = goal - self.position.y
    if math.abs(left) < 0.01 then
        if properties.comes_back then going, waited = -going, properties.wait end
        return
    end
    self.velocity = vec(0, math.clamp(left / step, -properties.speed, properties.speed), 0)
end
