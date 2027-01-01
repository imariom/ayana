// Cloth (TODO 4.17, D-292; models and tearing TODO 9.14, D-462): Jolt soft bodies that hang from their objects, follow them, catch on colliders and on moving
// bodies, and blow in the wind. No GPU.
#include "AnimatedModel.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/scene/Animation3D.h>
#include <ayana/scene/ClothShape.h>
#include <ayana/scene/Physics3D.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <set>
#include <string>

using namespace ayana;
using math::quat;
using math::vec3;
using scene::EntityId;

namespace {
struct World {
    scene::Scene scene;
    std::unique_ptr<scene::Physics3D> physics = scene::createPhysics3D();
    scene::PhysicsSettings3D settings;
    World() { settings.interpolate = false; }
    EntityId add(const char* name, vec3 at, scene::Collider3D collider, std::optional<physics::BodyType> body = std::nullopt) {
        const EntityId e = scene.create(name);
        scene.transform(e).position = at;
        scene.set(e, collider);
        if (body) scene.set(e, scene::RigidBody3D{.type = *body, .gravityScale = 0.0f});
        return e;
    }
    EntityId cloth(vec3 at, scene::Cloth c, quat turn = {}) {
        const EntityId e = scene.create("Cloth");
        scene.transform(e).position = at;
        scene.transform(e).rotation = turn;
        scene.set(e, c);
        return e;
    }
    void start() { physics->start(scene, settings); }
    void run(float seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 60.0f)); ++i) step();
    }
    void step() {
        physics->syncActive(scene);
        physics->step(scene, 1.0f / 60.0f);
    }
    const scene::Cloth& of(EntityId e) { return *scene.get<scene::Cloth>(e); }
    vec3 point(EntityId e, u32 column, u32 row) { return of(e).points.at(usize{row} * of(e).columns + column); }
    // The average of a row.
    vec3 row(EntityId e, u32 r) {
        vec3 sum{};
        for (u32 i = 0; i < of(e).columns; ++i) sum = sum + point(e, i, r);
        return sum * (1.0f / static_cast<float>(of(e).columns));
    }
};
const quat kLevel = quat::fromAxisAngle({1, 0, 0}, math::kPi / 2); // sticking out along -Z instead of hanging
} // namespace

TEST_CASE("cloth: it falls and hangs from its top edge, which stays where its object is") {
    World w;
    REQUIRE(w.physics);
    const EntityId c = w.cloth({0, 3, 0}, {.size = {1, 1.2f}, .columns = 8, .rows = 10}, kLevel);
    w.start();
    w.run(5.0f);
    REQUIRE(w.of(c).points.size() == 80);
    CHECK(w.row(c, 9).y < 3.0f - 1.0f); // hanging, nearly its whole length below
    CHECK(std::abs(w.row(c, 9).z) < 0.3f); // and nearly still, under where it hangs from
    for (u32 i = 0; i < 8; ++i) { // the pinned edge didn't move
        const vec3 rest = math::transformPoint(w.scene.worldMatrix(c), scene::clothRestPoint(w.of(c), i, 0));
        CHECK(math::length(w.point(c, i, 0) - rest) < 1e-3f);
    }
}

TEST_CASE("cloth: it follows its object as it moves") {
    World w;
    REQUIRE(w.physics);
    const EntityId c = w.cloth({0, 3, 0}, {.size = {1, 1}, .columns = 6, .rows = 6});
    w.start();
    w.run(0.5f);
    for (int i = 0; i < 60; ++i) { // two units to the side, over a second
        w.scene.transform(c).position.x += 2.0f / 60.0f;
        w.step();
    }
    CHECK(w.row(c, 0).x == doctest::Approx(2.0f).epsilon(0.01));
    w.run(3.0f);
    CHECK(w.row(c, 5).x == doctest::Approx(2.0f).epsilon(0.1)); // and the rest came along
}

