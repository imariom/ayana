// Navigation in 3D (TODO 3.9): making the mesh from a level, finding the way, and walking it, alone and among others.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/scene/Navigation.h>
#include <ayana/scene/Physics3D.h>
#include <ayana/scene/SceneFile.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace ayana;
using math::vec3;
using scene::EntityId;

namespace {

struct Level {
    scene::Scene scene;
    scene::NavigationSystem nav;
    std::unique_ptr<scene::Physics3D> physics; // when it plays
    EntityId map;
    Level() {
        box("Floor", {0, -0.5f, 0}, {20, 1, 20});
        map = scene.create("Map");
        scene.set<scene::NavigationMesh>(map);
    }
    scene::NavigationMesh& settings() { return *scene.get<scene::NavigationMesh>(map); }
    EntityId box(const char* name, vec3 at, vec3 size, math::quat turn = {}) {
        const EntityId e = scene.create(name);
        scene.transform(e).position = at;
        scene.transform(e).rotation = turn;
        scene.set(e, scene::Collider3D{.size = size});
        return e;
    }
    EntityId walker(vec3 at) {
        const EntityId e = scene.create("Walker");
        scene.transform(e).position = at;
        return e;
    }
    std::vector<vec3> path(vec3 from, vec3 to) {
        std::string error;
        std::vector<vec3> p = nav.path(scene, map, from, to, error);
        CHECK(error == "");
        return p;
    }
    bool walk(EntityId e, vec3 to, float speed = 3.0f) {
        std::string error;
        const bool goes = nav.walk(scene, e, map, to, speed, error);
        CHECK(error == "");
        return goes;
    }
    void play() {
        physics = scene::createPhysics3D();
        physics->start(scene, {});
        nav.setPhysics(physics.get());
    }
    template <typename F>
    void run(float seconds, F each, float dt = 1.0f / 60.0f) {
        for (float t = 0; t < seconds; t += dt) {
            nav.update(scene, dt);
            if (physics) {
                physics->syncActive(scene);
                physics->step(scene, dt);
            }
            each();
        }
    }
    void run(float seconds) { run(seconds, [] {}); }
    vec3 at(EntityId e) { return scene.worldMatrix(e).cols[3].xyz(); }
};

float flat(vec3 a, vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); }
float lengthOf(vec3 from, const std::vector<vec3>& way) {
    float sum = 0;
    for (const vec3 p : way) sum += math::length(p - std::exchange(from, p));
    return sum;
}

} // namespace

TEST_CASE("Navigation: the way goes straight in the open, and round a wall at a walker's width") {
    Level l;
    const std::vector<vec3> open = l.path({-5, 0, 0}, {5, 0, 0});
    REQUIRE(open.size() == 1);
    CHECK(flat(open[0], {5, 0, 0}) < 0.01f);

    Level w;
    w.box("Wall", {0, 1, -2}, {1, 3, 16}); // open past z = 6
    const std::vector<vec3> round = w.path({-5, 0, 0}, {5, 0, 0});
    REQUIRE(round.size() >= 3);
    vec3 from{-5, 0, 0};
    float near = 100; // how close it passes by the wall
    for (const vec3 p : round) {
        for (float t = 0; t <= 1; t += 0.01f) {
            const vec3 q = from + (p - from) * t;
            near = std::min(near, std::hypot(std::max(std::abs(q.x) - 0.5f, 0.0f), std::max(q.z - 6.0f, 0.0f)));
        }
        from = p;
    }
    CHECK(near > 0.36f); // the walker's half, less what cells round
    CHECK(near < 0.6f);
    // The shortest there is: round the two corners of the wall, a radius away.
    const float shortest = 2.0f * std::hypot(5.0f - 0.9f, 6.4f) + 1.8f;
    CHECK(lengthOf({-5, 0, 0}, round) == doctest::Approx(shortest).epsilon(0.06));
}

