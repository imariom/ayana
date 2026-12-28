-- Turns around, by so many degrees a second.
properties = { speed = 20 }

function on_update(self, dt)
    self.rotation_3d = vec(0, game.time() * properties.speed % 360, 0)
end
