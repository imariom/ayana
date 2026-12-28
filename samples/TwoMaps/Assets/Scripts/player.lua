-- Runs and jumps on both maps. They're one world to it: what's solid in a map is solid here.
properties = { speed = 6, jump = 12.5 }

local IDLE, RUN, JUMP = 0, 1, 5
local home, off_ground, asked = nil, 1, 1 -- seconds since it stood, and since Jump was pressed

function on_start(self)
    home = self.position
    game.state.coins = 0
end

local function back_to_start(self)
    self.velocity = vec(0, 0, 0)
    self.position = home
    camera.shake(0.15, 0.2)
end

function on_update(self, dt)
    local move, up = input.axis("horizontal"), self.velocity.y
    local on_ground = self.CharacterController2D.onGround
    off_ground = on_ground and 0 or off_ground + dt
    asked = (input.pressed("space") or input.pressed("w") or input.pressed("up")) and 0 or asked + dt
    if asked < 0.12 and off_ground < 0.1 then -- a little early or late is fine
        up, asked, off_ground = properties.jump, 1, 1
    end
    self.velocity = vec(move * properties.speed, up, 0)

    if move ~= 0 then self.flip_x = move < 0 end
    if not on_ground then self:play(JUMP, 1, 0)
    elseif move ~= 0 then self:play(RUN, 4, 10)
    else self:play(IDLE, 1, 0) end

    if self.position.y < -3 then back_to_start(self) end
end

function on_trigger_enter(self, other)
    if other.tag == "Enemy" then back_to_start(self) end
    if other.tag == "Exit" then -- a rectangle in the LDtk world: its class is its tag
        print("Out of the caves with " .. game.state.coins .. " coins")
        ui.set_text("Message", "You're out, with " .. game.state.coins .. " of " .. game.state.all .. " coins")
        ui.show("Message", true)
    end
end
