-- One explorer. It's the same script for all of them: input is that of the player whose explorer this is.
properties = { run = 4.4, sprint = 6.4, carry = 2.6 }

local COLORS = { vec(1, 0.62, 0.2), vec(0.25, 0.75, 1), vec(0.45, 1, 0.4), vec(1, 0.35, 0.65) }
local ground, cell, lamp, dust, before, going, slot, mine = nil, nil, nil, nil, nil, 0, 0, false

function on_start(self)
    ground, cell, lamp, dust = scene.find("Desert"), self:find_child("Carried Cell"), self:find_child("Lamp"), self:find_child("Dust")
    before = self.position
end

-- Where it goes: from its player's input and its own state only, so that their computer and the host agree.
function on_fixed_update(self, dt)
    local yaw = math.rad(net.input(self, "yaw", 180)) -- where their camera looks
    local ahead = vec(-math.sin(yaw), 0, -math.cos(yaw))
    local want, velocity = input.action_vector("move"), self.velocity
    local move = vec(-ahead.z * want.x + ahead.x * want.y, 0, ahead.x * want.x + ahead.z * want.y)
    local down, carrying = net.get(self, "down", false), net.get(self, "carrying", false)
    local speed = properties.run
    if carrying then
        speed = if net.get(self, "helped", false) then properties.run else properties.carry -- two carry it faster
    elseif input.action_down("sprint") then
        speed = properties.sprint
    end
    if down then move = vec(0, 0, 0) end
    local up = velocity.y
    if self.CharacterController3D.onGround and not down and not carrying and input.action_pressed("jump") then up = 6.2 end
    self.velocity = vec(move.x * speed, up, move.z * speed)
    if vector.magnitude(move) > 0.1 then
        local facing = -self.forward -- the model looks along +Z
        facing += (vector.normalize(move) + vec(facing.z, 0, -facing.x) * 0.02 - facing) * math.min(1, dt * 11)
        self:look_at(self.position - vec(facing.x, 0, facing.z))
    end
    if net.is_host() and input.action_pressed("use") then events.emit("use", self) end
end

-- How it looks: on every computer, from how it moves there.
function on_update(self, dt)
    if net.mine(self) then
        local view = scene.find("Main Camera")
        net.set_input("yaw", view.rotation_3d.y)
    end
    local carrying, moved = net.get(self, "carrying", false), self.position - before
    before = self.position
    if cell.active ~= carrying then cell.active = carrying end
    if slot ~= net.get(self, "slot", 1) then
        slot = net.get(self, "slot", 1)
        lamp.Light.color = COLORS[(slot - 1) % #COLORS + 1]
    end
    if dt == 0 then return end
    going += (math.min(12, math.sqrt(moved.x ^ 2 + moved.z ^ 2) / dt) - going) * math.min(1, dt * 12)
    local floor = ground:terrain_point(self.position)
    local clip = "Idle"
    if net.get(self, "down", false) then clip = "Crouch Idle"
    elseif floor and self.position.y - floor.y > 0.7 then clip = "Fall"
    elseif going > 5.4 then clip = "Sprint"
    elseif going > 3 then clip = "Run"
    elseif going > 0.4 then clip = "Walk" end
    if self.Animator3D.clip ~= clip then self:play_clip(clip, 0.18) end
    dust.ParticleEmitter3D.rate = if clip == "Sprint" then 26 elseif clip == "Run" then 14 else 0
end
