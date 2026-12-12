-- camera.lua: follows the player smoothly and stays inside the level.
-- Attached to "Game Camera" (Camera, 2D). In on_late_update: after the player has moved this frame.

-- The level's edges: the columns the camera may show, and the lowest row worth showing.
properties = {
    level_left = -1,
    level_right = 64,
    level_bottom = -4,
}

local target

function on_start(self)
    target = scene.find_tag("Player")
end

function on_late_update(self, dt)
    if not target then return end
    local view = game.view_size()
    local p, t = self.position, target.position
    local x = p.x + (t.x - p.x) * math.min(1, dt * 6)
    local y = p.y + (t.y + 1.5 - p.y) * math.min(1, dt * 3)
    local half_w, half_h = view.x / 2, view.y / 2
    local left, right = properties.level_left, properties.level_right
    local min_x, max_x = left + half_w, right + 1 - half_w
    if min_x <= max_x then x = math.clamp(x, min_x, max_x) else x = (left + right + 1) / 2 end
    y = math.max(y, properties.level_bottom + half_h)
    self.position = vec(x, y, p.z)
end
