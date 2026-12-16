// Character Controller 2D parity (tests/gameplay/characters): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

#include <cmath>
#include <string>

using namespace ayana::module;

namespace {
std::string r(double x) { return std::to_string(static_cast<long long>(std::floor(x * 100 + 0.5))); }
std::string b(bool v) { return v ? "true" : "false"; }

void show(const std::string& label, Entity e) {
    const auto c = *e.getCharacterController2D();
    const std::string on = c.onGround() ? Entity{c.ground()}.name() : "nothing";
    engine::print("parity: " + label + " at x100 (" + r(e.position().x) + "," + r(e.position().y) + ") on " + on + ", normal x100 (" +
                  r(c.groundNormal().x) + "," + r(c.groundNormal().y) + "), wall " + std::to_string(c.onWall()) + ", speed x100 (" +
                  r(e.velocity().x) + "," + r(e.velocity().y) + ")");
}
} // namespace

struct Driver : Behaviour {
    Entity hero, rider, lift, swimmer;
    float offset = 0;

    void onStart() override {
        hero = *scene::find("Hero"); rider = *scene::find("Rider"); lift = *scene::find("Lift"); swimmer = *scene::find("Swimmer");
        lift.set_velocity({2, 0, 0});
        const auto c = *hero.getCharacterController2D();
        engine::print("parity: max slope " + std::to_string(static_cast<long long>(c.maxSlope())) + ", step x100 " + r(c.stepHeight()) +
                      ", on ground " + b(c.onGround()));
    }

    void onFixedUpdate(float) override {
        hero.set_velocity({5, hero.velocity().y, 0});
        swimmer.getCharacterController2D()->set_velocity({2, 1});
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 40) {
            show("hero walking", hero);
            show("rider", rider);
            offset = rider.position().x - lift.position().x;
        }
        if (f == 60) show("hero on the step", hero);
        if (f == 110) show("hero on the slope", hero);
        if (f == 120) {
            engine::print("parity: rider rode along " + b(std::abs(rider.position().x - lift.position().x - offset) < 0.01f));
            rider.getCharacterController2D()->set_fallThrough(true);
        }
        if (f == 200) {
            show("hero at the wall", hero);
            show("rider dropped", rider);
            show("swimmer", swimmer);
            hero.set_velocity({0, 8, 0});
        }
        if (f == 210) engine::print("parity: hero jumped " + b(hero.position().y > 1) + " " + b(hero.getCharacterController2D()->onGround()));
        if (f == 290) {
            show("hero landed", hero);
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver);
