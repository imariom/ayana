-- mover.lua: glides back and forth between where it starts and `offset` away from there.
-- Put it on a Kinematic Rigidbody 2D: setting the position moves the body over the next physics step, so
-- whatever stands on it rides along (docs/SCRIPTING.md, moving platforms).

properties = {
    offset = vec(5, 0, 0), -- the far end, from the start
    period = 4.0,          -- seconds for a round trip
}

local home

function on_start(self)
    home = self.position
end

function on_update(self, dt)
    -- Ease in and out at both ends: 0 at the start, 1 at the far end.
    local t = (1 - math.cos(time() * 2 * math.pi / properties.period)) / 2
    self.position = home + properties.offset * t
end
