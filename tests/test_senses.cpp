// Who notices whom (TODO 7.3, D-410): sight, walls, the time it takes, noises, harm, memory, 2D, and the script API.
#include <ayana/scene/Physics3D.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Senses.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>

using namespace ayana;
using namespace ayana::scene;
using math::vec3;

namespace {

struct Night {
    Scene scene;
    SenseSystem senses;
    std::unique_ptr<Physics3D> physics = createPhysics3D();
    EntityId guard, thief;
    int noticed = 0, lost = 0;
    Night() {
        guard = scene.create("Guard");
        scene.set(guard, SensesComponent{.eyes = {0, 1.6f, 0}});
        thief = scene.create("Thief");
        scene.info(thief).tag = "Player";
        scene.set(thief, Collider3D{.shape = ColliderShape3D::Capsule, .radius = 0.3f, .height = 1.8f, .offset = {0, 0.9f, 0}});
    }
    ~Night() { physics->stop(scene); }
    SensesComponent& settings() { return *scene.get<SensesComponent>(guard); }
    void wall(vec3 at, vec3 size) {
        const EntityId e = scene.create("Wall");
        scene.transform(e).position = at;
        scene.set(e, Collider3D{.size = size});
    }
    void start() {
        physics->start(scene, {});
        senses.setPhysics(nullptr, physics.get());
    }
    void at(vec3 place) {
        scene.transform(thief).position = place;
        physics->syncTransform(scene, thief);
    }
    void wait(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 60.0f + 0.5f); ++i)
            for (const SenseSystem::Event& e : senses.update(scene, 1.0f / 60.0f)) ++(e.noticed ? noticed : lost);
    }
};

} // namespace

TEST_CASE("Senses: it sees who's in front of it and near enough, and is sure after a moment") {
    Night n;
    n.start();
    n.at({0, 0, -8});
    n.wait(0.1f);
    CHECK(n.senses.of(n.guard, n.thief)->seen);
    CHECK_FALSE(n.senses.of(n.guard, n.thief)->noticed);
    CHECK(n.senses.first(n.guard, true) == nullptr);
    n.wait(0.6f);
    REQUIRE(n.senses.first(n.guard, true));
    CHECK(n.senses.first(n.guard, true)->who == n.thief);
    CHECK(n.noticed == 1);

    n.senses.forget(n.guard);
    for (const vec3 no : {vec3{0, 0, -13}, vec3{0, 0, 5}, vec3{-9, 0, -3}}) { // too far, behind, too far to the side
        n.at(no);
        n.wait(0.5f);
        CHECK(n.senses.of(n.guard, n.thief) == nullptr);
    }
    n.at({0, 0, 1}); // behind, but close
    n.wait(0.3f);
    CHECK(n.senses.of(n.guard, n.thief)->noticed);

    n.senses.forget(n.guard);
    n.settings().facing = 180.0f;
    n.at({0, 0, 8});
    n.wait(0.7f);
    CHECK(n.senses.of(n.guard, n.thief)->noticed);
}

TEST_CASE("Senses: walls hide, its own parts don't, and it remembers for a while") {
    Night n;
    n.wall({0, 1.5f, -4}, {4, 3, 0.3f});
    const EntityId hat = n.scene.create("Hat"); // in front of its eyes
    n.scene.setParent(hat, n.guard);
    n.scene.transform(hat).position = {0, 1.6f, -0.4f};
    n.scene.set(hat, Collider3D{.size = {0.5f, 0.5f, 0.1f}});
    n.start();
    n.at({0, 0, -8});
    n.wait(1.0f);
    CHECK(n.senses.of(n.guard, n.thief) == nullptr);
    n.at({5, 0, -8});
    n.wait(1.0f);
    REQUIRE(n.senses.of(n.guard, n.thief));
    CHECK(n.senses.of(n.guard, n.thief)->noticed);
    n.at({0, 0, -8});
    n.wait(4.0f);
    const auto* k = n.senses.of(n.guard, n.thief);
    REQUIRE(k);
    CHECK_FALSE(k->seen);
    CHECK(k->noticed);
    CHECK(k->place.x == doctest::Approx(5));
    CHECK(k->since == doctest::Approx(4).epsilon(0.02));
    n.wait(4.2f);
    CHECK(n.senses.of(n.guard, n.thief) == nullptr);
    CHECK(n.lost == 1);
}

TEST_CASE("Senses: who's hard to see is seen from nearer and later") {
    Night n;
    n.scene.set(n.thief, Noticeable{.visibility = 0.5f});
    n.start();
    n.at({0, 0, -8});
    n.wait(1.0f);
    CHECK(n.senses.of(n.guard, n.thief) == nullptr);
    n.at({0, 0, -5});
    n.wait(0.3f);
    CHECK(n.senses.of(n.guard, n.thief)->seen);
    CHECK_FALSE(n.senses.of(n.guard, n.thief)->noticed);
    n.wait(1.0f);
    CHECK(n.senses.of(n.guard, n.thief)->noticed);
    n.senses.forget(n.guard);
    n.scene.get<Noticeable>(n.thief)->visibility = 0.0f;
    n.at({0, 0, -1});
    n.wait(1.0f);
    CHECK(n.senses.of(n.guard, n.thief) == nullptr);
}

