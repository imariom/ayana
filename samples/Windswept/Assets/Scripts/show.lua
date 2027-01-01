-- What tears and what's cut (Windswept, D-462). The space bar throws the stone through the paper screen, C cuts the curtain. Until
-- one of them is pressed, both happen by themselves. What was torn is mended a few seconds later.
local t, touched = 0, false
local mend = {} -- a cloth, and the seconds until it's whole again

local function later(cloth, seconds)
    for _, m in ipairs(mend) do
        if m.cloth == cloth then m.left = seconds return end
    end
    table.insert(mend, {cloth = cloth, left = seconds})
end

local function throw()
    local stone = scene.find("Stone")
    stone.position = vec(0.2, 1.1, -8.5)
    stone.velocity = vec(-0.3, 2.2, 9)
    later(scene.find("Screen"), 6)
end

local function cut()
    local curtain = scene.find("Curtain")
    local from = curtain.position + vec(-1.2, -0.8 - 0.8 * game.random(0, 1), 0)
    local to = curtain.position + vec(1.2, -0.8 - 0.8 * game.random(0, 1), 0)
    if curtain:cut_cloth(from, to) then later(curtain, 6) end
end

function on_update(self, dt)
    local before = t
    t = t + dt
    if input.pressed("space") then touched = true throw() end
    if input.pressed("c") then touched = true cut() end
    if not touched then
        if before % 10 < 2 and t % 10 >= 2 then throw() end
        if before % 10 < 4 and t % 10 >= 4 then cut() end
    end
    for i = #mend, 1, -1 do -- off and on again: made anew
        local m = mend[i]
        m.left = m.left - dt
        if m.left <= 0 then
            m.cloth.Cloth.enabled = not m.cloth.Cloth.enabled
            if m.cloth.Cloth.enabled then table.remove(mend, i) else m.left = 0.05 end
        end
    end
end
