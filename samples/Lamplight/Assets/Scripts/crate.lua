-- A crate that fell into the pit is back where it began.
local home

function on_start(self)
    home = self.position
end

function on_update(self, dt)
    if self.position.y < -5 then
        self.position = home
        self.velocity = vec(0, 0, 0)
    end
end
