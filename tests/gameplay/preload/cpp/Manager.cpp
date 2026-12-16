// Preload parity (tests/gameplay/preload): the same as Manager.lua and Manager.cs.
#include <ayana/module/Module.h>

#include <string>

using namespace ayana::module;

namespace {
constexpr const char* kLevel = "Scenes/Level2.scene";
std::string num(double n) { return std::to_string(static_cast<long long>(n)); }
} // namespace

struct Manager : Behaviour {
    void onStart() override {
        entity.set_keep_on_load(true);
        engine::print("parity: before " + num(assets::progress(kLevel)));
        bool failed = false;
        try {
            assets::preload("Scenes/Missing.scene");
        } catch (const ScriptError&) {
            failed = true;
        }
        engine::print(std::string("parity: a missing scene fails ") + (failed ? "true" : "false") + ", progress " +
                      num(assets::progress("Scenes/Missing.scene")));
        assets::preload(kLevel);
    }

    void onUpdate(float) override {
        if (scene::current() != kLevel && assets::progress(kLevel) >= 1.0f) {
            engine::print("parity: ready at frame " + std::to_string(game::frame()));
            scene::load(kLevel);
        }
        if (game::frame() == 5) game::quit();
    }

    void onSceneLoaded(std::string_view path) override {
        engine::print("parity: sees " + std::string(path) + " at frame " + std::to_string(game::frame()));
    }
};
AYANA_BEHAVIOUR(Manager);
