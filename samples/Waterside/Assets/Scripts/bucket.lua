-- Lets the bucket fill, tips it over and brings it back, again and again (Waterside, D-444).
local FULL, TIP, EMPTY = 2.5, 0.8, 1.0 -- seconds: under the spout, turning, upside down
local t = 0
local function smooth(x)
    x = math.clamp(x, 0, 1)
    return x * x * (3 - 2 * x)
end
function on_update(self, dt)
    t = (t + dt) % (FULL + TIP + EMPTY + TIP)
    local over = smooth((t - FULL) / TIP) - smooth((t - FULL - TIP - EMPTY) / TIP)
    self.rotation_3d = vec(0, 0, -130 * over)
end
