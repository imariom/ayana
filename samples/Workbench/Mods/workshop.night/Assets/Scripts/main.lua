-- The lights are out, but for those of the bench. (Its walls are darker too: see Replace/Materials.)
function on_start(self)
    scene.find("Sun").Light.intensity = 0.12
    scene.find("Sky").Environment3D.ambientStrength = 0.12
    for i = 1, 3 do scene.find("Bin Lamp " .. i).Light.range = 6 end
end
