-- Preload parity (tests/gameplay/preload): the same as Manager.cs and Manager.cpp.
local LEVEL = "Scenes/Level2.scene"

function on_start(self)
    self.keep_on_load = true
    print(`parity: before {assets.progress(LEVEL)}`)
    local ok = pcall(assets.preload, "Scenes/Missing.scene")
    print(`parity: a missing scene fails {not ok}, progress {assets.progress("Scenes/Missing.scene")}`)
    assets.preload(LEVEL)
end

function on_update(self, dt)
    if scene.current() ~= LEVEL and assets.progress(LEVEL) >= 1 then
        print(`parity: ready at frame {game.frame()}`)
        scene.load(LEVEL)
    end
    if game.frame() == 5 then game.quit() end
end

function on_scene_loaded(self, path)
    print(`parity: sees {path} at frame {game.frame()}`)
end
