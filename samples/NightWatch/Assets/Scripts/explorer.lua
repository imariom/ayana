-- The explorer. How loud their steps are and how well they're seen depends on how they go and on the light they're in.
properties = { walk = 2.7, run = 5.2, crouch = 1.5 }

local model, view, body, crouched, step, seen = nil, nil, nil, false, 0, 1
local going, spot = 0, nil

function on_start(self)
    model, view, body, spot = self:find_child("Look"), scene.find("Main Camera"), self.CharacterController3D, self.position
end

function on_fixed_update(self, dt)
    local want = if scene.find("Game"):script("game").playing() then input.action_vector("move") else vec(0, 0, 0)
    local a = math.rad(view.rotation_3d.y)
    local ahead = vec(-math.sin(a), 0, -math.cos(a))
    local move = vec(-ahead.z * want.x + ahead.x * want.y, 0, ahead.x * want.x + ahead.z * want.y)
    local speed = if crouched then properties.crouch elseif input.action_down("run") then properties.run else properties.walk
    self.velocity = vec(move.x * speed, self.velocity.y, move.z * speed)
    if vector.magnitude(move) > 0.1 then
        local facing = self.forward
        facing += (vector.normalize(move) + vec(facing.z, 0, -facing.x) * 0.02 - facing) * math.min(1, dt * 11)
        self:look_at(self.position + vec(facing.x, 0, facing.z))
    end
end

function on_update(self, dt)
    if dt == 0 then return end
    local game = scene.find("Game"):script("game")
    if not game.playing() then return end
    if input.action_pressed("crouch") then crouched = not crouched end
    local moved = self.position - spot
    spot = self.position
    going += (math.min(8, math.sqrt(moved.x ^ 2 + moved.z ^ 2) / dt) - going) * math.min(1, dt * 12)

    -- Steps: running is heard from far away, crouching isn't heard at all.
    step += dt * going
    if step > 1.5 then
        step = 0
        if not crouched then senses.noise(self.position, if going > 4 then 10 else 2.6, self) end
    end
    -- Low, and out of the light, one's hard to see. Behind something as high as one's middle, one isn't seen.
    local light = math.clamp(lighting.at(self.position + vec(0, 1, 0)) * 2.2, 0, 1)
    seen += ((0.4 + 0.6 * light) * (if crouched then 0.65 else 1) - seen) * math.min(1, dt * 6)
    self.Noticeable.visibility = seen
    self.Noticeable.middle = vec(0, if crouched then 0.7 else 1.25, 0)

    local clip = if crouched then (if going > 0.3 then "Crouch Walk" else "Crouch Idle")
        elseif going > 4 then "Run" elseif going > 0.3 then "Walk" else "Idle"
    if model.Animator3D.clip ~= clip then model:play_clip(clip, 0.18) end
    if input.action_pressed("throw") then game.throw() end
end

function visible() return seen end
