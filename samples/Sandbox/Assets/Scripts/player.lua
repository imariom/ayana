-- player.lua: run with A/D or the arrows, jump with Space / W / Up.
-- Attached to "Player" (Sprite Renderer + Rigidbody 2D + capsule collider).

local speed = 6.0
local jump_speed = 10.5

-- Frames in Textures/player.png: 0 idle, 1-4 run, 5 jump.
local IDLE, RUN, JUMP = 0, 1, 5

local function grounded(self)
    -- Two short rays from inside the capsule to just under its feet
    -- (a ray ignores the shape it starts in).
    local p = self.position
    for _, dx in { -0.2, 0.2 } do
        local hit = physics.raycast(p + vec(dx, -0.35, 0), p + vec(dx, -0.6, 0))
        if hit and hit.entity ~= self then
            return true
        end
    end
    return false
end

function on_start(self)
    print("Player ready: A/D to run, Space to jump")
end

function on_update(self, dt)
    local move = input.axis("horizontal")
    local v = self.velocity
    local on_ground = grounded(self)

    local vy = v.y
    if on_ground and (input.pressed("space") or input.pressed("w") or input.pressed("up")) then
        vy = jump_speed
        audio.play("Audio/jump.wav", 0.6)
    end
    self.velocity = vec(move * speed, vy, 0)

    if move < -0.1 then self.flip_x = true elseif move > 0.1 then self.flip_x = false end
    if not on_ground then
        self:play(JUMP, 1, 0)
    elseif math.abs(move) > 0.1 then
        self:play(RUN, 4, 10)
    else
        self:play(IDLE, 1, 0)
    end

    -- Fell off the level: back to the start.
    if self.position.y < -10 then
        self.position = vec(-3.5, 1, self.position.z)
        self.velocity = vec(0, 0, 0)
    end
end
