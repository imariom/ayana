-- The storm around the camera, thicker as the time runs out. It only looks: each computer makes its own.
local view, rules, sky, sun, now = nil, nil, nil, nil, 0.25

function on_start(self)
    view, rules, sky, sun = scene.find("Main Camera"), scene.find("Game"), scene.find("Sky"), scene.find("Sun")
end

function on_late_update(self, dt)
    local phase = net.get(rules, "phase", "")
    local want = if phase == "won" then 0 elseif phase == "" then 0.25 else 1 - net.get(rules, "left", 300) / 300
    now += (want - now) * math.min(1, dt * 0.5)
    self.position = view.position + vec(-16, 1, -4) + view.forward * 8
    self.ParticleEmitter3D.rate = 60 + now * 420
    sky.Environment3D.fogDensity = 0.006 + now * 0.05
    sun.Light.intensity = 3 - now * 1.9
    self.AudioSource.volume = 0.18 + now * 0.6
end
