-- Walks the trail by itself, once a round through the grass beside it and into the cave, until you take over with WASD or the arrows. The steps ask the ground what they're on.
properties = { speed = 3.2 }

local trail = { vec(46, 0, 4), vec(44, 0, 20), vec(52, 0, 30), vec(35, 0, 34), vec(44, 0, 38), vec(50, 0, 42), vec(56, 0, 47.5), vec(61, 0, 53), vec(64, 0, 60), vec(70, 0, 64), vec(75, 0, 63), vec(69, 0, 67), vec(64, 0, 60), vec(61, 0, 53), vec(56, 0, 47.5), vec(50, 0, 42), vec(44, 0, 38), vec(35, 0, 34), vec(20, 0, 45), vec(3, 0, 50), vec(-15, 0, 47), vec(-30, 0, 38), vec(-41, 0, 24), vec(-47, 0, 7), vec(-46, 0, -11), vec(-38, 0, -28), vec(-25, 0, -41), vec(-8, 0, -48), vec(10, 0, -47), vec(26, 0, -39), vec(38, 0, -26), vec(45, 0, -11) }
local tone = { Grass = 0.75, Rock = 1.25, Snow = 0.55, Gravel = 1, Sand = 0.6, Moss = 0.65, Scree = 1.15, Heather = 0.7 }
local at, step, mine, ground, on, seen, view, under = 2, 0, false, nil, "", nil, nil, false -- it starts at the first

function on_start(self)
    ground, view = scene.find("Valley"), scene.find("Main Camera")
end

local function keys()
    local x, z = 0, 0
    if input.down("d") or input.down("right") then x = x + 1 end
    if input.down("a") or input.down("left") then x = x - 1 end
    if input.down("s") or input.down("down") then z = z + 1 end
    if input.down("w") or input.down("up") then z = z - 1 end
    if x == 0 and z == 0 then return nil end
    local ahead = view.forward -- as the camera sees it
    local way = vector.normalize(vec(ahead.x, 0, ahead.z))
    return vec(-way.z * x - way.x * z, 0, way.x * x - way.z * z)
end

local function onward(self)
    local to = trail[at] - self.position
    if to.x * to.x + to.z * to.z < 1 then at = at % #trail + 1 end
    return vec(to.x, 0, to.z)
end

function on_update(self, dt)
    local way = keys()
    if way then mine = true end
    if not mine then way = onward(self) end
    local body = self.CharacterController3D
    way = if way then vector.normalize(way) else vec(0, 0, 0)
    body.velocity = vec(way.x * properties.speed, body.velocity.y, way.z * properties.speed)
    local moving = way.x ~= 0 or way.z ~= 0
    local clip = if moving then "Walk" else "Idle"
    if self.Animator3D.clip ~= clip then self:play_clip(clip) end
    if not moving then return end
    self:look_at(self.position - way)
    step = step - dt
    if step > 0 then return end
    step = 0.36
    local roof = physics.raycast_3d(self.position + vec(0, 1.5, 0), self.position + vec(0, 60, 0), self) ~= nil
    if roof ~= under then
        print(if roof then "Into the cave" else "Out of the cave")
        under = roof
    end
    on = ground:terrain_layer(self.position)
    if on ~= seen then
        print("On " .. on)
        seen = on
    end
    self.AudioSource.pitch = (tone[on] or 1) * (0.92 + math.random() * 0.16)
    self:play_sound()
end
