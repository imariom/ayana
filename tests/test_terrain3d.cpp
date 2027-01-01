// Landscapes (TODO 5.16, D-367): their data, brushes and file, their meshes, what stands on them, and what scripts ask.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Planting.h>
#include <ayana/assets/Terrain.h>
#include <ayana/render/TerrainCache.h>
#include <ayana/scene/Physics3D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Terrain3D.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <numeric>
#include <random>
#include <set>

using namespace ayana;
using assets::TerrainArea;
using assets::TerrainBrush;
using assets::TerrainData;
using math::vec2;
using math::vec3;
using Kind = TerrainBrush::Kind;

namespace {

bool wholeLayers(const TerrainData& t) {
    return std::ranges::all_of(t.layers, [](const TerrainData::Weights& w) { return std::accumulate(w.begin(), w.end(), 0) == 255; });
}

struct Project { // a project folder with a ground in it
    std::filesystem::path root = std::filesystem::temp_directory_path() / ("ayana_terrain_test-" + std::to_string(std::random_device{}()));
    assets::AssetDatabase database;
    Project() { std::filesystem::create_directories(root / "Assets"); }
    ~Project() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    void write(const TerrainData& t) {
        const std::string file = assets::writeTerrain(t);
        std::ofstream(root / "Assets" / "Ground.terrain", std::ios::binary).write(file.data(), static_cast<std::streamsize>(file.size()));
        if (database.find("Ground.terrain")) database.refresh();
        else REQUIRE(database.open(root / "Assets"));
    }
};

TerrainData hills(u32 chunks = 2) {
    TerrainData t = TerrainData::flat(chunks, 0.2f);
    assets::makeHills(t, {.seed = 7});
    assets::layersByShape(t, 0.25f);
    return t;
}

} // namespace

TEST_CASE("terrain: a brush changes the ground inside its circle, and only there") {
    TerrainData t = TerrainData::flat(2, 0.5f);
    REQUIRE(t.points() == 129);
    const TerrainData before = t;
    const TerrainArea area = assets::dab(t, {.kind = Kind::Raise, .place = {0.5f, 0.5f}, .radius = 0.1f, .amount = 0.1f});
    CHECK(t.heightAt({0.5f, 0.5f}) == doctest::Approx(0.6f).epsilon(0.001));
    CHECK(t.heightAt({0.55f, 0.5f}) > 0.51f);
    CHECK(t.heightAt({0.55f, 0.5f}) < 0.6f); // softer to its edge
    for (u32 z = 0; z < t.points(); ++z)
        for (u32 x = 0; x < t.points(); ++x) {
            const bool changed = t.heights[t.at(x, z)] != before.heights[t.at(x, z)];
            const bool in = x >= area.x0 && x < area.x1 && z >= area.z0 && z < area.z1;
            if (changed && !in) FAIL("changed outside what it said");
        }
    assets::dab(t, {.kind = Kind::Lower, .place = {0.5f, 0.5f}, .radius = 0.1f, .amount = 0.1f});
    CHECK(t.heightAt({0.5f, 0.5f}) == doctest::Approx(0.5f).epsilon(0.001));
    for (int i = 0; i < 30; ++i) assets::dab(t, {.kind = Kind::Flatten, .place = {0.5f, 0.5f}, .radius = 0.1f, .amount = 0.5f, .goal = 0.9f});
    CHECK(t.heightAt({0.5f, 0.5f}) == doctest::Approx(0.9f).epsilon(0.001));
    // Smoothing: the cliff around it gets gentler.
    const auto steepest = [&] {
        float most = 0.0f;
        for (u32 x = 1; x < t.points(); ++x) most = std::max(most, std::abs(t.height(x, 64) - t.height(x - 1, 64)));
        return most;
    };
    const float cliff = steepest();
    for (int i = 0; i < 20; ++i) assets::dab(t, {.kind = Kind::Smooth, .place = {0.5f, 0.5f}, .radius = 0.2f, .amount = 1.0f});
    CHECK(steepest() < cliff * 0.8f);
    // At the highest and lowest it stops, and past the border or with no size nothing happens.
    for (int i = 0; i < 30; ++i) assets::dab(t, {.kind = Kind::Raise, .place = {0.0f, 0.0f}, .radius = 0.1f, .amount = 0.1f});
    CHECK(t.height(0, 0) == 1.0f);
    CHECK(assets::dab(t, {.place = {2.0f, 2.0f}, .radius = 0.1f}).empty());
    CHECK(assets::dab(t, {.place = {0.5f, 0.5f}, .radius = 0.0f}).empty());
    CHECK(assets::dab(t, {.place = {NAN, 0.5f}, .radius = 0.1f}).empty());
}

