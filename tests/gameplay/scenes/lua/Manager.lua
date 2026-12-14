-- Scenes parity (tests/gameplay/scenes): the same as Manager.cs and Manager.cpp. Kept across loads.
local function has(name: string): string
    return if scene.find(name) ~= nil then "yes" else "no"
end

function on_start(self)
    self.keep_on_load = true
    print(`parity: manager starts in {scene.current()} keep {self.keep_on_load} level1 {has("Level1Thing")}`)
    local ok = pcall(scene.load, "Scenes/Missing.scene")
    print(`parity: loading a missing scene fails {not ok}, current {scene.current()}`)
    print(`parity: hud loaded {scene.is_loaded("Scenes/Hud.scene")}, unload it {scene.unload("Scenes/Hud.scene")}`)
    timer.frames(11, function() print(`parity: manager timer at frame {game.frame()} in {scene.current()}`) end)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 3 then
        scene.load_additive("Scenes/Hud.scene")
        print(`parity: frame 3 asks for the hud, loaded {scene.is_loaded("Scenes/Hud.scene")} hud {has("HudThing")}`)
    elseif f == 6 then
        print(`parity: frame 6 unloads the hud {scene.unload("Scenes/Hud.scene")}`)
    elseif f == 7 then
        print(`parity: frame 7 hud {has("HudThing")} loaded {scene.is_loaded("Scenes/Hud.scene")}`)
        scene.load_additive("Scenes/Hud.scene")
    elseif f == 9 then
        scene.load("Scenes/Level2.scene")
        print(`parity: frame 9 asks for level 2, current {scene.current()}`)
    elseif f == 12 then
        scene.load(scene.current())
    elseif f == 16 then
        game.quit()
    end
end

function on_scene_loaded(self, path)
    print(`parity: manager sees {path} at frame {game.frame()}: current {scene.current()} level1 {has("Level1Thing")} level2 {has("Level2Thing")} hud {has("HudThing")}`)
end
