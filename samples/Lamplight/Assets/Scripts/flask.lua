-- Oil for the lantern, for whoever takes it.
properties = {
    oil = 0.35,
}

local home

function on_start(self)
    home = self.position
end

function on_update(self, dt)
    self.position = home + vec(0, math.sin(game.time() * 2) * 0.06, 0)
    for _, name in { "Ember", "Gloam" } do
        if vector.magnitude(scene.find(name).position - home) < 0.8 then
            game.state.oil = math.min(1, game.state.oil + properties.oil)
            audio.play("Audio/oil.wav", 0.6)
            self:destroy()
            return
        end
    end
end