TEST_CASE("cloth: it drapes over a box instead of falling through it") {
    World w;
    REQUIRE(w.physics);
    w.add("Box", {0, 1.0f, -0.8f}, {.size = {2, 1, 0.8f}}); // top at 1.5, from z -1.2 to -0.4
    const EntityId c = w.cloth({0, 2.0f, 0}, {.size = {1, 1.6f}, .columns = 8, .rows = 14, .thickness = 0.02f}, kLevel);
    w.start();
    w.run(3.0f);
    int over = 0;
    for (const vec3 p : w.of(c).points)
        if (p.z < -0.45f && p.z > -1.15f && std::abs(p.x) < 0.95f) {
            ++over;
            CHECK(p.y > 1.5f - 0.03f); // on it, not in it
        }
    CHECK(over > 0);
    CHECK(w.row(c, 13).y < 1.4f); // what's beyond the box hangs down past its edge
}

TEST_CASE("cloth: the wind blows it out") {
    World w;
    REQUIRE(w.physics);
    const EntityId calm = w.cloth({-3, 3, 0}, {.size = {1, 1.2f}, .columns = 6, .rows = 8});
    const EntityId windy = w.cloth({3, 3, 0}, {.size = {1, 1.2f}, .columns = 6, .rows = 8, .wind = {0, 0, 4}, .gusts = 0.0f});
    w.start();
    w.run(3.0f);
    CHECK(std::abs(w.row(calm, 7).z) < 0.05f);
    CHECK(w.row(windy, 7).z > 0.3f); // downwind
    CHECK(w.row(windy, 7).y > w.row(calm, 7).y); // lifted
}

TEST_CASE("cloth: a body moving through it pushes it aside") { // as big as a character's: it meets the points, not the faces between
    World w;
    REQUIRE(w.physics);
    const EntityId c = w.cloth({0, 3, 0}, {.size = {1.2f, 1.2f}, .columns = 8, .rows = 8});
    const EntityId ball = w.add("Ball", {0, 2.4f, -1.0f}, {.shape = scene::ColliderShape3D::Sphere, .radius = 0.4f}, physics::BodyType::Kinematic);
    w.start();
    w.run(0.5f);
    w.physics->setVelocity(w.scene, ball, {0, 0, 1.5f});
    w.run(1.0f); // the ball goes from z -1 to 0.5, through where the cloth hangs
    float furthest = -1e9f;
    for (u32 i = 0; i < 8; ++i) furthest = std::max(furthest, w.point(c, i, 4).z);
    CHECK(furthest > 0.3f); // where it went, the cloth went ahead of it
}

