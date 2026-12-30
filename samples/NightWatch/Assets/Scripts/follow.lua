-- Follows the explorer. The mouse or the right stick looks around.
properties = { distance = 5.6, height = 1.5, speed = 0.12 }

local who, rules, turn, tilt = nil, nil, 0, -22

function on_start(self)
    who, rules = scene.find("Explorer"), scene.find("Game")
end

function on_late_update(self, dt)
    if not rules:script("game").playing() and scene.find("Menu").active then -- over the roofs, slowly
        local a = math.rad(time() * 4)
        self.position = vec(math.sin(a) * 25, 17, math.cos(a) * 25)
        self:look_at(vec(0, 0, 0))
        return
    end
    if input.cursor_locked() then
        local m = input.mouse_delta()
        turn -= m.x * properties.speed
        tilt -= m.y * properties.speed
    end
    local pad = input.pad_stick("right")
    turn -= pad.x * 130 * dt
    tilt = math.clamp(tilt + pad.y * 90 * dt, -70, 25)
    local a, b = math.rad(turn), math.rad(tilt)
    local ahead = vec(-math.sin(a) * math.cos(b), math.sin(b), -math.cos(a) * math.cos(b))
    local eye = who.position + vec(0, properties.height, 0)
    local to = eye - ahead * properties.distance
    local hit = physics.cast_sphere(eye, to, 0.25, who)
    if hit then to = eye + (to - eye) * math.max(hit.fraction - 0.02, 0.12) end
    self.position = vec(to.x, math.max(to.y, 0.3), to.z)
    self.rotation_3d = vec(tilt, turn, 0)
end
