-- The relay's sockets, one for each cell it needs, and its light when it's on.
local rules, seen = nil, ""

function on_start(self)
    rules = scene.find("Game")
end

function on_update(self, dt)
    local done, needed, phase = net.get(rules, "done", 0), net.get(rules, "needed", 4), net.get(rules, "phase", "")
    local now = done .. "/" .. needed .. phase
    if now == seen then return end
    seen = now
    for i = 1, 8 do
        scene.find("Socket " .. i).active = i <= needed
        scene.find("Charge " .. i).active = i <= done
    end
    scene.find("Beam").active = phase == "won"
end
