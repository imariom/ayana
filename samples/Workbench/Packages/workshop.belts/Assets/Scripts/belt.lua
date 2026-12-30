-- A belt, 2 long: what has a Rigidbody 3D and lies on it is carried along its right side (the X axis).
properties = {
    speed = range(1.6, 0, 6),
    forwards = true,
}

local slats, along = {}, 0

function on_start(self)
    for i = 1, 5 do slats[i] = self:find_child("Slat " .. i) end
end

-- For other scripts: scene.find("Belt"):script("belt").reverse()
function reverse()
    properties.forwards = not properties.forwards
end

function on_fixed_update(self, dt)
    local way = self.right
    local want = if properties.forwards then properties.speed else -properties.speed
    for _, it in physics.overlap_box_3d(self.position + vec(0, 0.65, 0), vec(2, 0.4, 0.9), self.rotation_3d) do
        if it:has("RigidBody3D") then
            local v = it.velocity
            it.velocity = v + way * (want - vector.dot(v, way)) * math.min(1, dt * 12) -- across it, and up, they stay free
        end
    end
end

function on_update(self, dt)
    along = (along + (if properties.forwards then properties.speed else -properties.speed) * dt) % 0.4
    for i, slat in slats do slat.local_position = vec(-1 + (i - 1) * 0.4 + along, 0.405, 0) end
end
