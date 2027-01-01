-- Mud on the explorer from walking in the rain (D-460). Each step leaves a splash on the legs or the coat: a copy of "Mud Splash", a decal that is On
-- Character, so it stays on the skin as the legs move. Once the rain is over they dry and fade, the oldest first.
properties = { most = 14 }

local splashes, step, dry, sky, splash = {}, 0, 0, nil, nil

function on_start(self)
    sky, splash = scene.find("Weather"), scene.find("Mud Splash")
end

local function add(self)
    local around, high = math.random() * math.pi * 2, 0.08 + math.random() ^ 2 * 0.55
    local middle = self.position + vec(0, high, 0)
    local one = scene.spawn(splash, middle + vec(math.cos(around), 0, math.sin(around)) * 0.3) -- next to its template: under the explorer
    one:look_at(middle) -- it falls along its -Z, onto the explorer
    local wide = 0.12 + math.random() * 0.16
    one.Decal.size = vec(wide, wide, 0.56)
    table.insert(splashes, one)
end

function on_update(self, dt)
    local wet = sky.Weather.raining
    local v = self.CharacterController3D.velocity
    step = step - dt
    if wet > 0.3 and v.x * v.x + v.z * v.z > 1 and self.position.z > 0.9 and step <= 0 then
        step = 0.42
        if #splashes < properties.most then add(self) end
    end
    dry = if wet < 0.05 then dry + dt else 0
    if dry > 1.5 and #splashes > 0 then
        local old = table.remove(splashes, 1)
        tween.to(old, "Decal.color.a", 0, 1.5, { on_done = function() old:destroy() end })
        dry = 0
    end
end
