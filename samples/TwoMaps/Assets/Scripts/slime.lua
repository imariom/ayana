-- Walks up and down. The map says how fast: a property of its object with the same name.
properties = { speed = 1.5 }

local home, way = nil, -1

function on_start(self)
    home = self.position
end

function on_update(self, dt)
    local x = self.position.x + way * properties.speed * dt
    if math.abs(x - home.x) > 2 then way = x > home.x and -1 or 1 end
    self.position = vec(x, home.y, 0)
    self.flip_x = way < 0
end
