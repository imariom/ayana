-- Menu.lua: the main menu (Scenes/Menu.scene). Applies the saved settings, starts the music, and offers Continue
-- when there's a saved game. The same as Menu.cs and Menu.cpp.
local starting = false

local function apply_saved_settings()
    text.set_language(save.get("language", text.language()))
    for _, group in { "master", "music", "effects" } do
        audio.set_volume(group, save.get(`volume.{group}`, 1))
    end
    display.set_fullscreen(save.get("fullscreen", false))
end

local function start(level: number, score: number, lives: number)
    if starting then return end
    starting = true
    game.state.score = score
    game.state.lives = lives
    run(function()
        screen.fade(1, 0.4)
        wait(0.5)
        scene.load(`Scenes/Level{level}.scene`)
    end)
end

function on_start(self)
    apply_saved_settings()
    music.play("Audio/music.wav", 1)
    screen.fade(0, 0.4)
    local saved = save.has("level")
    ui.show("Continue", saved)
    print(`game: menu at frame {game.frame()}, continue {saved}, language {text.language()}`)
end

function continue_game(self)
    local level = save.get("level", 1)
    print(`game: continue at level {level}`)
    start(level, save.get("score", 0), save.get("lives", 3))
end

function new_game(self)
    print("game: new game")
    save.remove("level")
    start(1, 0, 3)
end

function open_settings(self)
    if not scene.is_loaded("Scenes/Settings.scene") then scene.load_additive("Scenes/Settings.scene") end
end

function quit(self)
    print(`game: quit at frame {game.frame()}`)
    game.quit()
end
