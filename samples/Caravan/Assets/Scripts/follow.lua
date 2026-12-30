-- Follows the explorer. The mouse or the right stick looks around.
properties = { distance = 6, height = 1.6, speed = 0.12 }

local who, rules, turn, tilt = nil, nil, 20, -14

function on_start(self)
    who, rules = scene.find("Explorer"), scene.find("Game")
end

function on_late_update(self, dt)
    if input.cursor_locked() and rules:script("game").playing() then
        local m = input.mouse_delta()
        turn -= m.x * properties.speed
        tilt -= m.y * properties.speed
        local pad = input.pad_stick("right")
        turn -= pad.x * 130 * dt
        tilt += pad.y * 90 * dt
    end
    tilt = math.clamp(tilt, -60, 20)
    local a, b = math.rad(turn), math.rad(tilt)
    local ahead = vec(-math.sin(a) * math.cos(b), math.sin(b), -math.cos(a) * math.cos(b))
    local eye = who.position + vec(0, properties.height, 0)
    local to = eye - ahead * properties.distance
    local hit = physics.cast_sphere(eye, to, 0.25, who)
    if hit then to = eye + (to - eye) * math.max(hit.fraction - 0.02, 0.15) end
    self.position = to
    self.rotation_3d = vec(tilt, turn, 0)
end
