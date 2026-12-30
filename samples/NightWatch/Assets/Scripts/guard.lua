-- A guard. What it does is in Guard.behavior; here's what only this game knows: calling the others, catching, and how it looks.
-- The Senses and the Behavior Tree are on this object, which faces where it goes. The model looks the other way, so it's on a child.
local model, lantern, round, before, going = nil, nil, nil, nil, 0
local CALM, UNSURE, SURE = vec(1, 0.78, 0.45), vec(1, 0.55, 0.12), vec(1, 0.16, 0.1)

function on_start(self)
    model, lantern, before = self:find_child(self.name .. " Model"), self:find_child(self.name .. " Lantern"), self.position
    round = scene.find((self.name:gsub("Guard", "Round")))
    ai.set(self, "round", round)
end

-- Back to its round, as if nothing had been.
function home(self)
    senses.forget(self)
    ai.restart(self)
    ai.set(self, "round", round)
    self.position = scene.find(round.name .. " 1").position
    before = self.position
end

-- "do call": those near enough come to help.
function call(self)
    audio.play("Sounds/call.wav", 0.5)
    for _, other in scene.find_all("Guard") do
        if other ~= self and vector.magnitude(other.position - self.position) < 17 then ai.set(other, "help", senses.place(self)) end
    end
end

-- "do catch wait=true": it goes on once the thief is back at the gate.
function catch(self)
    events.emit("caught", self)
    timer.after(1.2, function() ai.finish(self) end)
end

function on_update(self, dt)
    if dt == 0 then return end
    local moved = self.position - before
    before = self.position
    going += (math.sqrt(moved.x ^ 2 + moved.z ^ 2) / dt - going) * math.min(1, dt * 10)
    local clip = if going > 3 then "Run" elseif going > 0.3 then "Walk" else "Idle"
    if model.Animator3D.clip ~= clip then model:play_clip(clip, 0.2) end
    -- Its lantern says how sure it is.
    local want = if senses.target(self) then SURE elseif senses.how(self) ~= "" then UNSURE else CALM
    local now = lantern.Light.color
    lantern.Light.color = now + (want - now) * math.min(1, dt * 8)
end
