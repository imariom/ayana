// Scenes parity (tests/gameplay/scenes): the same as Level.lua and Level.cs. On each level's object.
#include <ayana/module/Module.h>

#include <string>

using namespace ayana::module;

struct Level : Behaviour {
    void onStart() override {
        engine::print("parity: " + entity.name() + " starts at frame " + std::to_string(game::frame()) + " keep " +
                      (entity.keep_on_load() ? "true" : "false"));
        timer::frames(4, [name = entity.name()] {
            engine::print("parity: " + name + " timer at frame " + std::to_string(game::frame()));
        });
    }
    void onSceneLoaded(std::string_view path) override {
        engine::print("parity: " + entity.name() + " sees " + std::string(path));
    }
    void onDestroy() override {
        engine::print("parity: " + entity.name() + " destroyed at frame " + std::to_string(game::frame()));
    }
};
AYANA_BEHAVIOUR(Level);
