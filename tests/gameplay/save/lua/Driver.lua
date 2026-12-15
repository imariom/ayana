-- Save data parity (tests/gameplay/save): the same as Driver.cs and Driver.cpp. Run 1 saves; game.restart()
-- reloads the store from disk; run 2 reads it back.
local function kind(v): string
    local t = typeof(v)
    return if t == "boolean" then "bool" else t
end
local function r(x: number): number return math.floor(x + 0.5) end
local function fails(fn): boolean return not pcall(fn) end

local runs = 0

function on_start(self)
    runs = save.get("runs", 0) + 1
    save.set("runs", runs)
    print(`parity: run {runs}`)
    if runs == 1 then
        print(`parity: has name {save.has("name")}, missing gives {save.get("missing", "fallback")}, nil default {save.get("missing") == nil}`)
        save.set("name", "Ayana")
        save.set("score", 12.5)
        save.set("alive", true)
        save.set("spawn", vec(1, 2, 3))
        save.set("temp", 1)
        print(`parity: remove temp {save.remove("temp")}, again {save.remove("temp")}`)
        save.set("gone", 5)
        save.set("gone", nil)
        print(`parity: nil removes {not save.has("gone")}`)
        print(`parity: empty key fails {fails(function() save.set("", 1) end)}, object fails {fails(function() save.set("me", self) end)}`)
        print(`parity: bad file name fails {fails(function() save.write("../x", "") end)}, read too {fails(function() save.read("a/b") end)}`)
        save.write("slot1", "level=3;coins=40")
        print(`parity: slot2 missing {save.read("slot2") == nil}`)
        save.flush()
    else
        local spawn = save.get("spawn")
        print(`parity: name {save.get("name")} ({kind(save.get("name"))}), score x10 {r(save.get("score") * 10)} ({kind(save.get("score"))}), alive {save.get("alive")} ({kind(save.get("alive"))})`)
        print(`parity: spawn ({r(spawn.x)},{r(spawn.y)},{r(spawn.z)}) ({kind(spawn)}), temp {save.has("temp")}`)
        print(`parity: slot1 {save.read("slot1")}`)
        print(`parity: remove slot1 {save.remove_file("slot1")}, again {save.remove_file("slot1")}, read {save.read("slot1") == nil}`)
    end
end

function on_update(self, dt)
    if game.frame() == 2 then
        if runs == 1 then game.restart() else game.quit() end
    end
end
