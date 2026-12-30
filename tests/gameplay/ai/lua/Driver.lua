-- AI parity (tests/gameplay/ai): the same as Driver.cs and Driver.cpp.
function on_start(self)
    print(`parity: {ai.get(self, "alarm")} {ai.get(self, "count")} {ai.get(self, "word")} {ai.get(self, "spot").y} {ai.get(self, "who") == nil}`)
    ai.set(self, "word", "loud")
    ai.set(self, "spot", self.position)
    ai.set(self, "who", self)
    print(`parity: {ai.get(self, "word")} {ai.get(self, "spot").y} {ai.get(self, "who").name}`)
    ai.set(self, "who", nil)
    print(`parity: {(pcall(ai.get, self, "nothing"))}`)
    print(`parity: {(pcall(ai.step, scene.find("Thief")))} {ai.finish(self)}`)
    events.on("looked", function(who) print(`parity: {who.name} looked, count {ai.get(self, "count")}`) end)
    events.on("noticed", function(who) print(`parity: {who.name} noticed {senses.target(who).name}`) end)
    events.on("lost", function(who) print(`parity: {who.name} lost them`) end)
end

function shout(self)
    print(`parity: shouts at {ai.get(self, "who").name}, on {ai.step(self)}`)
    timer.after(0.5, function() print(`parity: finished {ai.finish(self)}`) end)
end

function on_update(self, dt)
    local f, thief = game.frame(), scene.find("Thief")
    if f == 20 then
        senses.noise(vec(3, 0, 0), 9, thief)
        print(`parity: heard at {senses.place(self).x}, {senses.how(self)}, sees {senses.sees(self)}`)
    elseif f == 60 then
        thief.position = vec(5, 0.7, 0) -- where it looks now
    elseif f == 120 then
        print(`parity: alarm {ai.get(self, "alarm")}, {ai.step(self)}, sure {senses.sure(self, thief)}`)
        ai.stop(self)
    elseif f == 125 then
        print(`parity: stopped '{ai.step(self)}'`)
        thief:destroy()
    elseif f == 130 then
        ai.restart(self)
        print(`parity: again {ai.get(self, "alarm")} {ai.get(self, "count")}`)
        senses.hurt(self, nil, vec(0, 0, 7))
        print(`parity: {senses.how(self)} from {senses.place(self).z}`)
    elseif f == 140 then
        senses.forget(self)
        print(`parity: {senses.place(self) == nil} {senses.target(self) == nil}`)
        game.quit()
    end
end
