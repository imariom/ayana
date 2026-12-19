-- Steers the explorer by motion matching (Windswept, as Stroll, D-291). The left stick or WASD says where to go, as the screen shows
-- it: pushed halfway it walks, all the way it runs. Until one of them is touched, it takes a tour by itself.
local TOUR = { -- seconds, and the way to go (x, z), in units a second
    {2.5, 0, 0}, {3, 0, -1.2}, {3, 1.2, 0}, {3.5, 0, 3}, {2, 0, 0},
    {3, -1.2, 0}, {3, -2.1, -2.1}, {2.5, 0, 0}, {4, 1.2, 1.2}, {3, 0, -3},
}
local t, touched = 0, false

function on_update(self, dt)
    t = t + dt
    local x, y = input.axis("horizontal"), input.axis("vertical")
    if math.abs(x) + math.abs(y) > 0.15 then touched = true end
    local want
    if touched then
        want = vec(x * 3, 0, -y * 3) -- the camera looks along -Z: up on the stick is away from it
    else
        local total = 0
        for _, step in ipairs(TOUR) do total = total + step[1] end
        local at = t % total
        for _, step in ipairs(TOUR) do
            if at < step[1] then
                want = vec(step[2], 0, step[3])
                break
            end
            at = at - step[1]
        end
    end
    self.MotionMatcher.desiredVelocity = want
end
