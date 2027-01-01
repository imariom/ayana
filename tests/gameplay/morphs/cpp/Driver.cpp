// Morph targets parity (tests/gameplay/morphs): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 100 + 0.5))); }
std::string b(bool v) { return v ? "true" : "false"; }
template <typename F> bool fails(F f) {
    try {
        f();
        return false;
    } catch (const ScriptError&) {
        return true;
    }
}
std::string all(Entity e) {
    std::string out;
    for (int number = 1; !e.morph_name(number).empty(); ++number) {
        const std::string name = e.morph_name(number);
        out += name + "=" + r(e.morph(name)) + " ";
    }
    return out;
}
} // namespace

struct Driver : Behaviour {
    Entity talker, still;
    int frames = 0;

    void onStart() override {
        talker = *scene::find("Talker");
        still = *scene::find("Still");
        engine::print("parity: still " + all(still));
        still.clear_morph("Nose");
        engine::print("parity: as made " + all(still));
        engine::print("parity: no such one fails " + b(fails([&] { still.set_morph("Frown", 1); })) + ", to read " + b(fails([&] { still.morph("Frown"); })) + ", without a model " +
                      b(fails([&] { entity.set_morph("Wide", 1); })));
        engine::print("parity: before the first '" + still.morph_name(0) + "', after the last '" + still.morph_name(4) + "', without a model '" + entity.morph_name(1) + "'");
    }
    void onUpdate(float /*dt*/) override {
        ++frames;
        if (frames % 15 == 0) engine::print("parity: talker " + all(talker));
        if (frames == 20) {
            talker.set_morph("Wide", 0.1f);
            talker.set_morph("Wide", 0.2f);
            talker.set_morph("Nose", 1.5f);
        }
        if (frames == 40) talker.clear_morph("Wide");
        if (frames == 50) talker.clear_morph();
        if (frames == 75) game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
