-- Animator 3D parity (tests/gameplay/clips3d): the same as Driver.cs and Driver.cpp. Numbers are x10.
local function r(x: number): number return math.floor(x * 10 + 0.5) end
local function v(p: Vec3): string return `({r(p.x)},{r(p.y)},{r(p.z)})` end
local column, sword

local function say(what: string)
    print(`parity: {what}: hat {v(column:joint_position("Hat"))} sword {v(sword.position)} clip {column.Animator3D.clip} at {r(column:clip_time())}`)
end

function on_start(self)
    column, sword = scene.find("Column"), scene.find("Sword")
    print(`parity: lengths {r(column:clip_length())} {r(column:clip_length("Slide"))} {r(column:clip_length("Dance"))}`)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 31 then say("bending") end
    if f == 80 then
        say("bent")
        print(`parity: no such joint {column:joint_position("Tail") == nil}`)
        column:play_clip("Step", 0.2)
    end
    if f == 87 then say("fading") end
    if f == 100 then say("stepped") end
    if f == 110 then column.Animator3D.clip = "Slide" end
    if f == 126 then say("fading again") end
    if f == 171 then say("sliding") end
    if f == 180 then game.quit() end
end
