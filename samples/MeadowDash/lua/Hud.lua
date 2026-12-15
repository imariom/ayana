-- Hud.lua: the score, lives and level name (Scenes/Hud.scene, which each level adds), and the pause menu. The
-- same as Hud.cs and Hud.cpp.
local function show_score()
    ui.set_text("Score", `{text.get("hud.score")}: {game.state.score}`)
end

local function show_lives()
    ui.set_text("Lives", `{text.get("hud.lives")}: {game.state.lives}`)
end

local function show_level()
    ui.set_text("Level Name", `{text.get("hud.level")} {game.state.level}`)
end

local function set_paused(paused: boolean)
    if paused then game.pause() else game.resume() end
    ui.show("Pause Menu", paused)
    if not paused and scene.is_loaded("Scenes/Settings.scene") then scene.unload("Scenes/Settings.scene") end
    print(`game: {if paused then "paused" else "resumed"} at frame {game.frame()}`)
end

function on_start(self)
    show_score()
    show_lives()
    show_level()
    events.on("score", function()
        show_score()
        -- A little pop on the score.
        tween.to(ui.find("Score"), "UiText.size", 22, 0.08, { plays = 2, yoyo = true })
    end)
    events.on("lives", show_lives)
    events.on("language", function()
        show_score()
        show_lives()
        show_level()
    end)
    events.on("won", function()
        ui.show("Banner")
    end)
end

function on_update(self, dt)
    if input.action_pressed("pause") then set_paused(not game.paused()) end
end

function resume(self)
    set_paused(false)
end

function open_settings(self)
    if not scene.is_loaded("Scenes/Settings.scene") then scene.load_additive("Scenes/Settings.scene") end
end

function quit_to_menu(self)
    game.resume()
    print(`game: back to the menu at frame {game.frame()}`)
    scene.load("Scenes/Menu.scene")
end