TEST_CASE("Navigation: no way to where one can't stand or can't get") {
    Level l;
    l.box("Wall", {0, 1, 0}, {1, 3, 20}); // from side to side
    l.box("Table", {-5, 3, -5}, {3, 0.2f, 3});
    CHECK(l.path({-5, 0, 0}, {5, 0, 0}).empty());
    CHECK(l.path({-5, 0, 0}, {-50, 0, 0}).empty());
    CHECK(!l.path({-5, 0, 0}, {-5, 0, 5}).empty());
    const EntityId e = l.walker({-5, 0, 0});
    CHECK(!l.walk(e, {5, 0, 0}));
    CHECK(!l.nav.walking(e));
}

TEST_CASE("Navigation: steps, slopes and ceilings, by the settings") {
    const auto reaches = [](float step, float degrees, float ceiling, float climb, float slope, float height) {
        Level l;
        l.settings().stepHeight = climb;
        l.settings().maxSlope = slope;
        l.settings().agentHeight = height;
        l.box("Left", {0, 2, -6}, {1, 5, 8}); // a gate between them, 4 wide
        l.box("Right", {0, 2, 6}, {1, 5, 8});
        if (step > 0) l.box("Step", {0, step * 0.5f - 0.01f, 0}, {1.2f, step, 4});
        if (ceiling > 0) l.box("Lintel", {0, ceiling + 1, 0}, {1, 2, 4});
        if (degrees > 0) { // a roof-like hump: up, and down
            const float a = math::radians(degrees), side = 3.0f;
            l.box("Up", {-side * 0.5f * std::cos(a), side * 0.5f * std::sin(a) - 0.1f, 0}, {side, 0.2f, 4}, math::quat::fromAxisAngle({0, 0, 1}, a));
            l.box("Down", {side * 0.5f * std::cos(a), side * 0.5f * std::sin(a) - 0.1f, 0}, {side, 0.2f, 4}, math::quat::fromAxisAngle({0, 0, 1}, -a));
        }
        return !l.path({-5, 0, 0}, {5, 0, 0}).empty();
    };
    CHECK(reaches(0, 0, 0, 0.4f, 45, 1.8f));
    CHECK(reaches(0.3f, 0, 0, 0.4f, 45, 1.8f));
    CHECK(!reaches(0.8f, 0, 0, 0.4f, 45, 1.8f));
    CHECK(reaches(0.8f, 0, 0, 1.0f, 45, 1.8f));
    CHECK(reaches(0, 30, 0, 0.2f, 45, 1.8f));
    CHECK(!reaches(0, 30, 0, 0.2f, 20, 1.8f));
    CHECK(reaches(0, 0, 2.2f, 0.4f, 45, 1.8f));
    CHECK(!reaches(0, 0, 1.4f, 0.4f, 45, 1.8f));
    CHECK(reaches(0, 0, 1.4f, 0.4f, 45, 1.0f));
}

TEST_CASE("Navigation: only what stands still counts, and an area keeps to itself") {
    Level l;
    const EntityId crate = l.box("Crate", {0, 1, 0}, {1, 3, 20});
    l.scene.set(crate, scene::RigidBody3D{});
    CHECK(!l.path({-5, 0, 0}, {5, 0, 0}).empty()); // it moves: it's no wall
    Level t;
    t.scene.get<scene::Collider3D>(t.box("Trigger", {0, 1, 0}, {1, 3, 20}))->sensor = true;
    CHECK(!t.path({-5, 0, 0}, {5, 0, 0}).empty());
    Level a;
    a.settings().area = {8, 4, 8};
    CHECK(!a.path({-3, 0, 0}, {3, 0, 0}).empty());
    CHECK(a.path({-3, 0, 0}, {8, 0, 0}).empty());
}

