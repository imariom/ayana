-- A drop now and then, each at its own height of sound.
local left = 1

function on_update(self, dt)
    left = left - dt
    if left > 0 then return end
    left = 0.6 + math.random() * 1.8
    self.AudioSource.pitch = 0.8 + math.random() * 0.5
    self:play_sound()
end
