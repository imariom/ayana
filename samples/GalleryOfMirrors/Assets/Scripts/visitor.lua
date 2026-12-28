-- A visitor who walks from one work to the next, and looks at each for a while.
local works = { vec(3.6, 0, 2), vec(3.6, 0, -3), vec(3.6, 0, -8), vec(-3.4, 0, -8), vec(-3.4, 0, -3), vec(-3.4, 0, 2) }
local at, wait = 1, 0

function on_update(self, dt)
    local to = works[at] - self.position
    local far = vector.magnitude(to)
    if wait > 0 then
        wait = wait - dt
        self:look_at(self.position - vec(to.x > 0 and 1 or works[at].x, 0, 0)) -- to the wall
        if wait <= 0 then at = at % #works + 1 end
    elseif far < 0.05 then
        wait = 3
        self:play_clip("Idle")
    else
        if self.Animator3D.clip ~= "Walk" then self:play_clip("Walk") end
        self.position = self.position + to * math.min(1, dt * 1.2 / far)
        self:look_at(self.position - to)
    end
end
