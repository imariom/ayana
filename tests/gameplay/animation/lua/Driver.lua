-- Sprite animation parity (tests/gameplay/animation): the same as Driver.cs and Driver.cpp. The hero's animator:
-- Idle (frames 0-1 at 4 fps) -> Run (2-5 at 10 fps) when speed > 0.1, Any -> Jump (6 7, once) on the jump trigger,
-- Jump -> Idle when grounded once the jump clip has played.
local function fails(fn): boolean return not pcall(fn) end

function on_start(self)
    print(`parity: before the first frame state '{self:anim_state()}', speed {self:anim_float("speed")}, grounded {self:anim_bool("grounded")}`)
    print(`parity: bool for a float fails {fails(function() self:set_anim_bool("speed", true) end)}, unknown fails {fails(function() self:set_anim_float("height", 1) end)}, bad state fails {fails(function() self:play_anim("Fly") end)}`)
end

function on_animation_event(self, name)
    print(`parity: event {name} at frame {game.frame()} in {self:anim_state()}, showing {self.SpriteRenderer.firstFrame}`)
end

-- The arm's hand (D-378), in hundredths: the scene has it reach for the ball, and scripts elsewhere for a frame.
local function hand(what)
    local p = scene.find("Arm"):joint_position("Hand")
    print(`parity: {what}: hand at {math.floor(p.x * 100 + 0.5)} {math.floor(p.y * 100 + 0.5)}`)
end

function on_update(self, dt)
    local f = game.frame()
    local arm = scene.find("Arm")
    if f == 3 then hand("the list") end
    if f == 4 then
        print(`parity: no such bone fails {fails(function() arm:reach_for("Foot", vec(0, 0, 0)) end)}, has no place {arm:joint_position("Foot") == nil}`)
        arm:reach_for("Fore", vec(13, 5, 0), 1, vec(11, 0, 0))
        arm:look_toward("Hand", vec(13, 9, 0), 1, 40)
    end
    if f == 5 then
        hand("asked")
        local e = arm:joint_position("Fore")
        print(`parity: elbow at {math.floor(e.x * 100 + 0.5)} {math.floor(e.y * 100 + 0.5)}`)
    end
    if f == 6 then hand("forgotten") end
    if f == 2 or f == 30 then print(`parity: frame {f} {self:anim_state()} showing {self.SpriteRenderer.firstFrame}`) end
    if f == 40 then self:set_anim_float("speed", 2) end
    if f == 60 then
        print(`parity: frame 60 {self:anim_state()} showing {self.SpriteRenderer.firstFrame}`)
        self:trigger_anim("jump")
        self:set_anim_bool("grounded", false)
        print(`parity: jump set {self:anim_bool("jump")}`)
    end
    if f == 62 then print(`parity: frame 62 {self:anim_state()}, jump used up {not self:anim_bool("jump")}`) end
    if f == 100 then
        print(`parity: frame 100 {self:anim_state()} held on {self.SpriteRenderer.firstFrame}`)
        self:set_anim_float("speed", 0)
        self:set_anim_bool("grounded", true)
    end
    if f == 102 then
        print(`parity: frame 102 {self:anim_state()}`)
        self:play_anim("Run")
        print(`parity: played Run: {self:anim_state()}, time {self:anim_time()}`)
    end
    if f == 104 then
        print(`parity: frame 104 {self:anim_state()}`)
        game.quit()
    end
end
