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

function on_update(self, dt)
    local f = game.frame()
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
