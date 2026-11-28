-- coin.lua: a trigger that disappears when the player touches it (+1 score).

local base_y

function on_start(self)
    base_y = self.position.y
end

function on_update(self, dt)
    -- Bob up and down.
    local p = self.position
    self.position = vec(p.x, base_y + math.sin(time() * 4 + p.x) * 0.08, p.z)
end

function on_trigger_enter(self, other)
    if other and other.tag == "Player" then
        game.state.score = (game.state.score or 0) + 1
        audio.play("Audio/coin.wav", 0.8)
        self:destroy()
    end
end
