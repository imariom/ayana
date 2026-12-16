// The simulation step without 2D physics (TODO 0.10, D-240): a made-up system beside PhysicsSystem2D, as 3D physics will be.
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Simulation.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace ayana;
using namespace ayana::scene;

namespace {

// Raises every object it knows by one unit a second, and writes down what's asked of it.
class Lift final : public SimulationSystem {
public:
    std::vector<std::string> log;
    std::vector<EntityId> objects;
    std::vector<PhysicsEvent> events;
    std::vector<EntityId> moved;
    float fraction = -1.0f;
    int steps = 0;
    bool on = true;

    void start() { resetClock(); }
    bool running() const override { return on; }
    void stop(Scene&) override { on = false; }
    void syncActive(Scene&) override { log.push_back("sync"); }
    void addEntity(Scene&, EntityId id) override { objects.push_back(id); }
    void removeEntity(Scene&, EntityId id) override { std::erase(objects, id); }
    void rebuild(Scene&, EntityId) override { log.push_back("rebuild"); }
    void syncTransform(const Scene&, EntityId id) override { moved.push_back(id); }
    void eachEvent(const std::function<void(const PhysicsEvent&)>& f) const override {
        for (const PhysicsEvent& e : events) f(e);
    }

private:
    void beginFrame(Scene&, int n) override { log.push_back("frame " + std::to_string(n)); }
    void beginStep(Scene&) override { log.push_back("before"); }
    void stepOnce(Scene& scene) override {
        log.push_back("step");
        ++steps;
        for (const EntityId id : objects) scene.get<Transform>(id)->position.y += kFixedStep;
    }
    void endFrame(Scene&, float f) override {
        log.push_back("end");
        fraction = f;
    }
};

constexpr float kStep = SimulationSystem::kFixedStep;

} // namespace

