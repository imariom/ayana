// Scenes parity (tests/gameplay/scenes): the same as Hud.lua and Hud.cs. In the additive scene.
#include <ayana/module/Module.h>

#include <string>

using namespace ayana::module;

struct Hud : Behaviour {
    void onStart() override {
        engine::print("parity: " + entity.name() + " starts at frame " + std::to_string(game::frame()) + " in " +
                      scene::current());
    }
    void onSceneLoaded(std::string_view path) override {
        engine::print("parity: " + entity.name() + " sees " + std::string(path));
    }
    void onDestroy() override {
        engine::print("parity: " + entity.name() + " destroyed at frame " + std::to_string(game::frame()));
    }
};
AYANA_BEHAVIOUR(Hud);
