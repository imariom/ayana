-- The camera behind the explorer, never under the ground, and nearer where a cave's wall would be between them.
properties = { back = 7.5, up = 3 }

local who, ground, turn

function on_start(self)
    who, ground = scene.find("Explorer"), scene.find("Valley")
    turn = -who.forward
end

function on_late_update(self, dt)
    -- The model walks backwards to where it looks, so its own forward points to the camera.
    turn = vector.normalize(turn + (-who.forward - turn) * math.min(1, dt * 1.2))
    local at = who.position - turn * properties.back + vec(0, properties.up, 0)
    local floor = ground:terrain_point(at)
    if floor and at.y < floor.y + 1.2 then at = vec(at.x, floor.y + 1.2, at.z) end
    local head = who.position + vec(0, 1.6, 0)
    local wall = physics.raycast_3d(head, at, who)
    if wall then at = head + (wall.point - head) * 0.85 end
    self.position = self.position + (at - self.position) * math.min(1, dt * if wall then 9 else 4)
    self:look_at(who.position + vec(0, 1.9, 0) + turn * 2)
end
