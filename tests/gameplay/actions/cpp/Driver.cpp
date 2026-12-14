// Input actions parity (tests/gameplay/actions): the same as Driver.lua and Driver.cs. Run 1 reads the project's
// actions, then acts as a controls menu: it waits for a key and rebinds jump to it. game::restart() reloads the save
// data; run 2 finds the rebind and resets it.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
long long r(double x) { return static_cast<long long>(std::floor(x * 100 + 0.5)); }
std::string rs(double x) { return std::to_string(r(x)); }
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
    int runs = 0;
    std::string lastMove;
    bool rebound = false;

    void onStart() override {
        runs = static_cast<int>(save::get("runs", 0).as_number()) + 1;
        save::set("runs", runs);
        engine::print("parity: run " + std::to_string(runs));
        if (runs == 1) {
            input::reset_bindings();
            engine::print("parity: jump has " + std::to_string(input::binding_count("jump")) + ": " + input::binding("jump", 1) +
                          ", " + input::binding("jump", 2) + ", slot 3 '" + input::binding("jump", 3) + "'");
            engine::print("parity: has move " + b(input::has_action("move")) + ", nope " + b(input::has_action("nope")) +
                          ", steer 1 " + input::binding("steer", 1) + ", move 1 " + input::binding("move", 1));
            input::rebind("jump", 3, "Mouse_Right");
            engine::print("parity: added " + std::to_string(input::binding_count("jump")) + ": " + input::binding("jump", 3));
            input::rebind("jump", 3, "");
            engine::print("parity: removed " + std::to_string(input::binding_count("jump")));
            engine::print("parity: two keys fail " + b(fails([] { input::rebind("jump", 1, "a/d"); })) + ", slot 0 fails " +
                          b(fails([] { input::rebind("jump", 0, "k"); })) + ", slot 4 fails " +
                          b(fails([] { input::rebind("jump", 4, "k"); })));
            engine::print("parity: unknown action fails " + b(fails([] { input::rebind("nope", 1, "k"); })) + ", down too " +
                          b(fails([] { input::action_down("nope"); })));
            engine::print("parity: vector of a button fails " + b(fails([] { input::action_vector("jump"); })) +
                          ", axis of a vector fails " + b(fails([] { input::axis("move"); })));
            engine::print("parity: stick on an axis fails " + b(fails([] { input::rebind("steer", 1, "pad_left_stick"); })) +
                          ", reserved save key fails " + b(fails([] { save::set("@input.jump", "x"); })));
        } else {
            engine::print("parity: jump after restart " + input::binding("jump", 1) + ", " + input::binding("jump", 2));
            input::reset_bindings("jump");
            engine::print("parity: reset " + input::binding("jump", 1));
        }
    }

    void onUpdate(float) override {
        if (runs == 2) {
            game::quit();
            return;
        }
        if (input::action_pressed("jump"))
            engine::print("parity: jump pressed at " + std::to_string(r(game::time()) / 10) + " tenths, down " + b(input::action_down("jump")));
        if (input::action_released("jump")) engine::print("parity: jump released, down " + b(input::action_down("jump")));
        if (input::action_pressed("fire")) {
            const float a = input::action_axis("fire");
            engine::print(std::string("parity: fire pressed, axis ") + (a == 1.0f ? "1" : std::to_string(a)));
        }
        const Vec2 m = input::action_vector("move");
        const std::string move = "(" + rs(m.x) + "," + rs(m.y) + ") horizontal " + rs(input::axis("horizontal")) + " vertical " +
                                 rs(input::action_axis("vertical"));
        if (move != lastMove) {
            lastMove = move;
            engine::print("parity: move x100 " + move);
        }
        if (!rebound && game::time() >= 1.0) {
            const std::string key = input::last_pressed();
            if (!key.empty()) {
                rebound = true;
                input::rebind("jump", 1, key);
                engine::print("parity: rebound jump to " + input::binding("jump", 1) + ", has " +
                              std::to_string(input::binding_count("jump")) + ", save hides it " +
                              b(save::get("@input.jump").kind() == Value::Kind::Nil));
            }
        }
        if (game::time() >= 1.7) game::restart();
    }
};
AYANA_BEHAVIOUR(Driver);
