-- Written by Flow from Leaf.flow. Change the graph: what's changed here is lost. e6b5c89099280220

properties = {
    aside = 1,  -- How far this half of the gate goes, and which way
}

function on_start(self)
    events.on("all_lit", function()
        timer.after(1, function()
            tween.to(self, "position.x", properties.aside, 2, {ease = "in_out"})
        end)
    end)
end
