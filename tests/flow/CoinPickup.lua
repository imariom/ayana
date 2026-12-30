-- Written by Flow from CoinPickup.flow. Change the graph: what's changed here is lost. 42fef4d66b2ba880

properties = {
    value = range(1, 1, 10, 1),  -- How many coins it's worth
}

base_height = base_height or 0

function on_start(self)
    base_height = self.position.y
end

function on_update(self)
    self.local_position = vec(self.position.x, base_height + math.sin(math.rad(game.time() * 230)) * 0.08, self.position.z)
end

function on_trigger_enter(self, other)
    -- Only the player picks it up
    if other.tag == "Player" then
        events.emit("coin", properties.value)
        audio.play("Audio/coin.wav", 0.8)
        self:destroy()
    end
end
