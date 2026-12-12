-- launcher.lua: fires its object to the right, fast, and brings it back every few seconds.
-- The ball's Rigidbody 2D has Continuous on, so it bounces off the thin moving wall instead of passing
-- through it between two physics steps.

properties = {
    speed = 40.0, -- world units per second
    every = 1.5,  -- seconds between shots
}

local home
local timer = 0

function on_start(self)
    home = self.position
end

function on_update(self, dt)
    timer = timer - dt
    if timer <= 0 then
        self.position = home
        self.velocity = vec(properties.speed, 0, 0)
        timer = properties.every
    end
end
