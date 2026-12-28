-- The camera behind the explorer. The mouse turns it while its button is held, Q and E turn it too, and it stays inside the hall.
local who, around, tilt, last = nil, 0, 12, nil

function on_start(self)
    who = scene.find("Explorer")
end

function on_late_update(self, dt)
    local mouse = input.mouse_position()
    if last and input.mouse_down("left") then
        around = around - (mouse.x - last.x) * 0.3
        tilt = math.clamp(tilt + (mouse.y - last.y) * 0.2, -8, 50)
    end
    last = mouse
    around = around + ((input.down("q") and 1 or 0) - (input.down("e") and 1 or 0)) * 90 * dt
    local a, b = math.rad(around), math.rad(tilt)
    local eyes = who.position + vec(0, 1.35, 0)
    local at = eyes + vec(math.sin(a) * math.cos(b), math.sin(b), math.cos(a) * math.cos(b)) * 3.4
    self.position = vec(math.clamp(at.x, -5.6, 5.6), math.clamp(at.y, 0.3, 5.0), math.clamp(at.z, -15.6, 7.6))
    self:look_at(eyes + vec(0, 0.15, 0))
end