TEST_CASE("terrain: painting a layer takes from the others, and gets there") {
    TerrainData t = TerrainData::flat(1, 0.5f);
    CHECK(t.layerAt({0.5f, 0.5f}) == 0);
    for (const u32 layer : {2u, 1u, 3u}) {
        for (int i = 0; i < 200; ++i) assets::dab(t, {.kind = Kind::Paint, .place = {0.5f, 0.5f}, .radius = 0.2f, .amount = 0.05f, .layer = layer});
        CHECK(t.layerAt({0.5f, 0.5f}) == layer);
        CHECK(t.layers[t.at(32, 32)][layer] == 255);
        CHECK(wholeLayers(t));
    }
    CHECK(t.layerAt({0.05f, 0.05f}) == 0);
}

TEST_CASE("terrain: hills are the same for a seed, use the height they're given, and get layers by their shape") {
    const TerrainData a = hills(), b = hills();
    CHECK(a.heights == b.heights);
    CHECK(a.layers == b.layers);
    CHECK(wholeLayers(a));
    TerrainData other = TerrainData::flat(2, 0.0f);
    assets::makeHills(other, {.seed = 8});
    CHECK(other.heights != a.heights);
    const auto [low, high] = std::minmax_element(a.heights.begin(), a.heights.end());
    CHECK(static_cast<float>(*low) / 65535.0f == doctest::Approx(0.1f).epsilon(0.01));
    CHECK(static_cast<float>(*high) / 65535.0f == doctest::Approx(0.7f).epsilon(0.01));
    std::set<u32> seen;
    for (float z = 0.0f; z <= 1.0f; z += 0.02f)
        for (float x = 0.0f; x <= 1.0f; x += 0.02f) seen.insert(a.layerAt({x, z}));
    CHECK(seen.contains(0));
    CHECK(seen.contains(2));
    // From a picture: its left dark and its right light.
    TerrainData p = TerrainData::flat(1, 0.0f);
    const std::vector<float> grey{0.0f, 1.0f, 0.0f, 1.0f};
    assets::heightsFrom(p, grey, 2, 2);
    CHECK(p.height(0, 10) == 0.0f);
    CHECK(p.heightAt({0.5f, 0.3f}) == doctest::Approx(0.5f).epsilon(0.001));
    CHECK(p.height(64, 64) == 1.0f);
}

TEST_CASE("terrain: a file reads back as it was, and a damaged one says so") {
    const TerrainData t = hills();
    const std::string file = assets::writeTerrain(t);
    CHECK(file.size() < t.heights.size() * 6 / 2);
    std::string error;
    const std::optional<TerrainData> back = assets::readTerrain(file, error);
    REQUIRE(back);
    CHECK(back->chunks == t.chunks);
    CHECK(back->heights == t.heights);
    CHECK(back->layers == t.layers);
    CHECK_FALSE(assets::readTerrain("", error));
    CHECK_FALSE(assets::readTerrain("a picture, say, of a cat", error));
    CHECK_FALSE(assets::readTerrain(std::string_view(file).substr(0, file.size() / 2), error));
    CHECK(error == "it's damaged");
    std::string huge = file;
    huge[8] = static_cast<char>(0xFF);
    CHECK_FALSE(assets::readTerrain(huge, error));
    std::mt19937 random(3);
    for (int i = 0; i < 200; ++i) { // whatever is in it, it's read or refused
        std::string bad = file;
        for (int k = 0; k < 4; ++k) bad[12 + random() % (bad.size() - 12)] = static_cast<char>(random());
        (void)assets::readTerrain(bad, error);
    }
}

