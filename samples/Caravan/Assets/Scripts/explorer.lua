-- The explorer: walks, dashes and pulls the cloak over their head. What they have, know and are asked to do is in the packages' scripts beside this one.
local look, view, spot, going = nil, nil, nil, 0
local cloaked = 0

function on_start(self)
    look, view, spot = self:find_child("Look"), scene.find("Main Camera"), self.position
    events.on("ability:cloak", function() cloaked = 9 end)
end

function on_fixed_update(self, dt)
    local want = if scene.find("Game"):script("game").playing() then input.action_vector("move") else vec(0, 0, 0)
    local a = math.rad(view.rotation_3d.y)
    local ahead = vec(-math.sin(a), 0, -math.cos(a))
    local move = vec(-ahead.z * want.x + ahead.x * want.y, 0, ahead.x * want.x + ahead.z * want.y)
    local speed = self:script("stats").get("speed") -- a dash changes it for a moment
    self.velocity = vec(move.x * speed, self.velocity.y, move.z * speed)
    if vector.magnitude(move) > 0.1 then
        local facing = self.forward
        facing += (vector.normalize(move) + vec(facing.z, 0, -facing.x) * 0.02 - facing) * math.min(1, dt * 11)
        self:look_at(self.position + vec(facing.x, 0, facing.z))
    end
end

function on_update(self, dt)
    if dt == 0 then return end
    local moved = self.position - spot
    spot = self.position
    going += (math.min(15, math.sqrt(moved.x ^ 2 + moved.z ^ 2) / dt) - going) * math.min(1, dt * 14)
    cloaked = math.max(cloaked - dt, 0)
    if scene.find("Game"):script("game").playing() then
        if input.action_pressed("dash") and going > 1 then self:script("abilities").use("dash") end
        if input.action_pressed("cloak") then self:script("abilities").use("cloak") end
    end
    local clip = if going > 7 then "Sprint" elseif going > 2.6 then "Run" elseif going > 0.3 then "Walk" else "Idle"
    if look.Animator3D.clip ~= clip then look:play_clip(clip, 0.18) end
    look.MeshRenderer.material.baseColor = if cloaked > 0 then vec(0.45, 0.6, 1) else vec(1, 1, 1)
end
