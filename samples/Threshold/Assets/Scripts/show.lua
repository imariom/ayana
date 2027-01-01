-- Around the cutscene: Space skips it, and the doors shake the picture as they move.
events.on("doors_move", function()
    camera.shake(0.03, 3.5)
    -- The night's cold colors turn warm. Look Fade says how slowly.
    scene.find("Post Processing").PostProcessing3D.look = "Looks/warm.cube"
end)
events.on("doors_open", function()
    print("The doors are open")
end)
events.on("timeline_finished", function(show)
    print(string.format("The cutscene is over after %.1f seconds", time()))
end)

function on_update(self, dt)
    if self:timeline_playing() and input.pressed("space") then self:finish_timeline() end
end
