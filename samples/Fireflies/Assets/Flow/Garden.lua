-- Written by Flow from Garden.flow. Change the graph: what's changed here is lost. 9066b8acbc4f53bb

count = count or 0
many = many or 8

function on_start(self)
    events.on("caught", function()
        count += 1
        ui.set_text("Count", text.number(count) .. " of " .. text.number(many))
        print(text.number(count) .. " of " .. text.number(many))
        events.emit("lit", count)
        if count >= many then
            events.emit("all_lit")
            audio.play("Sounds/open.wav", 0.7)
            -- Say
            ui.set_text("Message", "Every lantern glows, and the gate is open.")
            timer.after(5, function()
                ui.set_text("Message", "")
            end)
        end
    end)
    screen.fade(0, 1.5)
    -- Say
    ui.set_text("Message", "Catch the fireflies. Walk with WASD or the arrows.")
    timer.after(6, function()
        ui.set_text("Message", "")
    end)
end
