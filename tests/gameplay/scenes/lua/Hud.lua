-- Scenes parity (tests/gameplay/scenes): the same as Hud.cs and Hud.cpp. In the additive scene.
function on_start(self)
    print(`parity: {self.name} starts at frame {game.frame()} in {scene.current()}`)
end

function on_scene_loaded(self, path)
    print(`parity: {self.name} sees {path}`)
end

function on_destroy(self)
    print(`parity: {self.name} destroyed at frame {game.frame()}`)
end
