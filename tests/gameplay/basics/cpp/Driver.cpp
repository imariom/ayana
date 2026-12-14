// The parity basics (tests/gameplay/basics): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

using namespace ayana::module;

struct Driver : Behaviour {
    int frames = 0;

    void onStart() override {
        entity.set_position(Vec3{1, 2, 0});
        const Entity templ = *scene::find("Template");
        engine::print("parity: start " + entity.name() + ", template active " + (templ.active() ? "true" : "false"));
    }

    void onUpdate(float) override {
        ++frames;
        if (frames == 10) {
            const Entity copy = *scene::spawn(*scene::find("Template"), Vec3{3, 0, 0});
            copy.set_tag("spawned");
            engine::print("parity: spawned " + copy.name());
        } else if (frames == 20) {
            entity.set_rotation(45.0f);
            engine::print("parity: rotated");
        } else if (frames == 30) {
            engine::print("parity: spawned count " + std::to_string(scene::find_all("spawned").size()));
            entity.set_tag("done");
        }
    }
};
AYANA_BEHAVIOUR(Driver);
