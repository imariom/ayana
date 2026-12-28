-- A log that goes along a curve and back (D-379), and carries who stands on it.
local track
local along, speed = 0, 1.6

function on_start(self)
    track = scene.find("Track")
end

function on_fixed_update(self, dt)
    along += speed * dt
    if along < 0 or along > track:path_length() then speed = -speed end
    self.position = track:path_position(math.clamp(along, 0, track:path_length()))
end
