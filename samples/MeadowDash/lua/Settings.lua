-- Settings.lua: the settings menu (Scenes/Settings.scene, added over the main menu or the pause menu). Volumes,
-- fullscreen and the language are kept in save data; the jump rebind is kept by the engine. The same as
-- Settings.cs and Settings.cpp.
local listening = false

local function show_jump()
    if listening then
        ui.set_text("Rebind Jump Label", text.get("settings.press_key"))
    else
        ui.set_text("Rebind Jump Label", `{text.get("settings.jump")} {input.binding("jump", 1)}`)
    end
end

local function set_volume(group: string, slider: string)
    local v = ui.value(slider)
    audio.set_volume(group, v)
    save.set(`volume.{group}`, v)
    print(`game: {group} volume {math.round(v * 100)}%`)
end

function on_start(self)
    ui.set_value("Master Volume", audio.volume("master"))
    ui.set_value("Music Volume", audio.volume("music"))
    ui.set_value("Effects Volume", audio.volume("effects"))
    ui.set_value("Fullscreen", if display.fullscreen() then 1 else 0)
    show_jump()
end

function on_update(self, dt)
    if not listening then return end
    local key = input.last_pressed()
    if key ~= "" and string.sub(key, 1, 6) ~= "mouse_" then -- the click on the button isn't the new key
        listening = false
        input.rebind("jump", 1, key)
        show_jump()
        print(`game: jump is now {key}`)
    end
end

function master_volume(self) set_volume("master", "Master Volume") end
function music_volume(self) set_volume("music", "Music Volume") end
function effects_volume(self) set_volume("effects", "Effects Volume") end

function fullscreen(self)
    local on = ui.value("Fullscreen") > 0.5
    display.set_fullscreen(on)
    save.set("fullscreen", on)
    print(`game: fullscreen {on}`)
end

function next_language(self)
    local count = text.language_count()
    local next = text.language_at(1)
    for i = 1, count do
        if text.language_at(i) == text.language() then next = text.language_at(i % count + 1) end
    end
    text.set_language(next)
    save.set("language", next)
    events.emit("language", next)
    show_jump()
    print(`game: language {next}`)
end

function rebind_jump(self)
    listening = true
    show_jump()
end

function back(self)
    scene.unload("Scenes/Settings.scene")
end