TEST_CASE("Navigation: every shape of collider is in the level, scaled, turned and off its object's middle") {
    using Shape = scene::ColliderShape3D;
    for (const Shape shape : {Shape::Box, Shape::Sphere, Shape::Capsule, Shape::Convex, Shape::Mesh})
        for (const bool moved : {false, true})
            for (const vec3 scale : {vec3{1, 1, 1}, vec3{2, 2, 2}, vec3{3, 2, 1}}) {
                CAPTURE(static_cast<int>(shape));
                CAPTURE(moved);
                Level l;
                const EntityId e = l.scene.create("Thing");
                l.scene.transform(e).position = {4, 1, -3};
                l.scene.transform(e).scale = scale;
                l.scene.set(e, scene::Collider3D{.shape = shape, .offset = moved ? vec3{1, 0.5f, 0} : vec3{}});
                l.scene.set(e, scene::MeshRenderer{}); // the cube, for the shapes from a model
                const std::vector<vec3> all = scene::levelTriangles(l.scene, nullptr);
                REQUIRE(all.size() > 12 * 3);
                vec3 low{100, 100, 100}, high{-100, -100, -100};
                for (const vec3 p : all)
                    if (p.y > 0.01f) low = math::min(low, p), high = math::max(high, p);
                const vec3 middle = (low + high) * 0.5f, want = vec3{4, 1, -3} + (moved ? vec3{scale.x, 0.5f * scale.y, 0} : vec3{});
                CHECK(std::abs(middle.x - want.x) < 0.1f);
                CHECK(std::abs(middle.z - want.z) < 0.1f);
                CHECK(high.y > want.y + 0.4f);
            }
}

TEST_CASE("Navigation: the file, and files that aren't one") {
    Level l;
    std::string error;
    const std::vector<vec3> triangles = scene::levelTriangles(l.scene, nullptr);
    CHECK(triangles.size() == 12 * 3); // a box
    const std::vector<u8> file = scene::buildNavMesh(triangles, l.settings(), {}, &error);
    REQUIRE(!file.empty());
    CHECK(file == scene::buildNavMesh(triangles, l.settings(), {})); // the same level makes the same file
    const auto map = scene::openNavMesh(file, &error);
    REQUIRE(map);
    for (const vec3 p : map->triangles()) {
        CHECK(std::abs(p.y) < 0.2f);
        CHECK(std::max(std::abs(p.x), std::abs(p.z)) < 10.0f); // within the floor, by a radius
    }
    for (usize n = 0; n < file.size(); n += 97) CHECK(!scene::openNavMesh(std::span(file).first(n), &error));
    CHECK(error != "");
    CHECK(scene::buildNavMesh({}, l.settings(), {}, &error).empty());
    CHECK(error == "there are no 3D colliders that stand still");
}

TEST_CASE("Navigation: an object walks there, at its speed, facing where it goes, and stops") {
    Level l;
    l.box("Wall", {0, 1, -2}, {1, 3, 16});
    const EntityId e = l.walker({-5, 1, 0}); // its middle is a little above the ground
    REQUIRE(l.walk(e, {5, 0, 0}));
    CHECK(l.nav.walking(e));
    float fastest = 0, height = 0;
    vec3 last = l.at(e);
    l.run(10, [&] {
        const vec3 now = l.at(e);
        fastest = std::max(fastest, flat(now, last) * 60.0f);
        height = std::max(height, std::abs(now.y - 1.0f));
        CHECK(!(std::abs(now.x) < 0.5f && now.z < 6.0f)); // never in the wall
        last = now;
    });
    CHECK(!l.nav.walking(e));
    CHECK(flat(l.at(e), {5, 0, 0}) < 0.2f);
    CHECK(fastest == doctest::Approx(3.0f).epsilon(0.03));
    CHECK(height < 0.1f);

    REQUIRE(l.walk(e, {5, 0, 8})); // +Z: half a turn from where objects look
    l.run(1);
    const vec3 ahead = math::rotate(l.scene.worldRotation(e), {0, 0, -1});
    CHECK(ahead.z > 0.95f);
    l.nav.stop(l.scene, e);
    const vec3 stopped = l.at(e);
    l.run(0.5f);
    CHECK(flat(l.at(e), stopped) < 0.001f);
    CHECK(!l.nav.walking(e));
    REQUIRE(l.walk(e, {5, 0, -8}));
    l.scene.destroy(e); // it goes away on the way
    l.run(0.5f);
    CHECK(!l.nav.walking(e));
}