TEST_CASE("terrain: a chunk's mesh is closed, faces up, and its simpler versions say how far off they are") {
    const TerrainData t = hills();
    const render::TerrainShape shape{.size = {128, 40, 128}, .lowest = -10};
    const render::MeshData m = render::terrainChunk(t, shape, 1, 0);
    REQUIRE(m.levels.size() == 4);
    CHECK(m.vertices.size() == 65 * 65 + 4 * 65);
    // On the ground, and with its neighbor's points where they meet.
    const render::MeshData left = render::terrainChunk(t, shape, 0, 0);
    for (usize z = 0; z < 65; ++z) {
        CHECK(m.vertices[z * 65].position == left.vertices[z * 65 + 64].position);
        CHECK(m.vertices[z * 65].normal == left.vertices[z * 65 + 64].normal);
    }
    const auto check = [&](std::span<const u32> indices, float error) {
        const render::Vertex* v = m.vertices.data();
        float worst = 0.0f;
        std::map<std::pair<u32, u32>, int> edges;
        for (usize i = 0; i < indices.size(); i += 3) {
            const u32 a = indices[i], b = indices[i + 1], c = indices[i + 2];
            for (const auto& [p, q] : {std::pair{a, b}, {b, c}, {c, a}}) ++edges[{p, q}];
            const vec3 across = math::cross(v[b].position - v[a].position, v[c].position - v[a].position);
            const bool skirt = std::max({a, b, c}) >= 65 * 65;
            if (skirt) { // hangs, and faces outward
                const vec3 out = (v[a].position + v[b].position + v[c].position) * (1.0f / 3.0f) - vec3{32, 0, -32};
                CHECK(across.x * out.x + across.z * out.z > 0.0f);
                continue;
            }
            CHECK(across.y > 0.0f);
            const vec3 mid = (v[a].position + v[b].position + v[c].position) * (1.0f / 3.0f);
            worst = std::max(worst, std::abs(mid.y - (shape.lowest + t.heightAt({mid.x / 128 + 0.5f, mid.z / 128 + 0.5f}) * 40)));
        }
        CHECK(worst <= error + 0.01f);
        for (const auto& [e, n] : edges) CHECK(n == 1); // no edge is used twice the same way
    };
    check(std::vector<u32>(m.indices.begin(), m.indices.end()), 0.0f);
    float last = 0.0f;
    for (const assets::ModelLevel& l : m.levels) {
        CHECK(l.error >= last);
        last = l.error;
        check(l.indices, l.error);
    }
    CHECK(m.levels.back().indices.size() < m.indices.size() / 40);
}

TEST_CASE("terrain: things rest where it's drawn, rays hit it there, and it's as high as scripts are told") {
    Project project;
    const TerrainData t = hills();
    project.write(t);
    scene::Scene s;
    const scene::EntityId ground = s.create("Ground");
    s.transform(ground).position = {10, 3, -5};
    s.transform(ground).scale = {1, 1.5f, 1};
    s.set(ground, scene::Terrain3D{.asset = "Ground.terrain", .size = {128, 64}, .height = 30, .depth = 10});
    s.set(ground, scene::Collider3D{.shape = scene::ColliderShape3D::Terrain});
    std::vector<scene::EntityId> balls;
    for (int i = 0; i < 9; ++i) {
        const scene::EntityId b = balls.emplace_back(s.create("Ball " + std::to_string(i)));
        s.transform(b).position = {10.0f + static_cast<float>(i % 3 - 1) * 40.3f, 80, -5.0f + static_cast<float>(i / 3 - 1) * 20.7f};
    }
    std::unique_ptr<scene::Physics3D> physics = scene::createPhysics3D();
    scene::PhysicsSettings3D settings;
    settings.assets = &project.database;
    physics->start(s, settings);
    physics->syncActive(s);
    const scene::Terrain3D& terrain = *s.get<scene::Terrain3D>(ground);
    const math::mat4 world = s.worldMatrix(ground);
    for (const scene::EntityId b : balls) {
        const vec3 from = s.transform(b).position;
        const std::optional<vec3> under = scene::groundAt(world, terrain, t, from);
        REQUIRE(under);
        const auto hit = physics->raycast(from, from - vec3{0, 200, 0}, {});
        REQUIRE(hit);
        CHECK(hit->entity == ground);
        CHECK(hit->point.y == doctest::Approx(under->y).epsilon(0.002));
        // And slanting ones, as the editor's picking has them.
        for (const vec3 way : {vec3{0.3f, -1, 0.1f}, vec3{-0.6f, -0.5f, 0.2f}, vec3{0, -1, 0}}) {
            const vec3 dir = math::normalize(way);
            const auto real = physics->raycast(from, from + dir * 400.0f, {});
            vec3 normal;
            const std::optional<float> mine = scene::hitGround(world, terrain, t, from, dir, &normal);
            CHECK(mine.has_value() == real.has_value());
            if (mine && real) {
                CHECK(math::length(from + dir * *mine - real->point) < 0.05f);
                CHECK(normal.y > 0.0f);
            }
        }
    }
    CHECK_FALSE(scene::hitGround(world, terrain, t, {10, 80, -5}, {0, 1, 0}, nullptr));
    CHECK_FALSE(scene::groundAt(world, terrain, t, {200, 0, 0}));

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    lua.setAssets(&project.database);
    const float y = scene::groundAt(world, terrain, t, {20, 0, -8})->y;
    CHECK(std::stof(lua.execute("scene.find('Ground'):terrain_point(vec(20, 0, -8)).y").text) == doctest::Approx(y).epsilon(0.001));
    CHECK(lua.execute("scene.find('Ground'):terrain_point(vec(500, 0, 0)) == nil").text == "true");
    const std::string layer = lua.execute("scene.find('Ground'):terrain_layer(vec(20, 0, -8))").text;
    CHECK((layer == "Grass" || layer == "Rock" || layer == "Snow" || layer == "Sand"));
    CHECK(lua.execute("scene.find('Ground'):terrain_layer(vec(500, 0, 0)) == ''").text == "true");
    CHECK_FALSE(lua.execute("scene.find('Ball 0'):terrain_point(vec(0, 0, 0))").ok);
}

