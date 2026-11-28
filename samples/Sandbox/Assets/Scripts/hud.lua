-- hud.lua: the score in the top-left corner. Attached to "HUD", a child of the
-- game camera, with children "Coin Icon" and "Digit 1".."Digit 3" (Textures/digits.png).

local digits = {}

function on_start(self)
    for i = 1, 3 do
        digits[i] = self:find_child("Digit " .. i)
    end
end

function on_update(self, dt)
    local view = game.view_size()
    self.local_position = vec(-view.x / 2 + 0.9, view.y / 2 - 0.8, 0)
    local score = math.clamp(game.state.score or 0, 0, 999)
    local values = { score // 100, (score // 10) % 10, score % 10 }
    for i = 1, 3 do
        if digits[i] then digits[i]:play(values[i], 1, 0) end
    end
end