namespace { // D-462
std::vector<vec3> asMade(const render::ClothMesh& m) { return m.rest; }
// How many pieces it's in: points joined by triangles.
usize pieces(const render::ClothMesh& m) {
    std::vector<u32> group(m.rest.size());
    for (u32 i = 0; i < group.size(); ++i) group[i] = i;
    const auto root = [&](u32 i) {
        while (group[i] != i) i = group[i];
        return i;
    };
    for (usize i = 0; i < m.indices.size(); ++i) group[root(m.pointAt(i))] = root(m.pointAt(i / 3 * 3));
    std::set<u32> out;
    for (u32 i = 0; i < group.size(); ++i) out.insert(root(i));
    return out.size();
}
bool sound(const render::ClothMesh& m, usize triangles) {
    if (m.indices.size() != triangles * 3 || m.black.size() != m.rest.size()) return false;
    for (const u32 i : m.indices)
        if (i >= m.corners.size()) return false;
    for (const auto& c : m.corners)
        if (c.point >= m.rest.size() || c.smooth >= m.smooths) return false;
    return true;
}
const scene::Cloth kSheet{.size = {1, 1}, .columns = 9, .rows = 9};
struct Folder {
    std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ayana-cloth-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assets::AssetDatabase database;
    Folder() {
        std::filesystem::create_directories(dir);
        writeAnimatedModel(dir / "column.gltf");
        database.open(dir);
    }
    // A sheet with its rim painted black, its middle at the origin.
    void sheet(const char* name, float size, int n) {
        std::string bin;
        const auto put = [&](const auto& v) { bin.append(reinterpret_cast<const char*>(&v), sizeof(v)); };
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                for (const float v : {size * (static_cast<float>(i) / static_cast<float>(n - 1) - 0.5f), size * (0.5f - static_cast<float>(j) / static_cast<float>(n - 1)), 0.0f}) put(v);
        const usize painted = bin.size();
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const float shade = i == 0 || j == 0 || i == n - 1 || j == n - 1 ? 0.0f : 1.0f;
                for (const float v : {shade, shade, shade, 1.0f}) put(v);
            }
        const usize faces = bin.size();
        for (int j = 0; j + 1 < n; ++j)
            for (int i = 0; i + 1 < n; ++i)
                for (const int k : {0, n, 1, 1, n, n + 1}) put(static_cast<u16>(j * n + i + k));
        const auto s = [](usize v) { return std::to_string(v); };
        const std::string points = s(static_cast<usize>(n) * static_cast<usize>(n)), half = std::to_string(size / 2);
        std::ofstream(dir / (std::string(name) + ".bin"), std::ios::binary) << bin;
        std::ofstream(dir / name) << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"Paper","mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0,"COLOR_0":1},"indices":2}]}],"accessors":[{"bufferView":0,"componentType":5126,"count":)"
                                  << points << R"(,"type":"VEC3","min":[-)" << half << ",-" << half << ",0],\"max\":[" << half << "," << half << R"(,0]},{"bufferView":1,"componentType":5126,"count":)" << points
                                  << R"(,"type":"VEC4"},{"bufferView":2,"componentType":5123,"count":)" << (bin.size() - faces) / 2 << R"(,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":)" << painted
                                  << R"(},{"buffer":0,"byteOffset":)" << painted << R"(,"byteLength":)" << faces - painted << R"(},{"buffer":0,"byteOffset":)" << faces << R"(,"byteLength":)" << bin.size() - faces
                                  << R"(}],"buffers":[{"byteLength":)" << bin.size() << R"(,"uri":")" << name << ".bin\"}]}";
    }
    ~Folder() {
        std::error_code gone;
        std::filesystem::remove_all(dir, gone);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
};
} // namespace

TEST_CASE("cloth mesh (D-462): a cut across it makes two pieces, one partway a slit, and one beside it nothing") {
    render::ClothMesh m = scene::clothSheet(kSheet);
    REQUIRE(sound(m, 128));
    REQUIRE(pieces(m) == 1);
    std::vector<u32> copies;
    const u64 before = m.revision;
    CHECK_FALSE(scene::cutCloth(m, asMade(m), {-1, 1, 0}, {1, 1, 0}, copies)); // above it
    CHECK_FALSE(scene::cutCloth(m, asMade(m), {-1, -0.5f, 3}, {1, -0.5f, 3}, copies)); // in front of it
    CHECK_FALSE(scene::cutCloth(m, asMade(m), {0, -0.5f, 0}, {0, -0.5f, 0}, copies)); // nowhere
    CHECK_FALSE(scene::cutCloth(m, asMade(m), {0, -0.5f, 1}, {0, -0.5f, -1}, copies)); // straight through: a hole
    CHECK(copies.empty());
    CHECK(m.revision == before);

    render::ClothMesh slit = m;
    REQUIRE(scene::cutCloth(slit, asMade(slit), {-0.6f, -0.55f, 0}, {0, -0.55f, 0}, copies));
    CHECK(pieces(slit) == 1); // still one, with more points
    CHECK(slit.rest.size() == m.rest.size() + copies.size());
    CHECK(sound(slit, 128));

    copies.clear();
    REQUIRE(scene::cutCloth(m, asMade(m), {-0.6f, -0.55f, 0.1f}, {0.6f, -0.55f, -0.1f}, copies));
    CHECK(pieces(m) == 2);
    CHECK(sound(m, 128));
    CHECK(m.revision != before);
    for (usize i = 0; i < copies.size(); ++i) CHECK(math::length(m.rest[81 + i] - m.rest[copies[i]]) == 0.0f);
    std::vector<u32> again;
    CHECK_FALSE(scene::cutCloth(m, asMade(m), {-0.6f, -0.55f, 0.1f}, {0.6f, -0.55f, -0.1f}, again)); // it's apart there already
}

