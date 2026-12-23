-- Changes the weather every so often, until you choose with 1 to 7. The Weather and Time component does the rest.
properties = { every = 22 }

local kinds = { "Clear", "Cloudy", "Overcast", "Fog", "Rain", "Storm", "Snow" }
local round = { "Rain", "Storm", "Cloudy", "Fog", "Clear", "Snow", "Overcast" }
local at, waited, mine, was = 0, 0, false, 0
local rain, thunder, words

function on_start(self)
    rain, thunder, words = scene.find("Rain Sound"), scene.find("Thunder"), scene.find("Hint")
end

local function become(self, kind)
    self.Weather.kind = kind
    print("Weather: " .. kind)
end

function on_update(self, dt)
    local w = self.Weather
    for i, kind in kinds do
        if input.pressed(tostring(i)) then
            mine = true
            become(self, kind)
        end
    end
    waited = waited + dt
    if not mine and waited > properties.every then
        at, waited = at % #round + 1, 0
        become(self, round[at])
    end
    rain.AudioSource.volume = w.raining * 0.7
    if w.flash > 0.5 and was <= 0.5 then -- the light first, then the thunder
        timer.after(0.4 + math.random() * 1.5, function()
            thunder.AudioSource.pitch = 0.75 + math.random() * 0.4
            thunder:play_sound()
        end)
    end
    was = w.flash
    words.UiText.text = string.format("%02d:%02d  %s\n1 to 7: the weather. WASD: walk", math.floor(w.hour), math.floor(w.hour % 1 * 60), tostring(w.kind))
end
