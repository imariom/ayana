-- The explorer: WASD or the arrows, as the camera sees it. Shift runs.
properties = { speed = 1.5, run = 3.4 }

local view
local touched = false

function on_start(self)
    view = scene.find("Main Camera")
end

function on_update(self, dt)
    local x, y = input.axis("horizontal"), input.axis("vertical")
    local body, fast = self.CharacterController3D, input.down("shift")
    local ahead = view.forward
    local way = vec(-ahead.z * x + ahead.x * y, 0, ahead.x * x + ahead.z * y)
    local moving = vector.magnitude(way) > 0.1
    if moving then
        way = vector.normalize(way)
        self:look_at(self.position - way) -- the model looks along +Z
    else
        way = vec(0, 0, 0)
    end
    local speed = fast and properties.run or properties.speed
    body.velocity = vec(way.x * speed, body.velocity.y, way.z * speed)
    local clip = if not moving then "Idle" elseif fast then "Run" else "Walk"
    if self.Animator3D.clip ~= clip then self:play_clip(clip) end
    if moving and not touched then
        touched = true
        ui.show("Hint", false)
    end
end