TEST_CASE("cloth mesh (D-462): a stroke of short cuts, each from where the last one ended, comes apart as one long one does") {
    for (const float bend : {0.0f, 0.1f, 0.25f}) {
        for (const int strokes : {2, 5, 13, 40, 90}) {
            CAPTURE(bend);
            CAPTURE(strokes);
            render::ClothMesh m = scene::clothSheet(kSheet);
            std::vector<vec3> now = m.rest;
            int apart = 0;
            for (int i = 0; i < strokes; ++i) {
                const auto at = [&](int k) { const float t = static_cast<float>(k) / static_cast<float>(strokes); return vec3{-0.6f + 1.2f * t, -0.35f - 0.3f * t + bend * std::sin(9.0f * t), 0}; };
                std::vector<u32> copies;
                apart += scene::cutCloth(m, now, at(i), at(i + 1), copies);
                for (const u32 from : copies) now.push_back(vec3(now[from]));
            }
            CHECK(apart > 0);
            CHECK(pieces(m) == 2);
            CHECK(sound(m, 128));
        }
    }
}

TEST_CASE("cloth mesh (D-462): it tears where it's stretched too far, the worst first, and its pinned points stay whole") {
    render::ClothMesh m = scene::clothSheet(kSheet);
    const std::vector<bool> pinned = scene::clothPins(m, {.pin = scene::Cloth::Pin::TopEdge, .pinDepth = 0.01f});
    CHECK(std::ranges::count(pinned, true) == 9);
    std::vector<vec3> now = m.rest;
    for (vec3& p : now)
        if (p.y < -0.5f) p.y -= 0.5f; // the lower half pulled down: the rows between are five times as far apart
    std::vector<u32> copies;
    CHECK_FALSE(scene::clothStrained(m, m.rest, pinned, 1.0f, 1.5f));
    CHECK_FALSE(scene::tearCloth(m, m.rest, pinned, 1.0f, 1.5f, 4, copies));
    CHECK(scene::clothStrained(m, now, pinned, 1.0f, 1.5f));
    CHECK_FALSE(scene::clothStrained(m, now, pinned, 10.0f, 1.5f)); // a larger object's are longer
    std::vector<bool> held = pinned;
    for (int i = 0; i < 40; ++i) {
        std::vector<u32> more;
        if (!scene::tearCloth(m, now, held, 1.0f, 1.5f, 4, more)) break;
        for (const u32 from : more) now.push_back(vec3(now[from])), held.push_back(held[from]);
        CHECK(now.size() == m.rest.size());
        CHECK(sound(m, 128));
    }
    CHECK(pieces(m) >= 1);
    CHECK(m.rest.size() > 81);
    CHECK(std::ranges::count(held, true) == 9);
}

