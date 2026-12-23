-- A lever that Ember or Gloam pulls with E, once. What it moves has mover.lua, and knows it by name.

function on_update(self, dt)
    local s = game.state
    if s.ended or s[self.name] then return end
    local leads = scene.find(s.active)
    local near = vector.magnitude(leads.position - self.position) < 1.1
    self.SpriteRenderer.material = if near then "engine:Outline" else ""
    if near and input.pressed("e") then
        s[self.name] = true
        s.lever_used = true -- so Ember doesn't put the lantern down too
        self.SpriteRenderer.material = ""
        self.flip_x = true
        audio.play("Audio/lever.wav", 0.7)
        print("game: " .. self.name .. " pulled")
    end
end
