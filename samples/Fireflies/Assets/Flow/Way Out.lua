-- Written by Flow from Way Out.flow. Change the graph: what's changed here is lost. f184dd62bc313e95

open = open or false

function on_start(self)
    events.on("all_lit", function()
        open = true
    end)
end

function on_update(self)
    if open and vector.magnitude(scene.find_tag("Player").position - self.position) < 3 then
        open = false
        print("Good night")
        ui.set_text("Message", "Good night")
        screen.fade(1, 3)
        timer.after(4, function()
            game.restart()
        end)
    end
end