TEST_CASE("cloth mesh (D-462): damaged and random cuts and pulls never leave it unsound") {
    std::mt19937 random(5);
    std::uniform_real_distribution<float> any(-1.2f, 1.2f);
    for (int round = 0; round < 40; ++round) {
        render::ClothMesh m = scene::clothSheet(kSheet);
        std::vector<vec3> now = m.rest;
        for (vec3& p : now) p += vec3{any(random), any(random), any(random)} * 0.2f;
        std::vector<bool> pinned = scene::clothPins(m, {});
        for (int k = 0; k < 12; ++k) {
            std::vector<u32> copies;
            if (k % 2) scene::cutCloth(m, now, {any(random), any(random), 0.1f}, {any(random), any(random), -0.1f}, copies);
            else scene::tearCloth(m, now, pinned, 1.0f, 1.3f, 5, copies);
            for (const u32 from : copies) {
                REQUIRE(from < now.size());
                now.push_back(vec3(now[from]));
                pinned.push_back(pinned[from]);
            }
            REQUIRE(now.size() == m.rest.size());
            REQUIRE(sound(m, 128));
        }
    }
    render::ClothMesh m = scene::clothSheet(kSheet);
    std::vector<vec3> bad(m.rest.size(), vec3{NAN, NAN, NAN});
    std::vector<u32> copies;
    CHECK_FALSE(scene::tearCloth(m, bad, scene::clothPins(m, {}), 1.0f, 1.5f, 4, copies));
    scene::cutCloth(m, bad, {-1, 0, 0}, {1, 0, 0}, copies);
    CHECK_FALSE(scene::cutCloth(m, std::span(bad).first(3), {-1, 0, 0}, {1, 0, 0}, copies));
}

TEST_CASE("cloth (D-462): what's cut off falls, what's still held stays, and switching it off and on mends it") {
    for (const float tears : {0.0f, 2.0f}) {
        World w2;
        REQUIRE(w2.physics);
        const EntityId c = w2.cloth({0, 5, 0}, {.size = {1, 1}, .columns = 9, .rows = 9, .tearsAt = tears});
        w2.start();
        CHECK_FALSE(w2.physics->cutCloth(w2.scene, c, {-1, 4.45f, 0}, {1, 4.45f, 0})); // not made yet
        w2.run(0.5f);
        CHECK_FALSE(w2.physics->cutCloth(w2.scene, c, {-1, 8, 0}, {1, 8, 0}));
        REQUIRE(w2.physics->cutCloth(w2.scene, c, {-1, 4.45f, 0}, {1, 4.45f, 0}));
        w2.run(1.0f);
        const scene::Cloth& now = w2.of(c);
        REQUIRE(now.mesh);
        REQUIRE(now.points.size() == now.mesh->rest.size());
        CHECK(pieces(*now.mesh) == 2);
        CHECK(w2.row(c, 0).y == doctest::Approx(5.0f).epsilon(0.001));
        CHECK(w2.row(c, 2).y > 4.5f);
        CHECK(w2.row(c, 8).y < 1.5f); // fell
        w2.scene.get<scene::Cloth>(c)->enabled = false;
        w2.run(0.1f);
        w2.scene.get<scene::Cloth>(c)->enabled = true;
        w2.run(1.0f);
        CHECK_FALSE(w2.of(c).mesh);
        CHECK(w2.of(c).points.size() == 81);
        CHECK(w2.row(c, 8).y > 3.8f);
        w2.physics->stop(w2.scene);
        CHECK(w2.of(c).points.empty());
    }
}

TEST_CASE("cloth (D-462): it holds its own weight, a start and a teleport, and tears when something goes through it") {
    World w;
    REQUIRE(w.physics);
    const EntityId c = w.cloth({0, 3, 0}, {.size = {1.2f, 1.2f}, .columns = 12, .rows = 12, .tearsAt = 1.5f});
    w.start();
    w.run(2.0f);
    CHECK_FALSE(w.of(c).mesh); // whole
    for (int i = 0; i < 60; ++i) { // off at a run
        w.scene.transform(c).position.x += 6.0f / 60.0f * std::min(1.0f, static_cast<float>(i) / 10.0f);
        w.step();
    }
    CHECK_FALSE(w.of(c).mesh);
    w.scene.transform(c).position = {40, 3, 0};
    w.run(2.0f);
    CHECK_FALSE(w.of(c).mesh); // it went along
    CHECK(w.row(c, 11).x == doctest::Approx(40.0f).epsilon(0.01));
    const EntityId ball = w.add("Ball", {40, 2.3f, -1.2f}, {.shape = scene::ColliderShape3D::Sphere, .radius = 0.35f}, physics::BodyType::Kinematic);
    w.scene.get<scene::Cloth>(c)->tearsAt = 1.15f; // thinner
    w.run(0.1f);
    w.physics->setVelocity(w.scene, ball, {0, 0, 8});
    w.run(1.5f);
    REQUIRE(w.of(c).mesh);
    CHECK(w.of(c).mesh->rest.size() > 144);
    MESSAGE("torn at " << w.of(c).mesh->rest.size() - 144 << " places");
    for (const vec3 p : w.of(c).points) CHECK(std::isfinite(p.x + p.y + p.z));
}

