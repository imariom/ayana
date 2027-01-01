// Cloth cut by a script (tests/gameplay/cloth): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

#include <string>

using namespace ayana::module;

struct Driver : Behaviour {
    Entity curtain;
    int frames = 0;

    std::string cut(float height) { return curtain.cut_cloth({-1, height, 0}, {1, height, 0}) ? "true" : "false"; }

    void onStart() override {
        curtain = *scene::find("Curtain");
        const std::string before = cut(3.45f);
        bool failed = false;
        try {
            entity.cut_cloth({0, 0, 0}, {1, 0, 0});
        } catch (const ScriptError&) {
            failed = true;
        }
        engine::print("parity: before it's made " + before + ", without one fails " + (failed ? "true" : "false"));
        curtain.getCloth()->set_tearsAt(2.5f);
        engine::print(curtain.getCloth()->tearsAt() == 2.5f ? "parity: tears at 2.5" : "parity: tears somewhere else");
    }
    void onUpdate(float /*dt*/) override {
        ++frames;
        if (frames == 30) {
            engine::print("parity: above it " + cut(6));
            engine::print("parity: across it " + cut(3.45f));
            engine::print("parity: there again " + cut(3.45f));
        }
        if (frames == 40) engine::print("parity: higher up " + cut(3.7f));
        if (frames == 45) curtain.getCloth()->set_enabled(false);
        if (frames == 50) engine::print("parity: switched off " + cut(3.45f));
        if (frames == 55) curtain.getCloth()->set_enabled(true);
        if (frames == 80) engine::print("parity: mended " + cut(3.45f));
        if (frames == 90) game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