TEST_CASE("simulation: steps are fixed, and what's left over carries on") {
    Scene scene;
    Lift lift;
    std::vector<float> fixed;
    const auto update = [&](float s) {
        fixed.push_back(s);
        lift.log.push_back("fixed");
    };
    lift.step(scene, kStep * 2.5f, update);
    CHECK(lift.log == std::vector<std::string>{"frame 2", "before", "fixed", "step", "before", "fixed", "step", "end"});
    CHECK(fixed == std::vector<float>{kStep, kStep});
    CHECK(lift.fraction == doctest::Approx(0.5f));
    lift.log.clear();
    lift.step(scene, kStep * 0.25f, update);
    CHECK(lift.log == std::vector<std::string>{"frame 0", "end"}); // too short for a step
    CHECK(lift.fraction == doctest::Approx(0.75f));
    lift.step(scene, kStep * 0.3f, update);
    CHECK(lift.steps == 3);

    lift.steps = 0;
    lift.step(scene, 100.0f, update); // a long pause isn't caught up with
    CHECK(lift.steps <= 16);
    lift.steps = 0;
    for (const float nothing : {0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) lift.step(scene, nothing, update);
    CHECK(lift.steps == 0);
    lift.on = false;
    lift.log.clear();
    lift.step(scene, 1.0f, update);
    CHECK(lift.log.empty());
}

TEST_CASE("simulation: systems in a list take each step together, with one fixed update") {
    Scene scene;
    const EntityId ball = scene.create("Ball");
    scene.get<Transform>(ball)->position = {0, 10, 0};
    scene.set(ball, RigidBody2D{});
    scene.set(ball, Collider2D{});
    const EntityId alone = scene.create("Alone");
    scene.get<Transform>(alone)->position = {0, 10, 0};
    scene.set(alone, RigidBody2D{});
    scene.set(alone, Collider2D{});
    PhysicsSystem2D physics;
    PhysicsSettings2D settings;
    settings.layers = {}; // the two don't meet
    Lift lift;
    Simulation all;
    CHECK(all.running()); // nothing to simulate, and still the fixed update runs
    int fixed = 0;
    all.step(scene, kStep * 3.0f + 1e-5f, [&](float) { ++fixed; });
    CHECK(fixed == 3);
    all.add(physics);
    CHECK_FALSE(all.running());
    all.add(lift);
    CHECK(systemOf<PhysicsSystem2D>(&all) == &physics);
    CHECK(systemOf<Lift>(&all) == &lift);
    CHECK(systemOf<PhysicsSystem2D>(&lift) == nullptr);
    CHECK(systemOf<PhysicsSystem2D>(nullptr) == nullptr);

    all.stop(scene);
    lift.on = true;
    physics.start(scene, settings);
    fixed = 0;
    for (int i = 0; i < 30; ++i) all.step(scene, kStep + 1e-6f, [&](float) { ++fixed; });
    CHECK(fixed == 30);
    CHECK(lift.steps == 30);
    const float together = scene.get<Transform>(ball)->position.y;
    CHECK(together < 9.0f); // it fell

    // The same fall with 2D physics by itself.
    scene.get<Transform>(ball)->position = {0, 10, 0};
    physics.start(scene, settings);
    for (int i = 0; i < 30; ++i) physics.step(scene, kStep + 1e-6f);
    CHECK(scene.get<Transform>(ball)->position.y == together);
}

TEST_CASE("simulation: scripts work with a system that isn't 2D physics") {
    Scene scene;
    const EntityId a = scene.create("A"), b = scene.create("B");
    for (const EntityId id : {a, b}) {
        Scripts scripts;
        scripts.entries.push_back({.path = "s.lua"});
        scene.set(id, scripts);
    }
    Lift lift;
    Simulation all;
    all.add(lift);
    for (const bool listed : {true, false}) { // in a list, or by itself
        CAPTURE(listed);
        SimulationSystem& simulation = listed ? static_cast<SimulationSystem&>(all) : lift;
        lift.objects = {a};
        lift.events.clear();
        lift.moved.clear();
        scripting::ScriptSystem scripts;
        scripts.init(scene, &simulation, nullptr, [](const std::string&) -> std::optional<std::string> {
            return R"(
                local function hear(what) game.state.heard = (game.state.heard or "") .. what .. "; " end
                function on_fixed_update(self) game.state.fixed = (game.state.fixed or 0) + 1 end
                function on_trigger_enter(self, other) hear(self.name .. " in " .. other.name) end
                function on_collision_exit(self, other) hear(self.name .. " off " .. tostring(other)) end
            )";
        });
        scripts.startScripts();
        const float y = scene.get<Transform>(a)->position.y;
        lift.events = {{a, b, PhysicsEvent::Kind::TriggerEnter}, {a, kNoEntity, PhysicsEvent::Kind::CollisionExit}};
        scripts.runFrame(kStep * 2.0f + 1e-5f, simulation);
        CHECK(scene.get<Transform>(a)->position.y == doctest::Approx(y + 2.0f * kStep));
        CHECK(scripts.execute("return game.state.fixed").text == "4"); // two scripts, two steps
        CHECK(scripts.execute("return game.state.heard").text == "A in B; B in A; A off nil; ");

        // What scripts make, move and destroy reaches it, and 2D calls without 2D physics do no harm.
        const usize before = lift.objects.size();
        scripts.execute("copy = scene.spawn(scene.find('A'))");
        CHECK(lift.objects.size() == before + 1);
        scripts.execute("copy.position = vector.create(5, 5, 0)");
        CHECK(lift.moved.size() >= 1);
        CHECK(scripts.execute("return physics.raycast(vector.create(0,0,0), vector.create(1,0,0)) == nil").text == "true");
        scripts.execute("copy.velocity = vector.create(1, 0, 0)");
        scripts.execute("copy:destroy()");
        scripts.runFrame(kStep, simulation);
        CHECK(lift.objects.size() == before);
        scripts.shutdown();
    }
}
