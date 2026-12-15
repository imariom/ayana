-- Timers and events parity (tests/gameplay/callbacks): the same as Driver.cs and Driver.cpp.
local ticks = 0
local tick = 0
local hit = 0

local function describe(v): string
    if v == nil then return "nil" end
    local t = typeof(v)
    if t == "number" then return tostring(math.floor(v + 0.5)) end
    if t == "vector" then return `({math.floor(v.x + 0.5)},{math.floor(v.y + 0.5)},{math.floor(v.z + 0.5)})` end
    if t == "Entity" then return `entity {v.name}` end
    return tostring(v)
end

function on_start(self)
    timer.after(0.5, function() print(`parity: after 0.5 at frame {game.frame()}`) end)
    timer.after(0, function() print(`parity: after 0 at frame {game.frame()}`) end)
    tick = timer.every(0.25, function()
        ticks += 1
        print(`parity: tick {ticks} at frame {game.frame()}`)
        if ticks == 3 then print(`parity: tick cancels itself {timer.cancel(tick)}`) end
    end)
    local never = timer.after(1, function() print("parity: a cancelled timer ran") end)
    print(`parity: cancel {timer.cancel(never)}, again {timer.cancel(never)}`)
    hit = events.on("hit", function(v) print(`parity: driver got {describe(v)}`) end)
    events.on("pong", function(v) print(`parity: driver got pong {describe(v)}`) end)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 10 then
        print(`parity: emit ran {events.emit("hit", 5)}`)
    elseif f == 11 then
        events.emit("hit", "text")
        events.emit("hit", true)
        events.emit("hit", vec(1, 2, 3))
        events.emit("hit", self)
        events.emit("hit")
    elseif f == 12 then
        print(`parity: off {events.off(hit)}, again {events.off(hit)}`)
        print(`parity: emit ran {events.emit("hit", 7)}`)
        print(`parity: nobody listens {events.emit("nothing")}`)
    elseif f == 13 then
        print(`parity: ping ran {events.emit("ping")}`)
    elseif f == 14 then
        scene.find("Listener"):destroy()
    elseif f == 15 then
        print(`parity: after the listener went, emit ran {events.emit("hit", 1)}`)
    elseif f == 50 then
        game.pause()
        timer.after(0.25, function() print(`parity: paused timer at frame {game.frame()}`) end)
    elseif f == 80 then
        game.resume() -- the 0.25 s timer fires 15 frames of game time later: frame 95
    elseif f == 100 then
        game.quit()
    end
end