TEST_CASE("terrain: a ball rolls into a pit, and a Dynamic or missing ground is refused") {
    Project project;
    TerrainData t = TerrainData::flat(1, 0.5f);
    assets::dab(t, {.kind = Kind::Lower, .place = {0.5f, 0.5f}, .radius = 0.3f, .soft = 1.0f, .amount = 0.4f});
    project.write(t);
    scene::Scene s;
    const scene::EntityId ground = s.create("Ground"), ball = s.create("Ball");
    s.set(ground, scene::Terrain3D{.asset = "Ground.terrain", .size = {20, 20}, .height = 5, .depth = 5});
    s.set(ground, scene::Collider3D{.shape = scene::ColliderShape3D::Terrain});
    s.transform(ball).position = {3, 2, 0};
    s.set(ball, scene::Collider3D{.shape = scene::ColliderShape3D::Sphere, .radius = 0.3f});
    s.set(ball, scene::RigidBody3D{.angularDamping = 1.0f});
    std::unique_ptr<scene::Physics3D> physics = scene::createPhysics3D();
    scene::PhysicsSettings3D settings;
    settings.assets = &project.database;
    settings.interpolate = false;
    physics->start(s, settings);
    for (int i = 0; i < 60 * 8; ++i) {
        physics->syncActive(s);
        physics->step(s, 1.0f / 60.0f);
    }
    const vec3 at = s.transform(ball).position;
    CHECK(std::abs(at.x) < 1.0f);
    CHECK(at.y == doctest::Approx(-4.0f + 0.3f).epsilon(0.05));
    // Walkers get it as triangles (navigation).
    CHECK(physics->standingTriangles(s).size() == 64 * 64 * 2 * 3);
    s.get<scene::Terrain3D>(ground)->asset = "Gone.terrain";
    physics->syncActive(s);
    CHECK_FALSE(physics->raycast({5, 20, 5}, {5, -20, 5}, {}));
}