TEST_CASE("Navigation: a character controller and a body walk by their velocity") {
    Level l;
    l.box("Wall", {0, 1, -2}, {1, 3, 16});
    l.box("Step", {4, 0.1f, 5}, {3, 0.2f, 8});
    const EntityId hero = l.walker({-5, 0.95f, 2}), ball = l.walker({-5, 0.95f, -5});
    l.scene.set(hero, scene::Collider3D{.shape = scene::ColliderShape3D::Capsule, .radius = 0.35f, .height = 1.8f});
    l.scene.set<scene::CharacterController3D>(hero);
    l.scene.set(ball, scene::Collider3D{.shape = scene::ColliderShape3D::Capsule, .radius = 0.35f, .height = 1.8f});
    l.scene.set(ball, scene::RigidBody3D{.fixedRotation = true});
    l.play();
    REQUIRE(l.walk(hero, {4, 0.2f, 4}));
    REQUIRE(l.walk(ball, {-5, 0, 8}));
    l.run(12);
    CHECK(flat(l.at(hero), {4, 0, 4}) < 0.25f);
    CHECK(l.at(hero).y > 1.0f); // it's on the step
    CHECK(flat(l.at(ball), {-5, 0, 8}) < 0.3f);
    CHECK(!l.nav.walking(hero));
    CHECK(!l.nav.walking(ball));
}

TEST_CASE("Navigation: walkers keep out of each other's way") {
    const auto closest = [](bool avoid, int& arrived) {
        Level l;
        std::vector<EntityId> all;
        std::vector<vec3> goals;
        for (int i = 0; i < 8; ++i) { // in a ring, each to the other side
            const float a = static_cast<float>(i) * math::kPi / 4.0f;
            all.push_back(l.walker({6 * std::cos(a), 0, 6 * std::sin(a)}));
            l.scene.set(all.back(), scene::NavigationAgent{.avoid = avoid});
            goals.push_back({-6 * std::cos(a), 0, -6 * std::sin(a)});
        }
        for (usize i = 0; i < all.size(); ++i) REQUIRE(l.walk(all[i], goals[i]));
        float least = 100;
        l.run(15, [&] {
            for (usize i = 0; i < all.size(); ++i)
                for (usize k = 0; k < i; ++k) least = std::min(least, flat(l.at(all[i]), l.at(all[k])));
        });
        arrived = 0;
        for (usize i = 0; i < all.size(); ++i) arrived += flat(l.at(all[i]), goals[i]) < 0.5f && !l.nav.walking(all[i]);
        return least;
    };
    int arrived = 0;
    CHECK(closest(true, arrived) > 0.55f); // their radiuses are 0.8 together; a brush is fine, walking through isn't
    CHECK(arrived == 8);
    CHECK(closest(false, arrived) < 0.4f);
}

