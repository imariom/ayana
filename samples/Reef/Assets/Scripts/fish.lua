-- A fish of the Reef (D-299): it swims across and back, darting now and then; its Animator 2D bends its body
-- faster as it goes faster, and turn_bone tilts its head the way it's rising.
local dir, t, dash = 1, 0, 0
local seed = 0

function on_start(self)
    seed = self.position.y
    dir = seed % 2 < 1 and 1 or -1
end

function on_update(self, dt)
    t = t + dt
    dash = dash - dt
    if dash <= 0 and math.sin(t * 0.43 + seed) > 0.995 then dash = 1.4 end
    local speed = dash > 0 and 4.5 or 1.3
    local rise = math.cos(t * 1.1 + seed) * 0.5
    local p = self.position + vec(dir * speed * dt, rise * dt, 0)
    if p.x > 15 then dir = -1 elseif p.x < -15 then dir = 1 end
    self.position = p
    self.flip_x = dir < 0
    self:set_anim_float("speed", speed)
    self:turn_bone("Head", rise * 20)
end
