-- Level.lua: on each level's "Level" object (its tilemap). Starts the level, adds the HUD, and keeps the score:
-- coins and slimes send events, this adds them up in game.state, which lasts from level to level. The same as
-- Level.cs and Level.cpp.
local number = 1

function on_start(self)
    number = tonumber(string.match(scene.current(), "Level(%d+)")) or 1
    game.state.score = game.state.score or 0
    game.state.lives = game.state.lives or 3
    game.state.level = number
    music.play("Audio/music.wav", 1) -- already playing from the last level: it carries on
    screen.fade(0, 0.4)
    scene.load_additive("Scenes/Hud.scene")
    events.on("points", function(points)
        game.state.score += points
        events.emit("score", game.state.score)
    end)
    print(`game: level {number} starts at frame {game.frame()}, score {game.state.score}, lives {game.state.lives}`)
end
