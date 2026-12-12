-- burst.lua: replays this object's one-shot particle effect when a key is pressed (the Effects scene, D-144).
-- Pair it with a Particle Emitter 2D whose Loop is off: restart_particles() plays it again from the start.

properties = {
    key = "e", -- the key that sets it off
}

function on_update(self, dt)
    if input.pressed(properties.key) then
        self:restart_particles()
        game.state.bursts = (game.state.bursts or 0) + 1
    end
end
