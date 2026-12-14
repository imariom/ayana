-- Timers and events parity (tests/gameplay/callbacks): the same as Listener.cs and Listener.cpp.
local function describe(v): string
    if v == nil then return "nil" end
    local t = typeof(v)
    if t == "number" then return tostring(math.floor(v + 0.5)) end
    if t == "vector" then return `({math.floor(v.x + 0.5)},{math.floor(v.y + 0.5)},{math.floor(v.z + 0.5)})` end
    if t == "Entity" then return `entity {v.name}` end
    return tostring(v)
end

function on_start(self)
    events.on("hit", function(v) print(`parity: listener got {describe(v)} at frame {game.frame()}`) end)
    events.on("ping", function()
        print("parity: listener got ping, sends pong")
        events.emit("pong", "from listener")
    end)
end
