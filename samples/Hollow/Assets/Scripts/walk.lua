-- Walks a round by itself, to the music box and to the spring, until you take over with WASD or the arrows.
properties = { speed = 2 }

local round = {
    { x = -1, z = 0 }, { x = -5.4, z = 0, wait = 4, says = "At the music box" }, { x = -1, z = 0 }, { x = 3, z = 0 },
    { x = 16, z = 0, wait = 4, says = "At the spring" }, { x = 3, z = 0 }, { x = 0, z = 5 },
}
local at, waited, step, mine = 1, 0, 0, false

local function keys()
    local x, z = 0, 0
    if input.down("d") or input.down("right") then x = x + 1 end
    if input.down("a") or input.down("left") then x = x - 1 end
    if input.down("s") or input.down("down") then z = z + 1 end
    if input.down("w") or input.down("up") then z = z - 1 end
    return x, z
end

local function onward(self, dt)
    local to = round[at]
    local x, z = to.x - self.position.x, to.z - self.position.z
    if x * x + z * z > 0.02 then return x, z end
    if waited == 0 and to.says then print(to.says) end
    waited = waited + dt
    if waited >= (to.wait or 0) then at, waited = at % #round + 1, 0 end
    return 0, 0
end

function on_update(self, dt)
    local x, z = keys()
    if x ~= 0 or z ~= 0 then mine = true end
    if not mine then x, z = onward(self, dt) end
    local moving = x ~= 0 or z ~= 0
    local way = if moving then vector.normalize(vec(x, 0, z)) else vec(0, 0, 0)
    local body = self.CharacterController3D
    body.velocity = vec(way.x * properties.speed, body.velocity.y, way.z * properties.speed)
    local clip = if moving then "Walk" else "Idle"
    if self.Animator3D.clip ~= clip then self:play_clip(clip) end
    if not moving then return end
    self:look_at(self.position - way)
    step = step - dt
    if step <= 0 then
        step = 0.42
        self.AudioSource.pitch = 0.9 + math.random() * 0.2
        self:play_sound() -- a placed sound too, so the steps echo where the explorer is
    end
end
