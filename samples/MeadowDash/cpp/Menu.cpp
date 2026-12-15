// Menu.cpp: the main menu (Scenes/Menu.scene). Applies the saved settings, starts the music, and offers Continue
// when there's a saved game. The same as Menu.lua and Menu.cs.
#include "GameState.h"

#include <string>

using namespace ayana::module;

struct Menu : Behaviour {
    bool starting = false;

    static void applySavedSettings() {
        text::set_language(save::get("language", text::language()).as_string());
        for (const char* group : {"master", "music", "effects"})
            audio::set_volume(group, static_cast<float>(save::get(std::string("volume.") + group, 1).as_number()));
        display::set_fullscreen(save::get("fullscreen", false).as_bool());
    }

    void start(int level, int score, int lives) {
        if (starting) return;
        starting = true;
        game_state::score = score;
        game_state::lives = lives;
        screen::fade(1, 0.4f);
        timer::after(0.5, [level] { scene::load("Scenes/Level" + std::to_string(level) + ".scene"); });
    }

    void onStart() override {
        applySavedSettings();
        music::play("Audio/music.wav", 1);
        screen::fade(0, 0.4f);
        const bool saved = save::has("level");
        ui::show("Continue", saved);
        engine::print("game: menu at frame " + std::to_string(game::frame()) + ", continue " + str(saved) +
                      ", language " + text::language());
    }

    void continueGame() {
        const int level = static_cast<int>(save::get("level", 1).as_number());
        engine::print("game: continue at level " + std::to_string(level));
        start(level, static_cast<int>(save::get("score", 0).as_number()), static_cast<int>(save::get("lives", 3).as_number()));
    }

    void newGame() {
        engine::print("game: new game");
        save::remove("level");
        start(1, 0, 3);
    }

    void openSettings() {
        if (!scene::is_loaded("Scenes/Settings.scene")) scene::load_additive("Scenes/Settings.scene");
    }

    void quit() {
        engine::print("game: quit at frame " + std::to_string(game::frame()));
        game::quit();
    }
};
AYANA_BEHAVIOUR(Menu, AYANA_METHOD(Menu, continueGame), AYANA_METHOD(Menu, newGame), AYANA_METHOD(Menu, openSettings),
                AYANA_METHOD(Menu, quit));
