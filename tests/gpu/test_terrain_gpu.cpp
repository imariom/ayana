// Landscapes drawn (TODO 5.16, D-367), on every backend: painted layers in their colors, shapes that shade, brushes that show at once.
#include "Room.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/render/TerrainCache.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Terrain3D.h>
#include <ayana/scripting/ShaderCompiler.h>
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <random>

using namespace ayana;
using assets::TerrainData;
using math::vec3;
using test::Picture;
using test::Room;

namespace {

struct Land {
    std::filesystem::path root = std::filesystem::temp_directory_path() / ("ayana_terrain_gpu-" + std::to_string(std::random_device{}()));
    Room r;
    assets::AssetDatabase database;
    render::MaterialCache materials;
    scene::Scene scene;
    scene::EntityId ground{};
    bool ok = false;

    explicit Land(const TerrainData& t) {
        std::filesystem::create_directories(root / "Assets");
        write(t);
        ok = r.ok && database.open(root / "Assets") && scripting::useShaderCompiler();
        if (!ok) return;
        database.setCacheFolder(root / "Imported");
        materials.init(*r.device, database);
        ground = scene.create("Ground");
        scene.set(ground, scene::Terrain3D{.asset = "Ground.terrain", .size = {40, 40}, .height = 10, .depth = 10, .blend = 0.0f, .variation = 0.0f});
        terrain().layers = {{.name = "Red", .color = {1, 0, 0}}, {.name = "Green", .color = {0, 1, 0}}, {.name = "Blue", .color = {0, 0, 1}}, {.name = "White"}};
        const scene::EntityId sun = scene.create("Sun");
        scene.set(sun, scene::Light{.kind = scene::Light::Kind::Directional, .intensity = 1.0f});
        scene.transform(sun).rotation = math::quat::fromAxisAngle({1, 0, 0}, math::radians(-90.0f)); // straight down
        r.camera.position = {0, 60, 0.01f};
        r.camera.lookAt({0, 0, 0});
        r.camera.fovY = 2.0f * std::atan(20.0f / 60.0f); // all of it fills the view, at the middle's height
    }
    ~Land() {
        if (r.device) r.device->waitIdle();
        materials.shutdown();
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    Land(const Land&) = delete;
    Land& operator=(const Land&) = delete;
    void write(const TerrainData& t) {
        const std::string file = assets::writeTerrain(t);
        std::ofstream(root / "Assets" / "Ground.terrain", std::ios::binary).write(file.data(), static_cast<std::streamsize>(file.size()));
    }
    scene::Terrain3D& terrain() { return *scene.get<scene::Terrain3D>(ground); }
    Picture look() {
        scene.buildRenderWorld(r.world, nullptr, nullptr, nullptr, nullptr, &materials);
        r.world.drawGrid = r.world.drawSky = false;
        r.world.clearColor = {0, 0, 0};
        return r.run(2);
    }
};

char most(vec3 c) {
    if (std::max({c.x, c.y, c.z}) < 30) return '-';
    if (std::min({c.x, c.y, c.z}) > 100) return 'w';
    return c.x > c.y && c.x > c.z ? 'r' : c.y > c.z ? 'g' : 'b';
}

} // namespace

TEST_CASE("terrain: each layer is where it was painted, and a brush shows at once") {
    TerrainData t = TerrainData::flat(2, 0.5f);
    using enum assets::TerrainBrush::Kind;
    const auto paint = [](TerrainData& to, math::vec2 at, u32 layer) { return assets::dab(to, {.kind = Paint, .place = at, .radius = 0.12f, .soft = 0.1f, .amount = 1.0f, .layer = layer}); };
    paint(t, {0.25f, 0.25f}, 1), paint(t, {0.75f, 0.25f}, 2), paint(t, {0.25f, 0.75f}, 3);
    Land land(t);
    REQUIRE(land.ok);
    Picture p = land.look();
    CHECK(most(p.at(0.5f, 0.5f)) == 'r');
    CHECK(most(p.at(0.25f, 0.25f)) == 'g');
    CHECK(most(p.at(0.75f, 0.25f)) == 'b');
    CHECK(most(p.at(0.25f, 0.75f)) == 'w');
    CHECK(most(p.at(0.75f, 0.75f)) == 'r');

    render::TerrainCache& cache = *land.materials.terrains;
    const std::shared_ptr<TerrainData> live = cache.data("Ground.terrain");
    REQUIRE(live);
    cache.changed("Ground.terrain", paint(*live, {0.75f, 0.75f}, 1), false, true);
    p = land.look();
    CHECK(most(p.at(0.75f, 0.75f)) == 'g');
    // A hill: its sides are darker under a sun straight above, and only the chunks it's in were made again.
    const float flat = p.at(0.5f, 0.42f).x;
    const auto revisions = [&] {
        std::vector<u32> out;
        const render::CachedTerrain* c = cache.get(land.ground.bits(), "Ground.terrain", scene::terrainShape(land.terrain()), scene::terrainLook(land.terrain()));
        for (const auto& k : c->chunks) out.push_back(k.revision);
        return out;
    };
    const std::vector<u32> before = revisions();
    cache.changed("Ground.terrain", assets::dab(*live, {.kind = Raise, .place = {0.2f, 0.5f}, .radius = 0.15f, .soft = 1.0f, .amount = 0.4f}), true, false);
    const std::vector<u32> after = revisions();
    CHECK(after[0] != before[0]);
    CHECK(after[2] != before[2]);
    CHECK(after[1] == before[1]);
    CHECK(after[3] == before[3]);
    p = land.look();
    float dark = 255.0f;
    for (float x = 0.02f; x < 0.4f; x += 0.01f) dark = std::min(dark, p.at(x, 0.5f).x);
    CHECK(dark < flat * 0.85f);
    // The same file written with something else: read again, and shown.
    TerrainData all = TerrainData::flat(2, 0.5f);
    assets::dab(all, {.kind = Paint, .place = {0.5f, 0.5f}, .radius = 2.0f, .soft = 0.0f, .amount = 1.0f, .layer = 2});
    land.write(all);
    land.materials.onAssetsChanged(land.database.refresh());
    p = land.look();
    CHECK(most(p.at(0.25f, 0.25f)) == 'b');
    CHECK(most(p.at(0.8f, 0.6f)) == 'b');
}

TEST_CASE("terrain: no gap shows between chunks of different detail, near or far") {
    TerrainData t = TerrainData::flat(4, 0.2f);
    assets::makeHills(t, {.seed = 3, .height = 0.7f, .rough = 0.9f});
    Land land(t);
    REQUIRE(land.ok);
    land.terrain().size = {400, 400};
    land.terrain().height = 60;
    land.terrain().layers.assign(4, scene::TerrainLayer{.color = {0.5f, 0.5f, 0.5f}});
    // From above and slanting: everything in view is ground, so nothing of the red behind it may show.
    for (const vec3 eye : {vec3{0, 150, 120}, vec3{-60, 90, 40}, vec3{0, 400, 1}}) {
        land.r.camera.position = eye;
        land.r.camera.lookAt({0, 0, 0});
        land.r.camera.fovY = math::radians(30.0f);
        land.scene.buildRenderWorld(land.r.world, nullptr, nullptr, nullptr, nullptr, &land.materials);
        land.r.world.drawGrid = land.r.world.drawSky = false;
        land.r.world.clearColor = {1, 0, 0};
        const Picture p = land.r.run(2, 256, 256);
        usize holes = 0;
        for (const auto& c : p.p) holes += c[2] > c[1] + 40;
        CHECK(holes == 0);
    }
}

TEST_CASE("terrain: what it costs to draw" * doctest::skip()) {
    TerrainData t = TerrainData::flat(16, 0.2f);
    assets::makeHills(t, {});
    assets::layersByShape(t, 0.1f);
    Land land(t);
    REQUIRE(land.ok);
    land.terrain().size = {1000, 1000};
    land.terrain().height = 150;
    land.r.camera.position = {0, 60, 300};
    land.r.camera.lookAt({0, 20, 0});
    land.r.camera.fovY = math::radians(60.0f);
    land.look();
    double cost = 0.0, without = 0.0;
    land.r.run(40, 1920, 1080, &cost);
    const std::string parts = land.r.parts;
    land.r.world.draws.clear();
    land.r.run(40, 1920, 1080, &without);
    MESSAGE("1025 points a side at 1920 x 1080: " << cost << " ms, " << without << " ms without it:" << parts);
}
