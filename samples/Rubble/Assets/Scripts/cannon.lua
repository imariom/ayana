-- Fires a ball at the wall every second and a half, somewhere else each time (Rubble, D-293). The wall breaks where a ball
-- hits it hard enough (its Breakable's Strength): no script needed for that. A ball goes after six seconds.
local wait, shot = 1.0, 0
local ball

function on_update(self, dt)
    wait = wait - dt
    if wait > 0 then return end
    wait = 1.6
    shot = shot + 1
    ball = ball or scene.find("Ball")
    -- Across the wall and up and down it, in a fixed order that looks random.
    local x = ((shot * 7) % 11) / 10 * 6 - 3
    local y = 0.5 + ((shot * 5) % 7) / 6 * 2.6
    local target = vec(x, y, 0)
    local copy = scene.spawn(ball, self.position + vec(0, 0, 1))
    local way = target - copy.position
    copy.velocity = way / math.sqrt(way.x * way.x + way.y * way.y + way.z * way.z) * 18
    copy:destroy(6)
end
