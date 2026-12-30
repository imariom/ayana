-- Written by Flow from Firefly.flow. Change the graph: what's changed here is lost. 45e229c88f409dde

properties = {
    pace = range(40, 10, 120, 1),  -- How fast it flies, in degrees a second
}

home = home or vec(0, 0, 0)
turn = turn or 0
caught = caught or false

function on_start(self)
    home = self.position
    -- Each begins somewhere else on its round
    local chance = game.random(0, 360)
    turn = chance
end

function on_update(self, dt)
    -- A caught one only fades away
    if not caught then
        turn += dt * properties.pace
        self.position = home + vec(math.cos(math.rad(turn)), math.sin(math.rad(turn * 3)) * 0.35, math.sin(math.rad(turn)))
        if vector.magnitude(scene.find_tag("Player").position - self.position) < 2 then
            caught = true
            audio.play("Sounds/catch.wav", 0.6)
            events.emit("caught")
            tween.to(self, "scale", vec(0.01, 0.01, 0.01), 0.5, {ease = "in_out", on_done = function()
                self:destroy()
            end})
        end
    end
end
