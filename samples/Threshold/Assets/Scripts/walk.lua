-- Walks with WASD or the arrows, once the cutscene has let go.
properties = { speed = 1.5 }

local mine = false

function on_start(self)
    events.on("timeline_finished", function() mine = true end)
end

function on_update(self, dt)
    if not mine then return end
    local x, z = 0, 0
    if input.down("d") or input.down("right") then x = x + 1 end
    if input.down("a") or input.down("left") then x = x - 1 end
    if input.down("s") or input.down("down") then z = z + 1 end
    if input.down("w") or input.down("up") then z = z - 1 end
    local moving = x ~= 0 or z ~= 0
    local clip = if moving then "Walk" else "Idle"
    if self.Animator3D.clip ~= clip then self:play_clip(clip) end
    if not moving then return end
    local way = vector.normalize(vec(x, 0, z))
    local to = self.position + way * properties.speed * dt
    self.position = vec(math.clamp(to.x, -1.6, 1.6), 0, math.clamp(to.z, -16, 8))
    self:look_at(self.position - way)
end
