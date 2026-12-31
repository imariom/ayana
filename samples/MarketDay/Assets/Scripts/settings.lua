-- The settings menu (Market Day, D-382). The engine does what each setting says; the game offers them, and keeps them in its save.
local filters = { "none", "protanopia", "deuteranopia", "tritanopia" }
local filter = 1

local function apply()
    accessibility.set_text_scale(ui.value("Text Size"))
    accessibility.set_ui_scale(ui.value("Interface Size"))
    accessibility.set_reduce_motion(ui.value("Less Motion") > 0)
    accessibility.set_color_filter(filters[filter])
    captions.set_enabled(ui.value("Captions") > 0)
    ui.set_text("Colors Label", text.get("settings.colors" .. filter))
end

function on_start(self)
    game.state.menu = false
    ui.set_value("Text Size", save.get("text_size", 1))
    ui.set_value("Interface Size", save.get("ui_size", 1))
    ui.set_value("Captions", save.get("captions", 1))
    ui.set_value("Less Motion", save.get("less_motion", 0))
    filter = save.get("filter", 1)
    text.set_language(save.get("language", text.language()))
    apply()
    ui.show("Settings", false)
end

function changed(self)
    save.set("text_size", ui.value("Text Size"))
    save.set("ui_size", ui.value("Interface Size"))
    save.set("captions", ui.value("Captions"))
    save.set("less_motion", ui.value("Less Motion"))
    save.set("filter", filter)
    apply()
    if captions.enabled() then captions.show("guide.captions", 0, "guide") end
end

function next_colors(self)
    filter = filter % #filters + 1
    changed(self)
end

-- UI Texts with a Key follow at once; what scripts wrote, they write again.
function next_language(self)
    local at = 1
    for i = 1, text.language_count() do
        if text.language_at(i) == text.language() then at = i end
    end
    text.set_language(text.language_at(at % text.language_count() + 1))
    save.set("language", text.language())
    changed(self)
end

function toggle(self)
    game.state.menu = not game.state.menu
    ui.show("Settings", game.state.menu)
end

function on_update(self, dt)
    if input.pressed("tab") or input.pressed("escape") and game.state.menu then toggle(self) end
end
