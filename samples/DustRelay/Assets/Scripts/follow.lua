-- Follows this computer's own explorer. The mouse or the right stick looks around.
properties = { distance = 5.4, height = 1.55, speed = 0.12 }

local who, ground, turn, tilt = nil, nil, 180, -7

function on_start(self)
    ground = scene.find("Desert")
end

local function mine()
    for _, it in scene.find_all("Explorer") do
        if net.mine(it) then return it end
    end
    return nil
end

function on_late_update(self, dt)
    if not who or not who.exists then
        who = mine()
        turn, tilt = if who then 180 else turn, -7 -- behind it, wherever the menu's view had got to
    end
    if not who then -- the menu: around the relay, slowly
        turn += dt * 3
        local a = math.rad(turn)
        self.position = vec(math.sin(a) * 20, 12.5, math.cos(a) * 20)
        self:look_at(vec(0, 10, 0))
        return
    end
    if input.cursor_locked() then
        local m = input.mouse_delta()
        turn -= m.x * properties.speed
        tilt -= m.y * properties.speed
    end
    local pad = input.pad_stick("right")
    turn -= pad.x * 130 * dt
    tilt = math.clamp(tilt + pad.y * 90 * dt, -60, 40)
    local a, b = math.rad(turn), math.rad(tilt)
    local ahead = vec(-math.sin(a) * math.cos(b), math.sin(b), -math.cos(a) * math.cos(b))
    local eye = who.position + vec(0, properties.height, 0)
    local to = eye - ahead * properties.distance
    local hit = physics.cast_sphere(eye, to, 0.25, who)
    if hit then to = eye + (to - eye) * math.max(hit.fraction - 0.02, 0.1) end
    local floor = ground:terrain_point(to)
    if floor and to.y < floor.y + 0.4 then to = vec(to.x, floor.y + 0.4, to.z) end
    self.position = to
    self.rotation_3d = vec(tilt, turn, 0)
end
