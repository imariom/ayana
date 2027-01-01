-- Cloth cut by a script (tests/gameplay/cloth): the same as Driver.cs and Driver.cpp.
local curtain
local frames = 0

local function cut(height: number): boolean
    return curtain:cut_cloth(vec(-1, height, 0), vec(1, height, 0))
end

function on_start(self)
    curtain = scene.find("Curtain")
    print(`parity: before it's made {cut(3.45)}, without one fails {not pcall(function() self:cut_cloth(vec(0, 0, 0), vec(1, 0, 0)) end)}`)
    curtain.Cloth.tearsAt = 2.5
    print(`parity: tears at {curtain.Cloth.tearsAt}`)
end

function on_update(self, dt)
    frames += 1
    if frames == 30 then
        print(`parity: above it {cut(6)}`)
        print(`parity: across it {cut(3.45)}`)
        print(`parity: there again {cut(3.45)}`)
    end
    if frames == 40 then print(`parity: higher up {cut(3.7)}`) end
    if frames == 45 then curtain.Cloth.enabled = false end
    if frames == 50 then print(`parity: switched off {cut(3.45)}`) end
    if frames == 55 then curtain.Cloth.enabled = true end
    if frames == 80 then print(`parity: mended {cut(3.45)}`) end
    if frames == 90 then game.quit() end
end
