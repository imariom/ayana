-- coin.lua: a trigger that disappears when the player touches it.

function on_update(self, dt)
    -- Bob up and down a little.
    local p = self.position
    self.position = vec(p.x, p.y + math.sin(time() * 4 + p.x) * 0.15 * dt, p.z)
end

function on_trigger_enter(self, other)
    if other and other.name == "Player" then
        print("Coin collected")
        audio.play("Audio/coin.wav", 0.8)
        self:destroy()
    end
end
