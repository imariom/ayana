-- How large the 3D picture is drawn before it's brought to full size (D-363): 1 full, 2 three quarters, 3 two thirds, 4 half.
-- 5: as small as it takes for 120 frames a second (D-459), and 1 to 4 end that.
local sizes = { 1, 0.75, 0.67, 0.5 }

function on_update(self, dt)
    for key, size in sizes do
        if input.pressed(tostring(key)) then
            self.PostProcessing3D.renderScale = size
            self.PostProcessing3D.targetFps = 0
        end
    end
    if input.pressed("5") then
        self.PostProcessing3D.renderScale = 1
        self.PostProcessing3D.targetFps = 120
    end
end
