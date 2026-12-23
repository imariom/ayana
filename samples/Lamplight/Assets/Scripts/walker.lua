-- Ember and Gloam both walk and jump with this, while the player leads them.
-- Only Gloam's collision layer holds shadows (Project Settings > Collision Layers): that's all that makes them solid for Gloam alone.

properties = {
    speed = 4.0,
    jump = 8.5,
}

local IDLE, WALK, JUMP = 0, 1, 3
local safe -- the last solid ground it stood on

function on_start(self)
    safe = self.position
end

function on_update(self, dt)
    local s = game.state
    local body = self.CharacterController2D
    local leads = s.active == self.name and not s.ended
    local move = if leads then input.axis("horizontal") else 0
    local up = self.velocity.y
    if leads and body.onGround and (input.pressed("space") or input.pressed("w") or input.pressed("up")) then
        up = properties.jump
        audio.play("Audio/jump.wav", 0.3)
    end
    self.velocity = vec(move * properties.speed, up, 0)

    if move ~= 0 then self.flip_x = move < 0 end
    if not body.onGround then self:play(JUMP, 1, 0)
    elseif move ~= 0 then self:play(WALK, 2, 8)
    else self:play(IDLE, 1, 0) end

    if body.onGround and body.ground and body.ground.tag == "Ground" then safe = self.position end
    if self.position.y < -5 then -- the pit costs some oil
        s.oil = s.oil * 0.9
        self.velocity = vec(0, 0, 0)
        self.position = safe + vec(0, 0.2, 0)
    end

    -- A shade is thin in the light and thick in the dark.
    if self.name == "Gloam" then
        self:set_material_value("lit", math.min(1, (lighting.at(self.position + vec(0, 0.3, 0)))))
    end
end
