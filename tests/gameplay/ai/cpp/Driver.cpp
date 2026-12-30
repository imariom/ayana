// AI parity (tests/gameplay/ai): the same as Driver.lua and Driver.cs.
#include <ayana/module/Module.h>

#include <exception>
#include <format>
#include <string>

using namespace ayana::module;

namespace {
template <class F> bool fails(F f) {
    try {
        f();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}
} // namespace

struct Driver : Behaviour {
    void onStart() override {
        engine::print(std::format("parity: {} {} {} {} {}", ai::get(entity, "alarm").as_bool(), ai::get(entity, "count").as_number(), ai::get(entity, "word").as_string(),
                                  ai::get(entity, "spot").as_vector().y, ai::get(entity, "who").is_nil()));
        ai::set(entity, "word", "loud");
        ai::set(entity, "spot", entity.position());
        ai::set(entity, "who", entity);
        engine::print(std::format("parity: {} {} {}", ai::get(entity, "word").as_string(), ai::get(entity, "spot").as_vector().y, ai::get(entity, "who").as_entity()->name()));
        ai::set(entity, "who", {});
        engine::print(std::format("parity: {}", !fails([&] { ai::get(entity, "nothing"); })));
        engine::print(std::format("parity: {} {}", !fails([&] { ai::step(*scene::find("Thief")); }), ai::finish(entity)));
        events::on("looked", [this](const Value& who) { engine::print(std::format("parity: {} looked, count {}", who.as_entity()->name(), ai::get(entity, "count").as_number())); });
        events::on("noticed", [](const Value& who) { engine::print(std::format("parity: {} noticed {}", who.as_entity()->name(), senses::target(*who.as_entity())->name())); });
        events::on("lost", [](const Value& who) { engine::print(std::format("parity: {} lost them", who.as_entity()->name())); });
    }

    void shout() {
        engine::print(std::format("parity: shouts at {}, on {}", ai::get(entity, "who").as_entity()->name(), ai::step(entity)));
        timer::after(0.5, [this] { engine::print(std::format("parity: finished {}", ai::finish(entity))); });
    }

    void onUpdate(float) override {
        const auto f = game::frame();
        if (f == 20) {
            senses::noise({3, 0, 0}, 9, scene::find("Thief"));
            engine::print(std::format("parity: heard at {}, {}, sees {}", senses::place(entity)->x, senses::how(entity), senses::sees(entity)));
        } else if (f == 60) {
            scene::find("Thief")->set_position({5, 0.7f, 0});
        } else if (f == 120) {
            engine::print(std::format("parity: alarm {}, {}, sure {}", ai::get(entity, "alarm").as_bool(), ai::step(entity), senses::sure(entity, scene::find("Thief"))));
            ai::stop(entity);
        } else if (f == 125) {
            engine::print(std::format("parity: stopped '{}'", ai::step(entity)));
            scene::find("Thief")->destroy();
        } else if (f == 130) {
            ai::restart(entity);
            engine::print(std::format("parity: again {} {}", ai::get(entity, "alarm").as_bool(), ai::get(entity, "count").as_number()));
            senses::hurt(entity, {}, Vec3{0, 0, 7});
            engine::print(std::format("parity: {} from {}", senses::how(entity), senses::place(entity)->z));
        } else if (f == 140) {
            senses::forget(entity);
            engine::print(std::format("parity: {} {}", !senses::place(entity), !senses::target(entity)));
            game::quit();
        }
    }
};
AYANA_BEHAVIOUR(Driver, AYANA_METHOD(Driver, shout));
