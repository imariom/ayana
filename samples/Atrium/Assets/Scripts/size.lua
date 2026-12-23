-- How large the 3D picture is drawn before it's brought to full size (D-363): 1 full, 2 three quarters, 3 two thirds, 4 half.
local sizes = { 1, 0.75, 0.67, 0.5 }

function on_update(self, dt)
    for key, size in sizes do
        if input.pressed(tostring(key)) then self.PostProcessing3D.renderScale = size end
    end
end
