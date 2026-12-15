// Level.cpp: on each level's "Level" object (its tilemap). Starts the level, adds the HUD, and keeps the score:
// coins and slimes send events, this adds them up in game_state, which lasts from level to level. The same as
// Level.lua and Level.cs.
#include "GameState.h"

#include <string>

using namespace ayana::module;

struct Level : Behaviour {
    void onStart() override {
        const std::string path = scene::current();
        const auto at = path.find("Level");
        game_state::level = at == std::string::npos ? 1 : std::stoi(path.substr(at + 5));
        music::play("Audio/music.wav", 1); // already playing from the last level: it carries on
        screen::fade(0, 0.4f);
        scene::load_additive("Scenes/Hud.scene");
        events::on("points", [](const Value& points) {
            game_state::score += static_cast<int>(points.as_number());
            events::emit("score", game_state::score);
        });
        engine::print("game: level " + std::to_string(game_state::level) + " starts at frame " +
                      std::to_string(game::frame()) + ", score " + std::to_string(game_state::score) + ", lives " +
                      std::to_string(game_state::lives));
    }
};
AYANA_BEHAVIOUR(Level);
