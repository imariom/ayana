-- Door.lua: the end of a level. Fades out, saves where the game got to, and loads the next level; after the last
-- one, the win: a banner, then back to the menu. The same as Door.cs and Door.cpp.
local LAST_LEVEL = 3
local used = false

function on_trigger_enter(self, other)
    if used or other.tag ~= "Player" then return end
    used = true
    local level = game.state.level
    print(`game: level {level} done at frame {game.frame()} with score {game.state.score}`)
    audio.play("Audio/coin.wav", 1, 1.5)
    events.emit("level_done", level)
    run(function()
        if level < LAST_LEVEL then
            save.set("level", level + 1)
            save.set("score", game.state.score)
            save.set("lives", game.state.lives)
            screen.fade(1, 0.4)
            wait(0.5)
            scene.load(`Scenes/Level{level + 1}.scene`)
        else
            print(`game: won with score {game.state.score}`)
            save.remove("level")
            events.emit("won")
            wait(2)
            screen.fade(1, 0.4)
            wait(0.5)
            scene.load("Scenes/Menu.scene")
        end
    end)
end
