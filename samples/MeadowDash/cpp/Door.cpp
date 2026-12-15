// Door.cpp: the end of a level. Fades out, saves where the game got to, and loads the next level; after the last
// one, the win: a banner, then back to the menu. The same as Door.lua and Door.cs (C++ waits with timers).
#include "GameState.h"

#include <string>

using namespace ayana::module;

struct Door : Behaviour {
    static constexpr int kLastLevel = 3;
    bool used = false;

    void onTriggerEnter(Entity other) override {
        if (used || other.tag() != "Player") return;
        used = true;
        const int level = game_state::level;
        engine::print("game: level " + std::to_string(level) + " done at frame " + std::to_string(game::frame()) +
                      " with score " + std::to_string(game_state::score));
        audio::play("Audio/coin.wav", 1, 1.5f);
        events::emit("level_done", level);
        if (level < kLastLevel) {
            save::set("level", level + 1);
            save::set("score", game_state::score);
            save::set("lives", game_state::lives);
            screen::fade(1, 0.4f);
            timer::after(0.5, [level] { scene::load("Scenes/Level" + std::to_string(level + 1) + ".scene"); });
        } else {
            engine::print("game: won with score " + std::to_string(game_state::score));
            save::remove("level");
            events::emit("won");
            timer::after(2, [] {
                screen::fade(1, 0.4f);
                timer::after(0.5, [] { scene::load("Scenes/Menu.scene"); });
            });
        }
    }
};
AYANA_BEHAVIOUR(Door);