TEST_CASE("cloth (D-462): a model, or a part of one, hangs from its pinned edge") {
    Folder f;
    World w;
    REQUIRE(w.physics);
    w.settings.assets = &f.database;
    const EntityId whole = w.cloth({0, 5, 0}, {.model = "column.gltf", .pinDepth = 0.05f});
    const EntityId hat = w.cloth({5, 5, 0}, {.model = "column.gltf", .part = "Hat", .pinDepth = 0.01f});
    const EntityId none = w.cloth({9, 5, 0}, {.model = "column.gltf", .part = "Nothing"});
    const EntityId missing = w.cloth({9, 5, 0}, {.model = "gone.gltf"});
    w.start();
    w.run(1.0f);
    REQUIRE(w.of(whole).mesh);
    CHECK(w.of(whole).points.size() == 13 * 8 + 5); // corners at the same place are one point
    REQUIRE(w.of(hat).mesh);
    CHECK(w.of(hat).points.size() == 5);
    float top = -1e9f;
    for (const vec3 p : w.of(hat).points) top = std::max(top, p.y);
    CHECK(top == doctest::Approx(5.8f).epsilon(0.01)); // its tip is pinned, in its own space
    CHECK_FALSE(w.of(none).mesh);
    CHECK(w.of(none).points.empty());
    CHECK_FALSE(w.of(missing).mesh);
}

TEST_CASE("cloth (D-462): a part of an animated character follows its joints where it's pinned, and stays within reach of them") {
    Folder f;
    World w;
    REQUIRE(w.physics);
    w.settings.assets = &f.database;
    const EntityId body = w.scene.create("Body");
    w.scene.transform(body).position = {0, 1, 0};
    w.scene.set(body, scene::MeshRenderer{.model = "column.gltf"});
    w.scene.set(body, scene::Animator3D{.clip = "Slide", .loop = false});
    const EntityId cape = w.scene.create("Cape", body);
    w.scene.set(cape, scene::Cloth{.part = "Column", .pinDepth = 0.05f, .staysWithin = 0.1f});
    w.start();
    w.run(0.5f);
    REQUIRE(w.of(cape).mesh);
    REQUIRE_FALSE(w.of(cape).mesh->skin.empty());
    const auto& mesh = *w.of(cape).mesh;
    const std::vector<bool> pinned = scene::clothPins(mesh, w.of(cape));
    const auto furthest = [&](const std::vector<math::mat4>& joints) {
        const std::vector<vec3> there = scene::clothWorn(mesh, joints);
        float held = 0.0f, free = 0.0f;
        for (usize i = 0; i < there.size(); ++i) {
            const float away = math::length(w.of(cape).points[i] - (there[i] + vec3{0, 1, 0}));
            (pinned[i] ? held : free) = std::max(pinned[i] ? held : free, away);
        }
        return std::pair(held, free);
    };
    CHECK(furthest(mesh.restJoints).first < 1e-3f); // as it was made
    CHECK(furthest(mesh.restJoints).second < 0.15f);
    std::vector<math::mat4> moved = mesh.restJoints; // as the animation would have them: bent over, a little each step
    for (int i = 1; i <= 60; ++i) {
        for (usize j = 1; j < moved.size(); ++j) moved[j] = math::translation({0.01f * static_cast<float>(i), 0, 0}) * mesh.restJoints[j];
        w.scene.get<scene::Animator3D>(body)->joints = moved;
        w.step();
    }
    CHECK(furthest(moved).first < 2e-2f);
    CHECK(furthest(moved).second < 0.15f);
    // Cut off in the middle: the lower part falls, the upper one stays where the joints have it.
    REQUIRE(w.physics->cutCloth(w.scene, cape, {-2, 2.6f, 0}, {4, 2.6f, 0}));
    w.run(1.0f);
    const auto& cut = *w.of(cape).mesh;
    const std::vector<bool> held = scene::clothHeld(cut, scene::clothPins(cut, w.of(cape)));
    const std::vector<vec3> there = scene::clothWorn(cut, moved);
    REQUIRE(std::ranges::count(held, false) > 20);
    for (usize i = 0; i < held.size(); ++i) {
        const float away = math::length(w.of(cape).points[i] - (there[i] + vec3{0, 1, 0}));
        if (held[i]) CHECK(away < 0.15f);
        else CHECK(away > 2.0f);
    }
}

