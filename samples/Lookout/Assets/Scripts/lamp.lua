-- Lit when it gets dark, and in the worst weather.
properties = { bright = 14 }

local sky

function on_start(self)
    sky = scene.find("Weather")
end

function on_update(self, dt)
    local w = sky.Weather
    local wanted = if w.daylight < 0.45 or w.raining > 0.8 then properties.bright else 0
    self.Light.intensity = self.Light.intensity + (wanted - self.Light.intensity) * math.min(1, dt * 3)
end
