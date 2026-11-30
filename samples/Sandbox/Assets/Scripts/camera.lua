-- camera.lua: follows the player smoothly and stays inside the level.
-- Attached to "Game Camera" (Camera, 2D). In on_late_update: after the player has moved this frame.

local level_left, level_right = -1, 64   -- tile columns the camera may show
local level_bottom = -4                  -- lowest row worth showing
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
    local min_x, max_x = level_left + half_w, level_right + 1 - half_w
    if min_x <= max_x then x = math.clamp(x, min_x, max_x) else x = (level_left + level_right + 1) / 2 end
    y = math.max(y, level_bottom + half_h)
    self.position = vec(x, y, p.z)
end
