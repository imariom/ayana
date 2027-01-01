-- Animator 3D parity (tests/gameplay/clips3d): the same as Driver.cs and Driver.cpp. Numbers are x10.
local function r(x: number): number return math.floor(x * 10 + 0.5) end
local function v(p: Vec3): string return `({r(p.x)},{r(p.y)},{r(p.z)})` end
local column, sword, dancer

local function say(what: string)
    print(`parity: {what}: hat {v(column:joint_position("Hat"))} sword {v(sword.position)} clip {column.Animator3D.clip} at {r(column:clip_time())}`)
end

function on_start(self)
    column, sword, dancer = scene.find("Column"), scene.find("Sword"), scene.find("Dancer")
    print(`parity: lengths {r(column:clip_length())} {r(column:clip_length("Slide"))} {r(column:clip_length("Dance"))}`)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 31 then say("bending") end
    if f >= 132 and f <= 160 then
        dancer:reach_for("Hat", vec(-2, 1.5, 0.5), 1, vec(-5, 1, 0))
        if f == 150 then dancer:look_toward("Hat", vec(-2, 1.5, 9), 1, 20) end
        if f == 140 then print(`parity: dancer reaches {v(dancer:joint_position("Hat"))} by {v(dancer:joint_position("High"))}`) end
    end
    if f == 40 then dancer:set_anim_float("way", 1) end
    if f == 70 or f == 130 then print(`parity: dancer {dancer:anim_state()} {v(dancer:joint_position("Hat"))} at {r(dancer:anim_time())} way {r(dancer:anim_float("way"))}`) end
    if f == 120 then dancer:trigger_anim("hop") end
    if f == 165 then dancer:play_anim("Hop"); print(`parity: dancer plays {dancer:anim_state()}`) end
    if f == 80 then
        say("bent")
        print(`parity: no such joint {column:joint_position("Tail") == nil}`)
        column:play_clip("Step", 0.2)
    end
    if f == 82 then -- mud where it is now, on its skin (D-460)
        local mud = scene.spawn(scene.find("Mud"), vec(-1, 1, 0.3))
        mud:set_parent(column)
        mud.Decal.onCharacter = true
        mud.Decal.size = vec(0.4, 0.4, 0.6)
        print(`parity: mud {mud.Decal.onCharacter} {v(mud.Decal.size)} at {v(mud.local_position)} under {mud.parent.name}`)
    end
    if f == 87 then say("fading") end
    if f == 100 then say("stepped") end
    if f == 110 then column.Animator3D.clip = "Slide" end
    if f == 126 then say("fading again") end
    if f == 171 then say("sliding") end
    if f == 180 then game.quit() end
end
