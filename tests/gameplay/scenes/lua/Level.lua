-- Scenes parity (tests/gameplay/scenes): the same as Level.cs and Level.cpp. On each level's object.
function on_start(self)
    print(`parity: {self.name} starts at frame {game.frame()} keep {self.keep_on_load}`)
    timer.frames(4, function() print(`parity: {self.name} timer at frame {game.frame()}`) end)
end

function on_scene_loaded(self, path)
    print(`parity: {self.name} sees {path}`)
end

function on_destroy(self)
    print(`parity: {self.name} destroyed at frame {game.frame()}`)
end
