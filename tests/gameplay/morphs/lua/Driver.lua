-- Morph targets parity (tests/gameplay/morphs): the same as Driver.cs and Driver.cpp.
local function r(x: number): number return math.floor(x * 100 + 0.5) end
local function fails(fn): boolean return not pcall(fn) end

local talker, still
local frames = 0

local function all(e): string
    local out, number = "", 1
    while e:morph_name(number) ~= "" do
        local name = e:morph_name(number)
        out ..= `{name}={r(e:morph(name))} `
        number += 1
    end
    return out
end

function on_start(self)
    talker, still = scene.find("Talker"), scene.find("Still")
    print(`parity: still {all(still)}`)
    still:clear_morph("Nose")
    print(`parity: as made {all(still)}`)
    print(`parity: no such one fails {fails(function() still:set_morph("Frown", 1) end)}, to read {fails(function() still:morph("Frown") end)}, without a model {fails(function() self:set_morph("Wide", 1) end)}`)
    print(`parity: before the first '{still:morph_name(0)}', after the last '{still:morph_name(4)}', without a model '{self:morph_name(1)}'`)
end

function on_update(self, dt)
    frames += 1
    if frames % 15 == 0 then print(`parity: talker {all(talker)}`) end
    if frames == 20 then
        talker:set_morph("Wide", 0.1)
        talker:set_morph("Wide", 0.2)
        talker:set_morph("Nose", 1.5)
    end
    if frames == 40 then talker:clear_morph("Wide") end
    if frames == 50 then talker:clear_morph() end
    if frames == 75 then game.quit() end
end
