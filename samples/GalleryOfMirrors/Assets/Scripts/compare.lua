-- Three ways to make a reflection (Gallery of Mirrors, D-385).
local ways = {
    { name = "1  Traced: all of the hall, as it is now", traced = 1, screen = 0 },
    { name = "2  From the screen: only what's in the picture", traced = 0, screen = 1 },
    { name = "3  From a probe: the hall as it was at the start", traced = 0, screen = 0 },
}

local view

function on_start(self)
    view = scene.find("Main Camera")
    game.state.way = 1
end

function on_update(self, dt)
    for i, way in ways do
        if input.pressed(tostring(i)) then
            game.state.way = i
            scene.find("Main Camera").PostProcessing3D.tracedReflections = way.traced
            scene.find("Main Camera").PostProcessing3D.screenReflections = way.screen
            ui.set_text("Way", way.name)
        end
    end
    if input.pressed("f") then -- every pixel traced, or fewer and put together over several pictures
        scene.find("Main Camera").PostProcessing3D.renderScale = scene.find("Main Camera").PostProcessing3D.renderScale < 1 and 1 or 0.67
    end
end
