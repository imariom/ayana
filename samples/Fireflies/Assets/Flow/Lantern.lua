-- Written by Flow from Lantern.flow. Change the graph: what's changed here is lost. 3042a056d4f322c0

properties = {
    number = 1,  -- Lit when this many are caught
}

function on_start(self)
    events.on("lit", function(message)
        local lit_value = if type(message) == "number" then message else 0
        if lit_value == properties.number then
            tween.to(self, "scale", vec(0.42, 0.42, 0.42), 0.8, {ease = "back"})
            tween.to(self, "Light.intensity", 5, 1.2, {ease = "in_out"})
        end
    end)
end
