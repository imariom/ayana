-- gravity_zone.lua: a trigger area with its own gravity. The player gets it on the way in and the
-- previous gravity back on the way out.

properties = {
    gravity = vec(0, -6, 0), -- world units per second squared (the project's is in Project Settings > Physics)
}

local outside

function on_trigger_enter(self, other)
    if other and other.tag == "Player" then
        outside = physics.gravity()
        physics.set_gravity(properties.gravity)
    end
end

function on_trigger_exit(self, other)
    if other and other.tag == "Player" and outside then
        physics.set_gravity(outside)
        outside = nil
    end
end
