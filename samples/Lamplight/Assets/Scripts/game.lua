-- The rules: who the player leads, how much oil is left, and when it's won or lost.
-- What every script needs to know is in game.state: active, oil, lit, carried, ended, and the levers by name.

properties = {
    burn_seconds = 90, -- a full lantern burns this long
}

local ember, gloam, gate, marker, bar, hint, panel, panel_text

-- What to say, by what has been done.
local function advice()
    local s = game.state
    if not s["Bridge Lever"] then
        if s.active == "Ember" then return "Walk near the crate, so its shadow lies across the pit. TAB: lead Gloam" end
        return "Gloam can walk on shadows. Over the crate, across the pit, and pull the lever with E"
    end
    if not s["Lift Lever"] then
        if s.active == "Ember" then return "A light set down low throws shadows up. E: put the lantern down before the crate" end
        return "Climb the shadow to the top of the cliff"
    end
    return "Bring both of them to the gate"
end

function on_enable(self)
    local s = game.state
    s.active, s.oil, s.lit, s.carried, s.ended = "Ember", 1, true, true, nil
    s["Bridge Lever"], s["Lift Lever"] = false, false
end

function on_start(self)
    ember, gloam, gate = scene.find("Ember"), scene.find("Gloam"), scene.find("Gate")
    marker, bar, hint = scene.find("Marker"), scene.find("Oil"), scene.find("Hint")
    gate:set_material_value("glow", 1, 0.75, 0.35)
    panel, panel_text = scene.find("End Panel"), scene.find("End Text")
end

local function finish(how, text)
    game.state.ended = how
    panel.active = true
    panel_text.UiText.text = text
    print("game: " .. how)
end

function on_update(self, dt)
    local s = game.state
    if s.ended then
        if input.pressed("enter") then scene.load(scene.current()) end
        return
    end
    if input.pressed("tab") then
        s.active = if s.active == "Ember" then "Gloam" else "Ember"
        scene.find("Camera").CameraFollow2D.target = scene.find(s.active)
        audio.play("Audio/switch.wav", 0.5)
    end
    local leads = scene.find(s.active)
    marker.position = leads.position + vec(0, 1.05 + math.sin(game.time() * 4) * 0.05, 0)

    if s.lit then s.oil = math.max(0, s.oil - dt / properties.burn_seconds) end
    bar.UiProgressBar.value = s.oil
    hint.UiText.text = advice()

    local function there(who) return math.abs(who.position.x - gate.position.x) < 1.2 and math.abs(who.position.y - gate.position.y) < 1.5 end
    local arrived = (if there(ember) then 1 else 0) + (if there(gloam) then 1 else 0)
    gate:set_material_value("strength", 0.5 + arrived)
    if arrived == 2 then
        audio.play("Audio/win.wav", 0.7)
        finish("won", "Home before the light went out.\nENTER: again")
    elseif s.oil <= 0 then
        finish("lost", "The lantern is dry.\nENTER: try again")
    end
end
