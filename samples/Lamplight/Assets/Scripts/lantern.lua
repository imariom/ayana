-- The lantern: Ember holds it up high, or puts it down. How high it is decides where the shadows go: from above a crate's top they fall
-- away, from below it they climb.

properties = {
    held = 0.85,  -- above Ember's middle
    reach = 1.2,
}

local ember, full

function on_start(self)
    ember = scene.find("Ember")
    full = self.Light2D.intensity
end

-- After everyone has moved, so it doesn't lag behind the hand.
function on_late_update(self, dt)
    local s = game.state
    local leads = s.active == "Ember" and not s.ended
    if leads and input.pressed("e") and not s.lever_used then
        if s.carried then
            if ember.CharacterController2D.onGround then
                s.carried = false
                self.position = ember.position + vec(0, -0.25, 0)
                audio.play("Audio/switch.wav", 0.6)
            end
        elseif vector.magnitude(self.position - ember.position) < properties.reach then
            s.carried = true
            audio.play("Audio/switch.wav", 0.6)
        end
    end
    s.lever_used = false
    if leads and input.pressed("q") then s.lit = not s.lit end -- shut it to save oil

    if s.carried then self.position = ember.position + vec(if ember.flip_x then -0.3 else 0.3, properties.held, 0) end
    -- It flickers, more when there's little oil left.
    local shake = if s.oil < 0.2 then 0.25 else 0.06
    self.Light2D.intensity = full * (1 - shake * (0.5 + 0.5 * math.sin(game.time() * 11) * math.sin(game.time() * 7.3)))
    self.Light2D.enabled = s.lit and s.oil > 0
    self.SpriteRenderer.emissive = if self.Light2D.enabled then 1 else 0
    self.active = true
end
