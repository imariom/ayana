// 3D character parity (tests/gameplay/characters3d): the same as Driver.lua and Driver.cs. Numbers are x10.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 10 + 0.5))); }
std::string v(Vec3 p) { return "(" + r(p.x) + "," + r(p.y) + "," + r(p.z) + ")"; }
std::string b(bool x) { return x ? "true" : "false"; }
std::string state(Entity e) {
    const auto c = *e.getCharacterController3D();
    const auto ground = c.ground();
    return e.name() + " at " + v(e.position()) + " moving " + v(e.velocity()) + " ground " + b(c.onGround()) + " " +
           (ground.exists() ? ground.name() : std::string("-")) + " wall " + b(c.onWall());
}
} // namespace

struct Driver : Behaviour {
    Entity hero, rider, lift;

    void onStart() override {
        hero = *scene::find("Hero");
        rider = *scene::find("Rider");
        lift = *scene::find("Lift");
        engine::print("parity: start " + state(hero));
    }

    void onFixedUpdate(float) override {
        const auto f = game::frame();
        if (f < 30) return;
        hero.set_velocity({f < 210 ? 3.0f : 0.0f, hero.velocity().y, 0});
        const Vec3 p = lift.position();
        lift.set_position({p.x, p.y + (f < 90 ? 0.02f : 0.0f), p.z + 0.01f});
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        hero.set_rotation_3d({0, static_cast<float>(f) * 3, 0});
        if (f == 29 || f == 60 || f == 200) engine::print("parity: frame " + std::to_string(f) + " " + state(hero));
        if (f == 100) engine::print("parity: frame 100 " + state(rider));
        if (f == 220) hero.set_velocity({0, 5, 0});
        if (f == 235) engine::print("parity: jumping " + b(hero.position().y > 1.6f) + " " + b(hero.getCharacterController3D()->onGround()));
        if (f == 290) {
            engine::print("parity: landed " + state(hero) + ", turned " + r(hero.rotation_3d().y));
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