TEST_CASE("cloth (D-462): a sheet held all round stays whole by itself, and a heavy ball goes through it") {
    Folder f;
    World w;
    REQUIRE(w.physics);
    // The sheet, with its rim painted: a model as its maker would have it.
    scene::Cloth c{.size = {1.8f, 1.8f}, .columns = 18, .rows = 18, .pin = scene::Cloth::Pin::Painted, .stiffness = 0.7f, .tearsAt = 1.15f};
    f.sheet("paper.gltf", 1.8f, 18);
    f.database.refresh();
    c.model = "paper.gltf";
    w.settings.assets = &f.database;
    const EntityId paper = w.cloth({0, 3, 0}, c);
    const EntityId ball = w.add("Ball", {0, 3.0f, -3.0f}, {.shape = scene::ColliderShape3D::Sphere, .radius = 0.25f}, physics::BodyType::Dynamic);
    w.scene.get<scene::RigidBody3D>(ball)->mass = 20.0f;
    w.start();
    w.run(3.0f);
    REQUIRE(w.of(paper).mesh);
    CHECK(w.of(paper).points.size() == 18 * 18);
    w.physics->setVelocity(w.scene, ball, {0, 0, 9});
    w.run(1.0f);
    MESSAGE("torn at " << w.of(paper).points.size() - 18 * 18 << " places, the ball at " << w.scene.transform(ball).position.z);
    CHECK(w.of(paper).points.size() > 18 * 18);
    CHECK(w.scene.transform(ball).position.z > 1.0f);
}

TEST_CASE("cloth's cost (D-462)" * doctest::skip()) { // in a Release build: -ns -tc="cloth's cost*"
    for (const int n : {12, 18, 32, 60}) {
        Folder f;
        f.sheet("paper.gltf", 2.0f, n);
        f.database.refresh();
        for (const float tears : {0.0f, 3.0f}) {
            World w;
            w.settings.assets = &f.database;
            const EntityId e = w.cloth({0, 5, 0}, {.model = "paper.gltf", .pin = scene::Cloth::Pin::TopEdge, .tearsAt = tears});
            w.start();
            w.run(0.5f);
            using Clock = std::chrono::steady_clock;
            const auto ms = [](Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); };
            auto from = Clock::now();
            w.run(5.0f);
            const double step = ms(from) / 300;
            from = Clock::now();
            const bool cut = w.physics->cutCloth(w.scene, e, {-2, 4.7f, 0}, {2, 4.5f, 0});
            const std::string line = std::to_string(n * n) + " points" + (tears > 0 ? ", may tear: " : ": ") + std::to_string(step) + " ms a step; " + (cut ? "cut in " : "missed in ") + std::to_string(ms(from)) + " ms";
            MESSAGE(line);
        }
    }
}
