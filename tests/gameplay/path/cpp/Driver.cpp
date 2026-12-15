// Pathfinding parity (tests/gameplay/path): the same as Driver.lua and Driver.cs. A wall of solid tiles stands at
// x 5 from y -3 to 3; the walkers go from the left of it to the right.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 10 + 0.5))); }
std::string p(Vec3 v) { return "(" + r(v.x) + "," + r(v.y) + ")"; }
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
    Entity map, walker, runner, stopper;
    bool walkerDone = false, runnerDone = false;

    void onStart() override {
        map = *scene::find("Map"); walker = *scene::find("Walker");
        runner = *scene::find("Runner"); stopper = *scene::find("Stopper");
        const auto way = path::find(map, {0.5f, 0.5f, 0}, {9.5f, 0.5f, 0});
        const auto straight = path::find(map, {0.5f, 0.5f, 0}, {9.5f, 0.5f, 0}, false);
        engine::print("parity: diagonal path " + std::to_string(way.size()) + " points, first x10 " + p(way.front()) + ", last x10 " +
                      p(way.back()) + "; without diagonals " + std::to_string(straight.size()));
        engine::print("parity: into the wall " + b(path::find(map, {0.5f, 0.5f, 0}, {5.5f, 0.5f, 0}).empty()) + ", same cell " +
                      std::to_string(path::find(map, {0.2f, 0.2f, 0}, {0.8f, 0.8f, 0}).size()));
        engine::print("parity: no tilemap fails " + b(fails([this] { path::find(entity, {0, 0, 0}, {1, 1, 0}); })) + ", speed 0 fails " +
                      b(fails([this] { walker.walk_to(map, {9.5f, 0.5f, 0}, 0); })));
        const bool intoWall = walker.walk_to(map, {5.5f, 0.5f, 0}, 4);
        engine::print("parity: walk into the wall " + b(intoWall) + ", walking " + b(walker.walking()));
        const bool w = walker.walk_to(map, {9.5f, 0.5f, 0}, 4);
        const bool rn = runner.walk_to(map, {9.5f, 2.5f, 0}, 3);
        const bool s = stopper.walk_to(map, {9.5f, -2.5f, 0}, 2);
        engine::print("parity: walker goes " + b(w) + ", runner goes " + b(rn) + ", stopper goes " + b(s));
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 30) {
            stopper.stop_walking();
            engine::print("parity: frame 30 stopper stopped at x10 " + p(stopper.position()) + ", walking " + b(stopper.walking()));
        }
        if (f == 31) engine::print("parity: frame 31 stopper still at x10 " + p(stopper.position()));
        if (!walkerDone && !walker.walking()) {
            walkerDone = true;
            engine::print("parity: walker arrived by frame " + std::to_string(f) + " at x10 " + p(walker.position()));
        }
        if (!runnerDone && !runner.walking()) {
            runnerDone = true;
            engine::print("parity: runner arrived by frame " + std::to_string(f) + " near x10 " + p(runner.position()) + ", still " +
                          r(runner.velocity().x) + " " + r(runner.velocity().y));
        }
        if (walkerDone && runnerDone) game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
