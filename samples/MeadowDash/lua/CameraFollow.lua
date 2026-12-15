-- CameraFollow.lua: follows the hero smoothly, and keeps between the level's left edge and the door. The same as
-- CameraFollow.cs and CameraFollow.cpp.
local target
local right_edge = 1000

function on_start(self)
    target = scene.find_tag("Player")
    local door = scene.find("Door")
    if door then right_edge = door.position.x + 3 end
    if target then self.position = vec(target.position.x, target.position.y + 1.5, self.position.z) end
end

function on_late_update(self, dt)
    if not target or not target.exists then return end
    local half = game.view_size() / 2
    local p, t = self.position, target.position
    local x = p.x + (t.x - p.x) * math.min(1, dt * 6)
    local y = p.y + (t.y + 1.5 - p.y) * math.min(1, dt * 3)
    x = math.clamp(x, half.x, math.max(half.x, right_edge - half.x))
    y = math.max(y, -4 + half.y)
    self.position = vec(x, y, p.z)
end
