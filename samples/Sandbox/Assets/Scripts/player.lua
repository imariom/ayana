-- player.lua: the platformer hero.
--   A/D or arrows: run      Space / W / Up: jump      land on a slime: stomp it
-- Attached to "Player" (Sprite Renderer, Rigidbody 2D, capsule collider, tag "Player").

-- Tuning: shown in the Inspector, where each object can override them (docs/SCRIPTING.md).
properties = {
    speed = 6.0,
    jump_speed = 15.0,
    stomp_bounce = 8.0,
}

-- Frames in Textures/player.png: 0 idle, 1-4 run, 5 jump.
local IDLE, RUN, JUMP = 0, 1, 5

local spawn
local hurt_timer = 0

-- What we stand on, or nil.
local function ground_under(self)
    -- Two short rays from inside the capsule to just under its feet. They skip our own body (`self`) and
    -- triggers such as coins, so only something solid counts as ground.
    local p = self.position
    for _, dx in { -0.2, 0.2 } do
        local hit = physics.raycast(p + vec(dx, -0.35, 0), p + vec(dx, -0.6, 0), self)
        if hit then
            return hit.entity
        end
    end
    return nil
end

local function respawn(self)
    self.position = spawn
    self.velocity = vec(0, 0, 0)
    hurt_timer = 1.0 -- blink, and enemies can't hurt us again right away
end

function on_start(self)
    spawn = self.position
    game.state.score = game.state.score or 0
    print("Player ready: A/D to run, Space to jump. Reach the door!")
end

function on_update(self, dt)
    local move = input.axis("horizontal")
    local v = self.velocity
    local ground = ground_under(self)
    local on_ground = ground ~= nil
    -- On a moving platform, move with it: our speed is set every frame, so friction alone can't carry us.
    local carried = ground and ground.velocity.x or 0

    local vy = v.y
    if on_ground and (input.pressed("space") or input.pressed("w") or input.pressed("up")) then
        vy = properties.jump_speed
        audio.play("Audio/jump.wav", 0.6)
    end
    self.velocity = vec(move * properties.speed + carried, vy, 0)

    if move < -0.1 then self.flip_x = true elseif move > 0.1 then self.flip_x = false end
    if not on_ground then
        self:play(JUMP, 1, 0)
    elseif math.abs(move) > 0.1 then
        self:play(RUN, 4, 10)
    else
        self:play(IDLE, 1, 0)
    end

    -- Fell into a pit.
    if self.position.y < -8 then
        audio.play("Audio/hit.wav", 0.7)
        respawn(self)
    end
    if hurt_timer > 0 then hurt_timer = hurt_timer - dt end
end

function on_collision_enter(self, other)
    if not other or other.tag ~= "Enemy" then return end
    if self.position.y > other.position.y + 0.35 then
        -- Landed on top: stomp.
        other:destroy()
        self.velocity = vec(self.velocity.x, properties.stomp_bounce, 0)
        audio.play("Audio/hit.wav", 0.8)
        game.state.score = game.state.score + 5
    elseif hurt_timer <= 0 then
        audio.play("Audio/hit.wav", 0.8)
        respawn(self)
    end
end