TEST_CASE("foliage: plants grow on their layer, where they're painted, and not on cliffs") {
    using assets::Plant;
    using assets::PlantRule;
    TerrainData t = TerrainData::flat(2, 0.5f);
    assets::dab(t, {.kind = Kind::Paint, .place = {0.0f, 0.5f}, .radius = 0.5f, .soft = 0.0f, .amount = 1.0f, .layer = 1}); // a half disc of the second layer on the left
    const vec3 size{100, 20, 100};
    const auto grow = [&](const TerrainData& on, std::vector<PlantRule> rules, u32 seed = 1) {
        std::vector<Plant> all;
        for (u32 z = 0; z < on.chunks; ++z)
            for (u32 x = 0; x < on.chunks; ++x) {
                const std::vector<Plant> some = assets::growPlants(on, size, -10.0f, rules, seed, x, z);
                for (const Plant& p : some) { // in its own chunk, on the ground
                    CHECK_UNARY(p.at.x >= (static_cast<float>(x) / static_cast<float>(on.chunks) - 0.5f) * size.x - 1e-3f && p.at.x <= (static_cast<float>(x + 1) / static_cast<float>(on.chunks) - 0.5f) * size.x + 1e-3f);
                    CHECK_UNARY(std::abs(p.at.y - (-10.0f + on.heightAt({p.at.x / size.x + 0.5f, p.at.z / size.z + 0.5f}) * size.y)) < 1e-3f);
                }
                all.insert(all.end(), some.begin(), some.end());
            }
        return all;
    };
    const auto left = [](const Plant& p) { return length(vec2{p.at.x + 50.0f, p.at.z}) < 49.0f; };
    const auto right = [](const Plant& p) { return length(vec2{p.at.x + 50.0f, p.at.z}) > 51.0f; };
    const PlantRule grass{.layer = 0, .density = 2.0f}, moss{.layer = 1, .density = 1.0f}, painted{.layer = -1, .density = 2.0f};
    const std::vector<Plant> plants = grow(t, {grass, moss});
    const double half = 3.14159 * 2500.0 / 2.0;
    CHECK(std::ranges::count_if(plants, [&](const Plant& p) { return (p.kind & 0xFF) == 0; }) == doctest::Approx((10000.0 - half) * 2.0).epsilon(0.04));
    CHECK(std::ranges::count_if(plants, [&](const Plant& p) { return (p.kind & 0xFF) == 1; }) == doctest::Approx(half).epsilon(0.05));
    CHECK(std::ranges::none_of(plants, [&](const Plant& p) { return (p.kind & 0xFF) == 0 ? left(p) : right(p); }));
    CHECK(std::ranges::all_of(plants, [](const Plant& p) { return p.size >= 0.8f && p.size <= 1.2f; }));
    // The same each time; another seed puts them elsewhere.
    CHECK(grow(t, {grass, moss}) == plants);
    CHECK_FALSE(grow(t, {grass, moss}, 2) == plants);
    CHECK(grow(t, {painted}).empty());

    // The brush: more in one place, none in another, of the kind it's for.
    TerrainData brushed = t;
    const auto dabs = [&](Kind kind, vec2 at, u32 layer) {
        for (int i = 0; i < 40; ++i) assets::dab(brushed, {.kind = kind, .place = at, .radius = 0.1f, .soft = 0.1f, .amount = 0.3f, .layer = layer});
    };
    dabs(Kind::Plant, {0.8f, 0.2f}, 1);
    dabs(Kind::Clear, {0.8f, 0.2f}, 0);
    const std::vector<Plant> now = grow(brushed, {grass, moss});
    const auto near = [&](const std::vector<Plant>& of, u32 kind) { return std::ranges::count_if(of, [&](const Plant& p) { return (p.kind & 0xFF) == kind && length(vec2{p.at.x - 30.0f, p.at.z + 30.0f}) < 8.0f; }); };
    CHECK(near(plants, 0) > 300);
    CHECK(near(now, 0) == 0);
    CHECK(near(plants, 1) == 0);
    CHECK(near(now, 1) > 150);
    // Everywhere else they stand as they did.
    const auto away = [](std::vector<Plant> of) { std::erase_if(of, [](const Plant& p) { return length(vec2{p.at.x - 30.0f, p.at.z + 30.0f}) < 12.0f; }); return of; };
    CHECK(away(now) == away(plants));
    // It's kept in the file, and with other points.
    std::string error;
    const std::optional<TerrainData> back = assets::readTerrain(assets::writeTerrain(brushed), error);
    REQUIRE(back);
    CHECK(back->plants == brushed.plants);
    CHECK(assets::readTerrain(assets::writeTerrain(t), error)->plants.empty());
    CHECK(near(grow(assets::resized(brushed, 4), {grass, moss}), 0) == 0);

    // A cliff through the middle: none on it.
    TerrainData cliff = TerrainData::flat(1, 0.0f);
    for (u32 z = 0; z < cliff.points(); ++z)
        for (u32 x = 0; x < cliff.points(); ++x) cliff.heights[cliff.at(x, z)] = static_cast<u16>(std::clamp((static_cast<float>(x) - 24.0f) / 16.0f, 0.0f, 1.0f) * 65535.0f);
    const std::vector<Plant> around = grow(cliff, {{.layer = 0, .density = 2.0f, .steepest = 30.0f}});
    CHECK(around.size() > 10000);
    CHECK(std::ranges::none_of(around, [](const Plant& p) { return p.at.x > -11.0f && p.at.x < 11.0f; }));
    // Rules nobody should write.
    CHECK(grow(t, {{.layer = 0, .density = -1.0f}}).empty());
    CHECK(grow(t, {{.layer = 0, .density = std::numeric_limits<float>::infinity()}}).empty());
    CHECK(assets::growPlants(t, {0, 1, 1}, 0.0f, std::vector<PlantRule>{grass}, 1, 0, 0).empty());
}

