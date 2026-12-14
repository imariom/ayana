// Raw input parity (tests/gameplay/input): the same as Driver.lua and Driver.cs. case.json injects the keys,
// mouse, wheel and two gamepads; this prints what scripts see, on each edge.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x + 0.5))); }
std::string b(bool v) { return v ? "true" : "false"; }
template <typename F> bool fails(F f) {
    try {
        f();
        return false;
    } catch (const ScriptError&) {
        return true;
    }
}
std::string xy10(Vec2 v) { return "(" + r(v.x * 10) + "," + r(v.y * 10) + ")"; }
} // namespace

struct Driver : Behaviour {
    bool shiftSeen = false;
    bool stickSeen = false;

    void onStart() override {
        engine::print("parity: pads " + std::to_string(input::pad_count()) + ", pad 1 " + b(input::pad_connected(1)) +
                      ", cursor visible " + b(input::cursor_visible()) + ", locked " + b(input::cursor_locked()));
        input::set_cursor_visible(false);
        input::set_cursor_locked(true);
        engine::print("parity: after set visible " + b(input::cursor_visible()) + ", locked " + b(input::cursor_locked()));
        input::set_cursor_visible(true);
        input::set_cursor_locked(false);
        engine::print("parity: names f12 " + b(input::down("f12")) + ", kp_enter " + b(input::down("kp_enter")) +
                      ", page_up " + b(input::down("page_up")) + ", Left_Ctrl " + b(input::down("Left_Ctrl")));
        engine::print("parity: unknown key fails " + b(fails([] { input::down("f13"); })) + ", mouse button fails " +
                      b(fails([] { input::mouse_down("side"); })));
        engine::print("parity: pad 5 fails " + b(fails([] { input::pad_down("a", 5); })) + ", pad button fails " +
                      b(fails([] { input::pad_down("z"); })));
        engine::print("parity: axis fails " + b(fails([] { input::pad_axis("left_z"); })) + ", stick fails " +
                      b(fails([] { input::pad_stick("middle"); })));
    }

    void onUpdate(float) override {
        if (input::pressed("space"))
            engine::print("parity: space pressed, down " + b(input::down("space")) + ", any " + b(input::any_pressed()));
        if (input::released("space")) engine::print("parity: space released, down " + b(input::down("space")));
        if (input::down("shift") && !shiftSeen) {
            shiftSeen = true;
            engine::print("parity: shift down, left_shift " + b(input::down("left_shift")) + ", right_shift " +
                          b(input::down("right_shift")));
        }
        const Vec2 d = input::mouse_delta();
        if (d.x != 0 || d.y != 0) {
            const Vec2 p = input::mouse_position();
            const Vec3 w = input::mouse_world();
            engine::print("parity: mouse at (" + r(p.x) + "," + r(p.y) + "), delta (" + r(d.x) + "," + r(d.y) +
                          "), world x100 (" + r(w.x * 100) + "," + r(w.y * 100) + ")");
        }
        if (input::mouse_pressed("left"))
            engine::print("parity: mouse left pressed, down " + b(input::mouse_down("left")) + ", right " +
                          b(input::mouse_down("right")) + ", any " + b(input::any_pressed()));
        if (input::mouse_released("left")) engine::print("parity: mouse left released, down " + b(input::mouse_down("left")));
        const Vec2 wh = input::wheel();
        if (wh.x != 0 || wh.y != 0) engine::print("parity: wheel (" + r(wh.x) + "," + r(wh.y) + ")");
        if (input::pad_pressed("a")) {
            engine::print("parity: pad a pressed, any " + b(input::pad_pressed("a")) + ", pad 1 " + b(input::pad_pressed("a", 1)) +
                          ", pad 2 " + b(input::pad_pressed("a", 2)) + ", down " + b(input::pad_down("a")));
            engine::print("parity: pads " + std::to_string(input::pad_count()) + ", connected 1 " + b(input::pad_connected(1)) +
                          ", 2 " + b(input::pad_connected(2)) + ", 3 " + b(input::pad_connected(3)));
            engine::print("parity: rumble with no rumble support " + b(input::rumble(0.5f, 1, 0.2f)));
        }
        if (input::pad_pressed("b"))
            engine::print("parity: pad b pressed, pad 1 " + b(input::pad_pressed("b", 1)) + ", pad 2 " + b(input::pad_pressed("b", 2)));
        if (input::pad_released("a", 1)) engine::print("parity: pad a released, down " + b(input::pad_down("a")));
        if (input::pad_released("b")) engine::print("parity: pad b released, pad 2 " + b(input::pad_released("b", 2)));
        if (!stickSeen && input::pad_axis("left_x") != 0) {
            stickSeen = true;
            engine::print("parity: left_x x10 any " + r(input::pad_axis("left_x") * 10) + ", pad 1 " +
                          r(input::pad_axis("left_x", 1) * 10) + ", pad 2 " + r(input::pad_axis("left_x", 2) * 10));
            engine::print("parity: stick x10 pad 1 " + xy10(input::pad_stick("left", 1)) + ", pad 2 " +
                          xy10(input::pad_stick("left", 2)) + ", any " + xy10(input::pad_stick("left")) + ", right " +
                          xy10(input::pad_stick("right")));
        }
        if (stickSeen && input::pad_axis("left_x", 1) == 0 && input::pad_axis("left_y", 2) == 0) {
            stickSeen = false;
            engine::print("parity: sticks back, stick pad 1 x10 " + r(input::pad_stick("left", 1).x * 10));
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
