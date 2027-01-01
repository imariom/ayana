// A terrain with a cave, asked by scripts (tests/gameplay/caves): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

#include <cmath>
#include <cstdio>
#include <string>

using namespace ayana::module;

struct Driver : Behaviour {
    Entity ground;
    int frames = 0;

    static std::string f(float v) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.1f", static_cast<double>(v));
        return text;
    }
    std::string under(Vec3 at) {
        const auto p = ground.terrain_point(at);
        return p ? f(p->y) : "none";
    }
    static std::string meets(Vec3 from, Vec3 to) {
        const auto hit = physics::raycast_3d(from, to);
        if (!hit) return "nothing";
        const float x = hit->point.x - from.x, y = hit->point.y - from.y, z = hit->point.z - from.z;
        return f(std::sqrt(x * x + y * y + z * z));
    }

    void onStart() override { ground = *scene::find("Ground"); }
    void onUpdate(float /*dt*/) override {
        ++frames;
        if (frames == 5) {
            engine::print("parity: on the hill " + under({0, 20, 0}) + ", in the cave " + under({0, 0, 0}) + ", beside it " + under({0, 0, 12}) + ", in the hole " + under({20.5f, 20, 20.5f}));
            engine::print("parity: on the hill " + ground.terrain_layer({0, 5, 0}) + ", in the cave " + ground.terrain_layer({0, -2, 0}));
            engine::print("parity: down on the hill " + meets({0, 20, 0}, {0, -20, 0}) + ", in the cave " + meets({0, 0, 0}, {0, -20, 0}) + ", along it " + meets({0, 0, 0}, {30, 0, 0}) + ", through the hole " +
                          meets({20.5f, 20, 20.5f}, {20.5f, -20, 20.5f}));
            ground.getTerrain3D()->set_caveWalls("Moss");
            engine::print("parity: now " + ground.terrain_layer({0, -2, 0}));
        }
        if (frames == 10) game::quit();
    }
};
AYANA_BEHAVIOUR(Driver);