TEST_CASE("terrain: what it costs" * doctest::skip()) {
    const auto ms = [](auto&& f) {
        const auto start = std::chrono::steady_clock::now();
        f();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };
    TerrainData t = TerrainData::flat(16, 0.2f);
    MESSAGE("hills, 1025 points a side: " << ms([&] { assets::makeHills(t, {}); }) << " ms, layers " << ms([&] { assets::layersByShape(t, 0.1f); }) << " ms");
    std::string file, error;
    MESSAGE("write: " << ms([&] { file = assets::writeTerrain(t); }) << " ms, " << file.size() / 1024 << " KB; read " << ms([&] { (void)assets::readTerrain(file, error); }) << " ms");
    MESSAGE("a chunk's mesh: " << ms([&] { for (u32 i = 0; i < 16; ++i) (void)render::terrainChunk(t, {}, i, 3); }) / 16 << " ms");
    MESSAGE("a dab of 40 points: " << ms([&] { for (int i = 0; i < 100; ++i) assets::dab(t, {.place = {0.5f, 0.5f}, .radius = 0.04f}); }) / 100 << " ms");
}

namespace {
TerrainData hillWithCave() { // a slope that rises along x, and a tunnel into it at half its height
    TerrainData t = TerrainData::flat(2, 0.0f);
    for (u32 z = 0; z < t.points(); ++z)
        for (u32 x = 0; x < t.points(); ++x) t.heights[t.at(x, z)] = static_cast<u16>(8000 + x * 350 + (z * 37 % 11) * 60);
    for (int i = 0; i < 14; ++i) assets::dig(t, {.place = {0.35f + static_cast<float>(i) * 0.02f, 0.36f, 0.5f}, .radius = 4.0f}, 0.5f);
    return t;
}
} // namespace

TEST_CASE("terrain: a cave fits the ground around it, and is closed (D-468)") {
    const TerrainData t = hillWithCave();
    REQUIRE(!t.caves.empty());
    const math::vec3 size{128, 64, 128};
    usize cut = 0, walls = 0, hills = 0, mouth = 0;
    float highest = -100;
    std::map<std::array<float, 6>, int> edges; // each has a triangle on both sides, but for those where the plain ground goes on
    double volume = 0.0, flat = 0.0; // how much is under the surface, with the cave and without
    const auto add = [](double& to, math::vec3 a, math::vec3 b, math::vec3 c) { to += static_cast<double>(math::dot(a, math::cross(b, c))) / 6.0; };
    for (u32 cz = 0; cz < 2; ++cz)
        for (u32 cx = 0; cx < 2; ++cx) {
            const auto squares = assets::squaresOf(t, cx, cz);
            const assets::CaveMesh m = assets::caveMesh(t, size, -10.0f, cx, cz);
            for (const assets::TerrainSquare s : squares) cut += s == assets::TerrainSquare::Cut;
            for (usize i = 0; i + 2 < m.indices.size(); i += 3) {
                const auto &a = m.corners[m.indices[i]], &b = m.corners[m.indices[i + 1]], &c = m.corners[m.indices[i + 2]];
                add(volume, a.position, b.position, c.position);
                for (const auto& [from, to] : {std::pair(&a, &b), std::pair(&b, &c), std::pair(&c, &a)}) {
                    ++edges[{from->position.x, from->position.y, from->position.z, to->position.x, to->position.y, to->position.z}];
                    --edges[{to->position.x, to->position.y, to->position.z, from->position.x, from->position.y, from->position.z}];
                }
                walls += a.uv.x >= 2.0f;
                for (const auto* v : {&a, &b, &c}) { // the hills as they are, and nothing above them; at the mouth the two meet
                    const float over = v->position.y + 10.0f - t.heightAt({v->position.x / size.x + 0.5f, v->position.z / size.z + 0.5f}) * size.y;
                    highest = std::max(highest, over);
                    if (v->uv.x < 2.0f) ++hills, mouth += over < -1e-3f;
                }
            }
            for (u32 z = 0; z < TerrainData::kChunk; ++z)
                for (u32 x = 0; x < TerrainData::kChunk; ++x) {
                    const auto p = [&](u32 i, u32 j) { const u32 px = cx * 64 + x + i, pz = cz * 64 + z + j; return math::vec3{(static_cast<float>(px) / 128.0f - 0.5f) * size.x, -10.0f + t.height(px, pz) * size.y, (static_cast<float>(pz) / 128.0f - 0.5f) * size.z}; };
                    const auto both = [&](auto f) { f(p(0, 0), p(0, 1), p(1, 1)), f(p(0, 0), p(1, 1), p(1, 0)); };
                    both([&](math::vec3 a, math::vec3 b, math::vec3 c) { add(flat, a, b, c); });
                    if (squares.empty() || squares[z * 64 + x] == assets::TerrainSquare::Ground) both([&](math::vec3 a, math::vec3 b, math::vec3 c) { add(volume, a, b, c); });
                }
        }
    usize loose = 0;
    for (const auto& [e, n] : edges) {
        if (n == 0) continue;
        const auto whole = [](float a, float b) { return a == b && std::abs(a - std::round(a)) < 1e-4f; }; // squares are 1 wide
        const auto on = [&](float x, float y, float z) { return std::abs(y + 10.0f - t.heightAt({x / size.x + 0.5f, z / size.z + 0.5f}) * size.y) < 1e-3f; };
        if ((whole(e[0], e[3]) || whole(e[2], e[5])) && on(e[0], e[1], e[2]) && on(e[3], e[4], e[5])) continue;
        if (++loose < 12) MESSAGE(n << " at " << e[0] << " " << e[1] << " " << e[2] << " to " << e[3] << " " << e[4] << " " << e[5]);
    }
    CHECK(loose == 0);
    CHECK(cut > 20);
    CHECK(walls > 500);
    CHECK(highest < 1e-3f);
    CHECK(hills > 100);
    CHECK(mouth == 0);
    const double dug = flat - volume;
    CHECK(dug > 600.0); // a tunnel 8 wide, most of it in the hill
    CHECK(dug < 2000.0);
}

