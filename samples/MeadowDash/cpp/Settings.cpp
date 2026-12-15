// Settings.cpp: the settings menu (Scenes/Settings.scene, added over the main menu or the pause menu). Volumes,
// fullscreen and the language are kept in save data; the jump rebind is kept by the engine. The same as
// Settings.lua and Settings.cs.
#include "GameState.h"

#include <cmath>
#include <string>

using namespace ayana::module;

struct Settings : Behaviour {
    bool listening = false;

    void showJump() const {
        ui::set_text("Rebind Jump Label", listening ? text::get("settings.press_key")
                                                    : text::get("settings.jump") + " " + input::binding("jump", 1));
    }

    static void setVolume(const std::string& group, const std::string& slider) {
        const float v = ui::value(slider);
        audio::set_volume(group, v);
        save::set("volume." + group, v);
        engine::print("game: " + group + " volume " + std::to_string(static_cast<int>(std::round(v * 100))) + "%");
    }

    void onStart() override {
        ui::set_value("Master Volume", audio::volume("master"));
        ui::set_value("Music Volume", audio::volume("music"));
        ui::set_value("Effects Volume", audio::volume("effects"));
        ui::set_value("Fullscreen", display::fullscreen() ? 1.0f : 0.0f);
        showJump();
    }

    void onUpdate(float) override {
        if (!listening) return;
        const std::string key = input::last_pressed();
        if (!key.empty() && !key.starts_with("mouse_")) { // the click on the button isn't the new key
            listening = false;
            input::rebind("jump", 1, key);
            showJump();
            engine::print("game: jump is now " + key);
        }
    }

    void masterVolume() { setVolume("master", "Master Volume"); }
    void musicVolume() { setVolume("music", "Music Volume"); }
    void effectsVolume() { setVolume("effects", "Effects Volume"); }

    void fullscreen() {
        const bool on = ui::value("Fullscreen") > 0.5f;
        display::set_fullscreen(on);
        save::set("fullscreen", on);
        engine::print("game: fullscreen " + str(on));
    }

    void nextLanguage() {
        const int count = text::language_count();
        std::string next = text::language_at(1);
        for (int i = 1; i <= count; ++i)
            if (text::language_at(i) == text::language()) next = text::language_at(i % count + 1);
        text::set_language(next);
        save::set("language", next);
        events::emit("language", next);
        showJump();
        engine::print("game: language " + next);
    }

    void rebindJump() {
        listening = true;
        showJump();
    }

    void back() { scene::unload("Scenes/Settings.scene"); }
};
AYANA_BEHAVIOUR(Settings, AYANA_METHOD(Settings, masterVolume), AYANA_METHOD(Settings, musicVolume),
                AYANA_METHOD(Settings, effectsVolume), AYANA_METHOD(Settings, fullscreen),
                AYANA_METHOD(Settings, nextLanguage), AYANA_METHOD(Settings, rebindJump), AYANA_METHOD(Settings, back));