TEST_CASE("Navigation: a crowd of 420 gets where it's going, and one that grows goes on as it was") { // D-386
    Level l;
    l.scene.transform(l.scene.all().front()).scale = {5, 1, 5}; // a floor of 100 by 100
    std::vector<EntityId> all;
    std::vector<vec3> goals;
    const auto send = [&](int from, int to) { // rows on the left go to the right, those on the right to the left
        for (int i = from; i < to; ++i) {
            const float side = i % 2 ? 1.0f : -1.0f, x = side * (5.0f + static_cast<float>(i / 2 % 7) * 1.6f), z = static_cast<float>(i / 14) * 1.8f - 27.0f;
            all.push_back(l.walker({x, 0, z}));
            goals.push_back({side * (static_cast<float>(i / 2 % 7) * 1.6f - 14.6f), 0, z}); // who starts in front goes furthest
            REQUIRE(l.walk(all.back(), goals.back()));
        }
    };
    send(0, 60);
    l.run(2);
    const vec3 before = l.at(all[0]);
    CHECK(flat(before, {-5, 0, -27}) > 4.0f);
    send(60, 420); // more than there was room for, twice over: the first ones don't stop or jump
    l.nav.update(l.scene, 1.0f / 60.0f);
    CHECK(flat(l.at(all[0]), before) > 0.02f);
    CHECK(flat(l.at(all[0]), before) < 0.08f);
    for (int k = 0; k < 40; ++k) l.scene.destroy(all[static_cast<usize>(100 + k)]); // some leave on the way, and others take their places
    l.run(1.0f / 30.0f);
    int through = 0, pairs = 0;
    l.run(27, [&, n = 0]() mutable {
        if (++n % 60) return;
        for (usize i = 0; i < all.size(); ++i)
            for (usize k = 0; k < i; ++k)
                if (l.scene.exists(all[i]) && l.scene.exists(all[k]) && std::abs(l.at(all[i]).z - l.at(all[k]).z) < 2.0f) ++pairs, through += flat(l.at(all[i]), l.at(all[k])) < 0.35f;
    }, 1.0f / 30.0f);
    int arrived = 0;
    for (usize i = 0; i < all.size(); ++i) arrived += l.scene.exists(all[i]) && !l.nav.walking(all[i]) && flat(l.at(all[i]), goals[i]) < 4.1f;
    CHECK(arrived >= 370); // of 380: where a row of others stands in the way, they settle a few steps off
    CHECK(pairs > 1000);
    CHECK(through * 200 < pairs); // hardly anyone walks through another
}

// tools/samples/gen_marketday.py has this write the mesh of its square, with AYANA_WRITE_NAVMESH set to the sample's folder.
TEST_CASE("navigation: Market Day's mesh is that of its square") {
    const char* write = std::getenv("AYANA_WRITE_NAVMESH");
    const std::filesystem::path root = std::filesystem::path(write ? write : AYANA_SOURCE_DIR "/samples/MarketDay") / "Assets", file = root / "Scenes" / "Main.navmesh";
    assets::AssetDatabase db;
    REQUIRE(db.open(root));
    std::string error;
    auto level = scene::loadSceneFile(root / "Scenes" / "Main.scene", &error, &db);
    REQUIRE_MESSAGE(level.has_value(), error);
    EntityId map;
    level->world().view<scene::NavigationMesh>().each([&](EntityId e, scene::NavigationMesh&) { map = e; });
    const auto* settings = level->get<scene::NavigationMesh>(map);
    REQUIRE(settings);
    const std::vector<u8> made = scene::buildNavMesh(scene::levelTriangles(*level, &db), *settings, level->worldMatrix(map).cols[3].xyz(), &error);
    REQUIRE_MESSAGE(!made.empty(), error);
    if (write) std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(made.data()), static_cast<std::streamsize>(made.size()));
    std::ifstream in(file, std::ios::binary);
    const std::vector<u8> kept{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const auto now = scene::openNavMesh(made, &error), was = scene::openNavMesh(kept, &error);
    REQUIRE_MESSAGE((now && was), error);
    // Not byte for byte, as another processor may round otherwise: but every way is as long.
    const auto length = [](const scene::NavMap& m, vec3 from, vec3 to) {
        float sum = 0.0f;
        for (const vec3 p : m.path(from, to)) {
            sum += math::length(p - from);
            from = p;
        }
        return sum;
    };
    const vec3 places[] = {{0, 0, 14.5f}, {6, 0, 11}, {6, 0, -6}, {-6.5f, 0, -11.5f}, {-6.5f, 0, 0}, {15, 0, 5}, {-15, 0, 8}};
    for (const vec3 a : places)
        for (const vec3 b : places) {
            CHECK(length(*was, a, b) == doctest::Approx(length(*now, a, b)).epsilon(0.02));
            if (math::length(a - b) > 1.0f) CHECK(length(*was, a, b) > 1.0f);
        }
}