TEST_CASE("terrain: caves, holes and eight layers are kept in its file, and older files read as they were (D-468)") {
    TerrainData t = TerrainData::flat(1, 0.5f);
    std::string error;
    CHECK(assets::writeTerrain(t).substr(0, 7) == "AYTERR1"); // one that older ones can read
    TerrainData all = hillWithCave();
    assets::dab(all, {.kind = assets::TerrainBrush::Kind::Hole, .place = {0.8f, 0.2f}, .radius = 0.03f});
    assets::dab(all, {.kind = assets::TerrainBrush::Kind::Paint, .place = {0.2f, 0.2f}, .radius = 0.1f, .amount = 1.0f, .layer = 6});
    assets::dab(all, {.kind = assets::TerrainBrush::Kind::Plant, .place = {0.2f, 0.2f}, .radius = 0.1f, .amount = 1.0f, .layer = 1});
    const std::string file = assets::writeTerrain(all);
    CHECK(file.substr(0, 7) == "AYTERR2");
    const auto back = assets::readTerrain(file, error);
    REQUIRE(back);
    CHECK(back->heights == all.heights);
    CHECK(back->layers == all.layers);
    CHECK(back->plants == all.plants);
    CHECK(back->holes == all.holes);
    CHECK(back->caves == all.caves);
    CHECK(back->layerAt({0.2f, 0.2f}) == 6);
    for (usize cutAt : {usize{10}, usize{18}, usize{60}, file.size() - 30}) CHECK(!assets::readTerrain(std::string_view(file).substr(0, cutAt), error));
    std::string wrong = file;
    wrong[17] = '\x7f'; // says it's much larger
    CHECK(!assets::readTerrain(wrong, error));
    // Closed and filled again, it's an old one.
    assets::dab(all, {.kind = assets::TerrainBrush::Kind::Close, .place = {0.8f, 0.2f}, .radius = 0.1f});
    CHECK(all.holes.empty());
    for (int i = 0; i < 24; ++i) assets::dig(all, {.place = {0.3f + static_cast<float>(i) * 0.02f, 0.36f, 0.5f}, .radius = 12.0f, .fill = true}, 0.5f);
    CHECK(all.caves.empty());
    // More points: the same cave.
    const TerrainData finer = assets::resized(hillWithCave(), 4);
    CHECK(!finer.solidAt({0.5f, 0.5f}, 0.36f));
    CHECK(finer.solidAt({0.5f, 0.5f}, 0.2f));
    CHECK(finer.solidAt({0.5f, 0.7f}, 0.3f));
}

