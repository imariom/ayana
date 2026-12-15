// Hud.cpp: the score, lives and level name (Scenes/Hud.scene, which each level adds), and the pause menu. The
// same as Hud.lua and Hud.cs.
#include "GameState.h"

#include <string>

using namespace ayana::module;

struct Hud : Behaviour {
    static void showScore() { ui::set_text("Score", text::get("hud.score") + ": " + std::to_string(game_state::score)); }
    static void showLives() { ui::set_text("Lives", text::get("hud.lives") + ": " + std::to_string(game_state::lives)); }
    static void showLevel() { ui::set_text("Level Name", text::get("hud.level") + " " + std::to_string(game_state::level)); }

    static void setPaused(bool paused) {
        if (paused) game::pause();
        else game::resume();
        ui::show("Pause Menu", paused);
        if (!paused && scene::is_loaded("Scenes/Settings.scene")) scene::unload("Scenes/Settings.scene");
        engine::print(std::string("game: ") + (paused ? "paused" : "resumed") + " at frame " + std::to_string(game::frame()));
    }

    void onStart() override {
        showScore();
        showLives();
        showLevel();
        events::on("score", [] {
            showScore();
            // A little pop on the score.
            if (const auto score = ui::find("Score")) tween::to(*score, "UiText.size", 22.0f, 0.08, {.plays = 2, .yoyo = true});
        });
        events::on("lives", [] { showLives(); });
        events::on("language", [] {
            showScore();
            showLives();
            showLevel();
        });
        events::on("won", [] { ui::show("Banner"); });
    }

    void onUpdate(float) override {
        if (input::action_pressed("pause")) setPaused(!game::paused());
    }

    void resume() { setPaused(false); }

    void openSettings() {
        if (!scene::is_loaded("Scenes/Settings.scene")) scene::load_additive("Scenes/Settings.scene");
    }

    void quitToMenu() {
        game::resume();
        engine::print("game: back to the menu at frame " + std::to_string(game::frame()));
        scene::load("Scenes/Menu.scene");
    }
};
AYANA_BEHAVIOUR(Hud, AYANA_METHOD(Hud, resume), AYANA_METHOD(Hud, openSettings), AYANA_METHOD(Hud, quitToMenu));
