-- Circles the lamp behind the table, out and back.
local start
local time = 0

function on_start(self)
    start = self.position
end

function on_update(self, dt)
    time = time + dt
    self.position = vector.create(start.x + math.sin(time * 0.5) * 2.4, start.y, start.z)
end
