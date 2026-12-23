-- Drops a ball into the lake every two seconds, somewhere else each time (Waterside, D-294).
local wait, n = 0.5, 0
function on_update(self, dt)
    wait = wait - dt
    if wait > 0 then return end
    wait = 2
    n = n + 1
    local ball = scene.spawn(scene.find("Ball"), vec(((n * 7) % 11) - 5, 5, ((n * 5) % 9) - 4))
    ball:destroy(5)
end
