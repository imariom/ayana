-- slime.lua: walks back and forth around where it starts. Tag "Enemy":
-- the player stomps it from above and gets hurt from the side.

local range = 2.0
properties = {
    speed = 1.5, -- per slime in the Inspector
}
local origin_x
local dir = -1

function on_start(self)
    origin_x = self.position.x
end

function on_update(self, dt)
    local x = self.position.x
    if x < origin_x - range then dir = 1 elseif x > origin_x + range then dir = -1 end
    self.velocity = vec(dir * properties.speed, self.velocity.y, 0)
    self.flip_x = dir < 0
end
