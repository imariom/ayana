-- Slime.lua: patrols two cells each way from where it starts, walking the level's tilemap (walk_to). The same as
-- Slime.cs and Slime.cpp.
local map
local home
local dir = 1

function on_start(self)
    map = scene.find("Level")
    home = self.position
end

function on_update(self, dt)
    if not self:walking() then
        self:walk_to(map, home + vec(2 * dir, 0, 0), 1.5, false)
        dir = -dir
    end
    self.flip_x = self.velocity.x < 0
end
