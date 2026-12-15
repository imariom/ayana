-- Player.lua: the hero. Runs (A/D, arrows, the left stick), jumps (the "jump" action), throws pebbles at the mouse
-- ("fire"), stomps slimes from above and gets hurt by them from the side. The same as Player.cs and Player.cpp.
local SPEED, JUMP_SPEED, STOMP_BOUNCE, PEBBLE_SPEED = 6, 12, 8, 12

local spawn
local safe_until = 0 -- game time: hurt again only after this
local reload = 0
local steps = 0
local arrived = false -- at the door: the hero waits there

local function on_ground(self): boolean
    -- Two short rays from inside the capsule to just under its feet; they skip our own body and triggers.
    for _, dx in { -0.2, 0.2 } do
        if physics.raycast(self.position + vec(dx, -0.35, 0), self.position + vec(dx, -0.6, 0), self) then
            return true
        end
    end
    return false
end

local function hurt(self, why: string)
    if game.time() < safe_until then return end
    safe_until = game.time() + 1.5
    game.state.lives -= 1
    print(`game: hurt by {why} at frame {game.frame()}, {game.state.lives} lives left`)
    camera.shake(0.3, 0.3)
    input.rumble(0.4, 0.8, 0.25)
    audio.play("Audio/hit.wav", 0.8)
    events.emit("lives", game.state.lives)
    if game.state.lives <= 0 then
        print("game: game over")
        save.remove("level")
        run(function()
            screen.fade(1, 0.6)
            wait(0.7)
            scene.load("Scenes/Menu.scene")
        end)
        return
    end
    self.position = spawn
    self.velocity = vec(0, 0, 0)
    tween.to(self, "SpriteRenderer.color.a", 0.3, 0.15, { plays = 10, yoyo = true }) -- blink while safe
end

function on_start(self)
    spawn = self.position
    events.on("level_done", function()
        arrived = true
        self.velocity = vec(0, self.velocity.y, 0)
        self:set_anim_float("speed", 0)
        print(`game: the hero took {steps} steps`)
    end)
end

function on_update(self, dt)
    if game.paused() or arrived then return end -- the pause menu has the keys; at the door, the level's over
    local move = input.axis("horizontal")
    local grounded = on_ground(self)
    local vy = self.velocity.y
    if grounded and input.action_pressed("jump") then
        vy = JUMP_SPEED
        audio.play("Audio/jump.wav", 0.6)
    end
    self.velocity = vec(move * SPEED, vy, 0)
    if move < -0.1 then self.flip_x = true elseif move > 0.1 then self.flip_x = false end
    self:set_anim_float("speed", math.abs(move * SPEED))
    self:set_anim_bool("grounded", grounded)

    reload -= dt
    if reload <= 0 and input.action_pressed("fire") then
        reload = 0.3
        local aim = input.mouse_world() - self.position
        local dir = vector.normalize(vec(aim.x, aim.y, 0))
        local pebble = scene.instantiate("Prefabs/Pebble.prefab", self.position + dir * 0.5)
        pebble.velocity = dir * PEBBLE_SPEED
    end

    if self.position.y < -6 then hurt(self, "a fall") end
end

function on_collision_enter(self, other)
    if other.tag ~= "Enemy" then return end
    if self.position.y > other.position.y + 0.4 then
        print(`game: stomped {other.name} at frame {game.frame()}`)
        other:destroy()
        self.velocity = vec(self.velocity.x, STOMP_BOUNCE, 0)
        audio.play("Audio/hit.wav", 0.8)
        events.emit("points", 5)
    else
        hurt(self, other.name)
    end
end

function on_animation_event(self, name)
    if name == "step" then
        steps += 1
        audio.play("Audio/jump.wav", 0.1, 2)
    end
end