TEST_CASE("terrain: one can walk into a cave, and fall through a hole (D-468)") {
    Project project;
    TerrainData t = hillWithCave();
    assets::dab(t, {.kind = Kind::Hole, .place = {0.8f, 0.2f}, .radius = 0.04f});
    project.write(t);
    scene::Scene s;
    const scene::EntityId ground = s.create("Ground"), walker = s.create("Walker"), ball = s.create("Ball");
    s.set(ground, scene::Terrain3D{.asset = "Ground.terrain", .size = {128, 128}, .height = 54, .depth = 10});
    s.set(ground, scene::Collider3D{.shape = scene::ColliderShape3D::Terrain});
    s.transform(ball).position = {0.3f * 128, 40, -0.3f * 128};
    s.set(ball, scene::Collider3D{.shape = scene::ColliderShape3D::Sphere, .radius = 0.3f});
    s.set(ball, scene::RigidBody3D{});
    std::unique_ptr<scene::Physics3D> physics = scene::createPhysics3D();
    scene::PhysicsSettings3D settings;
    settings.assets = &project.database;
    settings.interpolate = false;
    physics->start(s, settings);
    physics->syncActive(s);
    const scene::Terrain3D& terrain = *s.get<scene::Terrain3D>(ground);
    const math::mat4 world = s.worldMatrix(ground);
    // Straight down all over it: the same ground for physics, the editor and scripts.
    int open = 0;
    for (float x = -60.3f; x < 60.0f; x += 1.7f)
        for (float z = -60.1f; z < 60.0f; z += 3.1f) {
            const vec3 from{x, 90, z};
            const auto hit = physics->raycast(from, from - vec3{0, 200, 0}, {.ignore = ball});
            const auto mine = scene::hitGround(world, terrain, t, from, {0, -1, 0}, nullptr);
            CHECK(mine.has_value() == hit.has_value());
            if (!hit) ++open;
            else if (mine) CHECK(std::abs(from.y - *mine - hit->point.y) < 0.05f);
        }
    CHECK(open > 3); // the hole
    // Into the cave: free from its mouth to its end, with a floor and a roof.
    const float y = 0.36f * 64 - 10;
    CHECK_FALSE(physics->raycast({-20, y, 0}, {10, y, 0}, {}));
    const auto end = physics->raycast({0, y, 0}, {60, y, 0}, {}), roof = physics->raycast({8, y, 0}, {8, y + 20, 0}, {}), floor = physics->raycast({8, y, 0}, {8, y - 20, 0}, {});
    REQUIRE(end);
    REQUIRE(roof);
    REQUIRE(floor);
    CHECK(end->point.x < 20.0f);
    CHECK(roof->normal.y < 0.0f);
    CHECK(floor->normal.y > 0.0f);
    CHECK(floor->point.y == doctest::Approx(y - 4).epsilon(0.3));
    const auto said = scene::groundAt(world, terrain, t, {8, y, 0});
    REQUIRE(said);
    CHECK(std::abs(said->y - floor->point.y) < 0.3f);
    CHECK(scene::groundAt(world, terrain, t, {8, 90, 0})->y == doctest::Approx(-10 + t.heightAt({8.0f / 128 + 0.5f, 0.5f}) * 64)); // from above, the hill
    CHECK_FALSE(scene::groundAt(world, terrain, t, {0.3f * 128, 40, -0.3f * 128}));
    // Walkers find it too.
    usize inside = 0;
    const std::vector<vec3> standing = physics->standingTriangles(s);
    for (const vec3& p : standing) inside += std::abs(p.x - 8) < 3 && std::abs(p.z) < 3 && std::abs(p.y - floor->point.y) < 2;
    CHECK(inside > 10);
    (void)walker;
    for (int i = 0; i < 240; ++i) {
        physics->syncActive(s);
        physics->step(s, 1.0f / 60.0f);
    }
    CHECK(s.transform(ball).position.y < -20.0f);

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    lua.setAssets(&project.database);
    CHECK(lua.execute(std::format("scene.find('Ground'):terrain_layer(vec(8, {}, 0))", floor->point.y)).text == "Rock");
    CHECK(lua.execute("scene.find('Ground'):terrain_layer(vec(8, 60, 0))").text == "Grass");
}