TEST_CASE("Senses: noises and harm") {
    Night n;
    n.wall({0, 1.5f, 6}, {20, 3, 0.3f});
    n.start();
    n.at({0, 0, 8}); // behind it, and behind a wall
    n.senses.noise(n.scene, {0, 0, 8}, 10.0f, n.thief);
    CHECK(n.senses.clue(n.guard) == nullptr); // half of it comes through
    n.senses.noise(n.scene, {0, 0, 8}, 20.0f, n.thief);
    REQUIRE(n.senses.clue(n.guard));
    CHECK(n.senses.clue(n.guard)->how == Sense::Heard);
    CHECK_FALSE(n.senses.clue(n.guard)->noticed);
    CHECK(n.senses.clue(n.guard)->place.z == 8.0f);
    n.wait(0.5f);
    n.senses.noise(n.scene, {3, 0, 4}, 6.0f, kNoEntity); // a stone
    CHECK(n.senses.clue(n.guard)->who == kNoEntity);
    CHECK(n.senses.first(n.guard, false)->who == n.thief);
    n.senses.hurt(n.scene, n.guard, n.thief, {});
    CHECK(n.senses.clue(n.guard)->how == Sense::Hurt);
    CHECK(n.senses.first(n.guard, true)->who == n.thief);
    n.wait(0.1f);
    CHECK(n.noticed == 1);
    n.senses.forget(n.guard);
    n.settings().hearing = 0.0f;
    n.senses.noise(n.scene, {0, 0, 1}, 20.0f, n.thief);
    CHECK(n.senses.clue(n.guard) == nullptr);
    n.scene.destroy(n.thief); // nothing left of them
    n.wait(0.1f);
    CHECK(n.senses.first(n.guard, false) == nullptr);
}

TEST_CASE("Senses: in 2D it looks to its right, or left when it's flipped") {
    Scene s;
    PhysicsSystem2D physics;
    SenseSystem senses;
    const EntityId guard = s.create("Guard"), thief = s.create("Thief"), wall = s.create("Wall");
    s.set(guard, SensesComponent{.sight = 8, .eyes = {}, .flat = true});
    s.set(guard, SpriteRenderer{});
    s.info(thief).tag = "Player";
    s.set(thief, Collider2D{});
    s.set(wall, Collider2D{});
    s.transform(thief).position = {5, 0, 0};
    s.transform(wall).position = {-3, 0, 0};
    physics.start(s);
    senses.setPhysics(&physics, nullptr);
    senses.update(s, 0.1f);
    CHECK(senses.of(guard, thief));
    senses.forget(guard);
    s.get<SpriteRenderer>(guard)->flipX = true;
    senses.update(s, 0.1f);
    CHECK_FALSE(senses.of(guard, thief));
    for (const float x : {-5.0f, -2.0f}) { // behind the wall, then before it
        s.transform(thief).position = {x, 0, 0};
        physics.syncTransform(s, thief);
        senses.update(s, 0.1f);
        CHECK((senses.of(guard, thief) != nullptr) == (x > -3.0f));
    }
    physics.stop(s);
}

TEST_CASE("Senses: scripts ask, and hear who's noticed") {
    Scene s;
    const EntityId guard = s.create("Guard"), thief = s.create("Thief");
    s.set(guard, SensesComponent{.noticeAfter = 0.0f, .memory = 0.5f});
    s.info(thief).tag = "Player";
    s.transform(thief).position = {0, 1.6f, -5};
    scripting::ScriptSystem scripts;
    scripts.init(s, nullptr, nullptr, [](const std::string&) { return std::optional<std::string>(); });
    scripts.startScripts();
    const auto run = [&](const char* code) {
        const auto r = scripts.execute(code);
        return r.ok ? std::string() : r.text;
    };
    scene::Simulation none;
    CHECK(run(R"(
        guard, heard = scene.find("Guard"), ""
        events.on("noticed", function(who) heard ..= "+" .. who.name end)
        events.on("lost", function(who) heard ..= "-" .. who.name end)
        assert(senses.target(guard) == nil and senses.place(guard) == nil and senses.how(guard) == "")
    )") == "");
    scripts.runFrame(0.1f, none);
    CHECK(run("assert(senses.target(guard).name == 'Thief' and senses.sees(guard) and senses.sees(guard, scene.find('Thief')) and senses.sure(guard) == 1 and senses.how(guard) == 'seen' and heard == '+Guard', heard)") == "");
    s.transform(thief).position = {0, 1.6f, 50};
    for (int i = 0; i < 7; ++i) scripts.runFrame(0.1f, none);
    CHECK(run("assert(senses.target(guard) == nil and not senses.sees(guard) and heard == '+Guard-Guard', heard)") == "");
    CHECK(run("senses.noise(vec(1, 0, 0), 5) assert(senses.place(guard) == vec(1, 0, 0) and senses.how(guard) == 'heard' and senses.target(guard) == nil)") == "");
    CHECK(run("senses.hurt(guard, scene.find('Thief')) assert(senses.target(guard).name == 'Thief' and senses.how(guard) == 'hurt') senses.forget(guard) assert(senses.sure(guard) == 0)") == "");
    CHECK_FALSE(scripts.execute("senses.target(scene.find('Thief'))").ok); // it has none
    CHECK_FALSE(scripts.execute("senses.noise(vec(0, 0, 0), -1)").ok);
    scripts.shutdown();
}
