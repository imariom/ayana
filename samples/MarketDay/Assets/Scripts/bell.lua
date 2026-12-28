-- The bell of the tower strikes now and then, and the ground shakes a little. With less motion it doesn't: camera.shake asks for that by itself.
properties = { first = 6, every = 40 }

local next_time

function on_start(self)
    next_time = properties.first
    game.state.strikes = 0
end

function on_update(self, dt)
    if game.time() < next_time then return end
    next_time += properties.every
    game.state.strikes += 1
    self:play_sound() -- its caption is on the Audio Source
    camera.shake(0.12, 1.2)
end
