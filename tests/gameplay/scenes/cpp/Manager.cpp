// Scenes parity (tests/gameplay/scenes): the same as Manager.lua and Manager.cs. Kept across loads.
#include <ayana/module/Module.h>

#include <string>

using namespace ayana::module;

namespace {
std::string has(const char* name) { return scene::find(name) ? "yes" : "no"; }
std::string str(bool b) { return b ? "true" : "false"; }
std::string num(long long n) { return std::to_string(n); }
} // namespace

struct Manager : Behaviour {
    void onStart() override {
        entity.set_keep_on_load(true);
        engine::print("parity: manager starts in " + scene::current() + " keep " + str(entity.keep_on_load()) +
                      " level1 " + has("Level1Thing"));
        bool failed = false;
        try {
            scene::load("Scenes/Missing.scene");
        } catch (const ScriptError&) {
            failed = true;
        }
        engine::print("parity: loading a missing scene fails " + str(failed) + ", current " + scene::current());
        engine::print("parity: hud loaded " + str(scene::is_loaded("Scenes/Hud.scene")) + ", unload it " +
                      str(scene::unload("Scenes/Hud.scene")));
        timer::frames(11, [] {
            engine::print("parity: manager timer at frame " + num(game::frame()) + " in " + scene::current());
        });
    }

    void onUpdate(float) override {
        const long long f = game::frame();
        if (f == 3) {
            scene::load_additive("Scenes/Hud.scene");
            engine::print("parity: frame 3 asks for the hud, loaded " + str(scene::is_loaded("Scenes/Hud.scene")) +
                          " hud " + has("HudThing"));
        } else if (f == 6) {
            engine::print("parity: frame 6 unloads the hud " + str(scene::unload("Scenes/Hud.scene")));
        } else if (f == 7) {
            engine::print("parity: frame 7 hud " + has("HudThing") + " loaded " + str(scene::is_loaded("Scenes/Hud.scene")));
            scene::load_additive("Scenes/Hud.scene");
        } else if (f == 9) {
            scene::load("Scenes/Level2.scene");
            engine::print("parity: frame 9 asks for level 2, current " + scene::current());
        } else if (f == 12) {
            scene::load(scene::current());
        } else if (f == 16) {
            game::quit();
        }
    }

    void onSceneLoaded(std::string_view path) override {
        engine::print("parity: manager sees " + std::string(path) + " at frame " + num(game::frame()) + ": current " +
                      scene::current() + " level1 " + has("Level1Thing") + " level2 " + has("Level2Thing") + " hud " +
                      has("HudThing"));
    }
};
AYANA_BEHAVIOUR(Manager);
