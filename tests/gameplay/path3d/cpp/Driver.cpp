// 3D navigation parity (tests/gameplay/path3d): the same as Driver.lua and Driver.cs. A wall stands at x 0 from z -10 to 6.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 2 + 0.5))); }
std::string p(Vec3 v) { return "(" + r(v.x) + "," + r(v.z) + ")"; }
std::string b(bool v) { return v ? "true" : "false"; }
template <typename F> bool fails(F f) {
    try {
        f();
        return false;
    } catch (const ScriptError&) {
        return true;
    }
}
} // namespace

struct Driver : Behaviour {
    Entity map, walker, hero, stopper;
    bool walkerDone = false, heroDone = false;

    void onStart() override {
        map = *scene::find("Map"); walker = *scene::find("Walker");
        hero = *scene::find("Hero"); stopper = *scene::find("Stopper");
        const auto way = path::find(map, {-5, 0, 0}, {5, 0, 0});
        engine::print("parity: round the wall " + std::to_string(way.size()) + " points, last x2 " + p(way.back()) + "; in the open " +
                      std::to_string(path::find(map, {-5, 0, 0}, {-5, 0, 5}).size()));
        engine::print("parity: to the island " + b(path::find(map, {5, 0, 0}, {15, 0, 0}).empty()));
        engine::print("parity: no mesh fails " + b(fails([this] { path::find(entity, {0, 0, 0}, {1, 0, 1}); })) + ", speed 0 fails " +
                      b(fails([this] { walker.walk_to(map, {5, 0, 0}, 0); })));
        const bool island = walker.walk_to(map, {15, 0, 0}, 4);
        engine::print("parity: walk to the island " + b(island) + ", walking " + b(walker.walking()));
        const bool w = walker.walk_to(map, {4, 0, 4}, 4);
        const bool h = hero.walk_to(map, {5, 0, 8}, 3);
        const bool s = stopper.walk_to(map, {-8, 0, 8}, 2);
        engine::print("parity: walker goes " + b(w) + ", hero goes " + b(h) + ", stopper goes " + b(s));
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 60) {
            stopper.stop_walking();
            engine::print("parity: stopper on its way " + b(stopper.position().z > -7.5f) + ", walking " + b(stopper.walking()));
        }
        if (f == 90) engine::print("parity: stopper still " + b(stopper.position().z < -5.5f));
        if (!walkerDone && !walker.walking()) {
            walkerDone = true;
            engine::print("parity: walker arrived at x2 " + p(walker.position()));
        }
        if (!heroDone && !hero.walking()) {
            heroDone = true;
            engine::print("parity: hero arrived at x2 " + p(hero.position()) + ", still " + r(hero.getCharacterController3D()->velocity().x));
        }
        if (walkerDone && heroDone && f > 90) game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
