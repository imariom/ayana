-- Hovers around its place until the lantern touches it, and then goes with the wanderer.
local home, t, caught = nil, 0, nil

function on_start(self)
    home, t = self.position, self.position.x * 1.7
end

function on_update(self, dt)
    t = t + dt
    if caught then
        local turn = t * 1.4 + caught * math.pi * 2 / 7
        local to = scene.find("Wanderer").position + vec(math.cos(turn) * 0.95, 0.75 + math.sin(turn) * 0.32, 0)
        self.position = self.position + (to - self.position) * math.min(1, dt * 4)
        return
    end
    self.position = home + vec(math.sin(t * 0.9) * 0.35, math.sin(t * 1.7) * 0.22, 0)
    local tip = game.state.lantern
    if tip and vector.magnitude(tip - self.position) < 0.5 then
        caught = game.state.found -- its place in the ring around the wanderer
        game.state.found = caught + 1
        self.tag = "Caught"
        ui.set_text("Count", "Fireflies " .. caught + 1 .. " / " .. caught + 1 + #scene.find_all("Firefly"))
        if #scene.find_all("Firefly") == 0 then
            ui.show("Done", true)
            print("All the fireflies are found")
        end
    end
end
