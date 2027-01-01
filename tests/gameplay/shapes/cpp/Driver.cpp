// Shapes parity (tests/gameplay/shapes): the same as Driver.lua and Driver.cs. The track starts at x 10 and is scaled 2: from
// (10, 0) to (16, 0), then up to (16, 8).
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 100 + 0.5))); }
std::string b(bool v) { return v ? "true" : "false"; }
std::string p(Vec3 v) { return "(" + r(v.x) + "," + r(v.y) + ")"; }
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
    Entity track, ring, ground, ball, window, drop;

    void onStart() override {
        track = *scene::find("Track");
        ring = *scene::find("Ring");
        ground = *scene::find("Ground");
        ball = *scene::find("Ball");
        engine::print("parity: length x100 " + r(track.path_length()) + ", at 9 " + p(track.path_position(9)) + " going " + p(track.path_direction(9)) + ", past the end " +
                      p(track.path_position(99)) + ", before the start " + p(track.path_position(-5)));
        engine::print("parity: nearest to (12,-3) x100 " + r(track.path_nearest({12, -3, 0})) + ", to (20,5) x100 " + r(track.path_nearest({20, 5, 0})));
        engine::print("parity: around a rectangle x100 " + r(ring.path_length()) + ", at 5 " + p(ring.path_position(5)) + ", once round and 5 " + p(ring.path_position(17)));
        track.add_path_point({10, 8, 0});
        engine::print("parity: points " + std::to_string(track.path_points()) + ", the last " + p(track.path_point(4)) + ", length x100 " + r(track.path_length()));
        track.set_path_point(2, {20, 0, 0});
        track.remove_path_point(3);
        engine::print("parity: points " + std::to_string(track.path_points()) + ", the second " + p(track.path_point(2)) + ", the third " + p(track.path_point(3)));
        engine::print("parity: point 0 fails " + b(fails([this] { track.path_point(0); })) + ", point 4 fails " + b(fails([this] { track.set_path_point(4, {0, 0, 0}); })) +
                      ", a rectangle's points fail " + b(fails([this] { ring.path_points(); })) + ", no shape fails " + b(fails([this] { entity.path_length(); })));
        track.clear_path();
        engine::print("parity: cleared " + std::to_string(track.path_points()) + ", its length fails " + b(fails([this] { track.path_length(); })));
        track.add_path_point({0, 0, 0}, true);
        track.add_path_point({4, 4, 0}, true);
        track.add_path_point({8, 0, 0}, true);
        engine::print("parity: a curve is longer than its corners " + b(track.path_length() > 11.32) + ", at its middle going " + p(track.path_direction(track.path_length() / 2)));
        if (const auto shape = ring.getShape2D()) shape->set_rounding(0.5f);
        engine::print("parity: rounded corners make it shorter, x100 " + r(ring.path_length()));
        window = *scene::find("Window");
        drop = *scene::find("Drop");
        track.set_path_width(2, 2.5f);
        track.set_path_width(3, -1);
        engine::print("parity: widths x100 " + r(track.path_width(1)) + ", " + r(track.path_width(2)) + ", " + r(track.path_width(3)) + ", point 4 fails " + b(fails([this] { track.path_width(4); })));
        const auto look = ring.getShape2D();
        look->set_gradientAngle(45);
        engine::print("parity: the gradient's direction " + r(look->gradientAngle()) + ", a hole " + b(window.getShape2D()->hole()));
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 60) {
            engine::print("parity: frame 60 ball on the ground at y x100 " + r(ball.position().y));
            engine::print("parity: frame 60 the drop rests in the hole at y x100 " + r(drop.position().y));
            window.set_local_position({0, -2, 0}); // now open at the bottom
            ground.set_path_point(3, {4, 3, 0});
            ground.set_path_point(4, {-4, 3, 0});
            ball.set_position({0, 5, 0});
        }
        if (f == 140) {
            engine::print("parity: frame 140 the ground rose, ball at y x100 " + r(ball.position().y));
            engine::print("parity: frame 140 the drop fell out " + b(drop.position().y < -4));
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
