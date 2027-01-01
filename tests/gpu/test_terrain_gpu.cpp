// Landscapes drawn (TODO 5.16, D-367), on every backend: painted layers in their colors, shapes that shade, brushes that show at once.
#include "Room.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/render/TerrainCache.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Terrain3D.h>
#include <ayana/scripting/ShaderCompiler.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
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
    scene::EntityId ground{}, sun{};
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
        sun = scene.create("Sun");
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
    cache.changed("Ground.terrain", paint(*live, {0.75f, 0.75f}, 1), render::TerrainCache::What::Layers);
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
    cache.changed("Ground.terrain", assets::dab(*live, {.kind = Raise, .place = {0.2f, 0.5f}, .radius = 0.15f, .soft = 1.0f, .amount = 0.4f}), render::TerrainCache::What::Heights);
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

TEST_CASE("terrain: eight layers are each drawn, and four still are beside them (D-468)") {
    TerrainData t = TerrainData::flat(2, 0.5f);
    using enum assets::TerrainBrush::Kind;
    Land land(t);
    REQUIRE(land.ok);
    land.terrain().layers = {{.name = "A", .color = {1, 0, 0}}, {.name = "B", .color = {0, 1, 0}}, {.name = "C", .color = {0, 0, 1}}, {.name = "D", .color = {1, 1, 1}},
                             {.name = "E", .color = {0, 1, 0}}, {.name = "F", .color = {0, 0, 1}}, {.name = "G", .color = {1, 1, 1}}, {.name = "H", .color = {1, 0, 0}}};
    CHECK(most(land.look().at(0.5f, 0.5f)) == 'r');
    render::TerrainCache& cache = *land.materials.terrains;
    const std::shared_ptr<TerrainData> live = cache.data("Ground.terrain");
    REQUIRE(live);
    for (u32 i = 0; i < 8; ++i)
        cache.changed("Ground.terrain", assets::dab(*live, {.kind = Paint, .place = {0.125f + 0.25f * static_cast<float>(i % 4), i < 4 ? 0.25f : 0.75f}, .radius = 0.1f, .soft = 0.0f, .amount = 1.0f, .layer = i}), render::TerrainCache::What::Layers);
    const Picture p = land.look();
    std::string seen;
    for (u32 i = 0; i < 8; ++i) seen += most(p.at(0.125f + 0.25f * static_cast<float>(i % 4), i < 4 ? 0.25f : 0.75f));
    CHECK(seen == "rgbwgbwr");
    CHECK(most(p.at(0.5f, 0.5f)) == 'r'); // between them
    CHECK(most(p.at(0.02f, 0.02f)) == 'r'); // the two halves of their picture don't run into each other
    CHECK(most(p.at(0.5f, 0.98f)) == 'r');
}

TEST_CASE("terrain: a cave has walls, and no gap shows where it meets the hills (D-468)") {
    TerrainData t = TerrainData::flat(2, 0.3f);
    for (u32 z = 0; z < t.points(); ++z)
        for (u32 x = 0; x < t.points(); ++x) t.heights[t.at(x, z)] = static_cast<u16>(33000 + x * 160 + (x * 53 + z * 37) % 17 * 50);
    for (int i = 0; i < 34; ++i) assets::dig(t, {.place = {0.06f + static_cast<float>(i) * 0.02f, 0.49f, 0.5f}, .radius = 6.0f, .rough = 0.4f}, 0.5f);
    REQUIRE(!t.caves.empty());
    Land land(t);
    REQUIRE(land.ok);
    land.terrain().layers = {{.name = "Grass", .color = {0, 1, 0}}, {.name = "Rock", .color = {0, 0, 1}}};
    usize walls = 0;
    const auto look = [&](vec3 eye, vec3 at, float wide) {
        land.r.camera.position = eye;
        land.r.camera.lookAt(at);
        land.r.camera.fovY = math::radians(wide);
        land.scene.buildRenderWorld(land.r.world, nullptr, nullptr, nullptr, nullptr, &land.materials);
        land.r.world.drawGrid = land.r.world.drawSky = false;
        land.r.world.clearColor = {1, 0, 0};
        const Picture p = land.r.run(2, 256, 256);
        if (const char* to = std::getenv("AYANA_ROOM_DUMP")) {
            static int n = 0;
            std::ofstream f(std::format("{}/cave{}.ppm", to, n++), std::ios::binary);
            f << "P6 256 256 255\n";
            for (const auto& c : p.p) f << c[2] << c[1] << c[0];
        }
        usize gaps = 0;
        for (const auto& c : p.p) gaps += c[2] > 60 && c[2] > c[1] + 30 && c[2] > c[0] + 30, walls += c[0] > c[1] * 2 + 8;
        return gaps;
    };
    CHECK(look({0, 30, 0.01f}, {0, 0, 0}, 50.0f) == 0);   // from above
    CHECK(look({-19, 9, 0}, {-12, 0, 0}, 30.0f) == 0);     // towards its mouth
    CHECK(look({-14, 20, 10}, {-12, 0, 0}, 30.0f) == 0);   // over its edge
    CHECK(walls > 500);
    walls = 0;
    CHECK(look({0, -0.2f, 0}, {5, -0.2f, 0}, 60.0f) == 0); // inside, towards its end
    CHECK(look({0, -0.2f, 0}, {0, 2, 0.5f}, 90.0f) == 0);  // and its roof
    land.terrain().caveWalls = "Grass";
    walls = 0;
    look({-19, 9, 0}, {-12, 0, 0}, 30.0f);
    CHECK(walls == 0);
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

TEST_CASE("terrain: what caves and eight layers cost" * doctest::skip()) {
    for (const bool caves : {false, true}) {
        TerrainData t = TerrainData::flat(4, 0.2f);
        assets::makeHills(t, {});
        assets::layersByShape(t, 0.3f);
        const auto now = [] { return std::chrono::steady_clock::now(); };
        const auto ms = [&](auto from) { return std::chrono::duration<double, std::milli>(now() - from).count(); };
        if (caves) {
            for (int i = 0; i < 60; ++i) assets::dig(t, {.place = {0.3f + static_cast<float>(i) * 0.006f, t.heightAt({0.3f, 0.5f}), 0.5f + 0.03f * std::sin(static_cast<float>(i) * 0.3f)}, .radius = 6.0f, .rough = 0.3f}, 0.25f);
            for (u32 i = 4; i < 8; ++i) assets::dab(t, {.kind = assets::TerrainBrush::Kind::Paint, .place = {0.2f * static_cast<float>(i - 3), 0.5f}, .radius = 0.1f, .amount = 1.0f, .layer = i});
        }
        Land land(t);
        REQUIRE(land.ok);
        land.terrain().layers.resize(8, scene::TerrainLayer{.color = {0.5f, 0.5f, 0.5f}});
        land.terrain().size = {256, 256};
        land.terrain().height = 64;
        land.terrain().depth = 0;
        land.r.camera.position = {0, 60, 140};
        land.r.camera.lookAt({0, 10, 0});
        land.r.camera.fovY = math::radians(60.0f);
        land.look();
        double cost = 0.0;
        land.r.run(40, 1920, 1080, &cost);
        usize triangles = 0;
        const render::CachedTerrain* c = land.materials.terrains->get(land.ground.bits(), "Ground.terrain", scene::terrainShape(land.terrain()), scene::terrainLook(land.terrain()));
        for (const auto& k : c->caves)
            for (const auto& m : k) triangles += m.mesh.indices.size() / 3;
        const auto live = land.materials.terrains->data("Ground.terrain");
        const auto from = now();
        if (caves) land.materials.terrains->changed("Ground.terrain", assets::dig(*live, {.place = {0.66f, live->heightAt({0.3f, 0.5f}), 0.5f}, .radius = 8.0f, .rough = 0.3f}, 0.25f), render::TerrainCache::What::Heights);
        MESSAGE((caves ? "with" : "without") << ": " << cost << " ms, " << triangles << " triangles in caves, " << assets::writeTerrain(t).size() / 1024 << " KB; digging once more " << ms(from) << " ms");
    }
}

namespace {
// A black ground from above, with bright plants on its first layer.
struct Meadow : Land {
    explicit Meadow(const TerrainData& t) : Land(t) {
        if (!ok) return;
        terrain().layers = {{.name = "Soil", .color = {0, 0, 0}, .roughness = 1.0f}, {.name = "Stone", .color = {0, 0, 0}, .roughness = 1.0f}};
        scene::Foliage f;
        f.kinds = {{.color = {1, 1, 1}, .tipColor = {1, 1, 1}, .growsOn = "Soil", .density = 8.0f, .size = 1.0f, .distance = 200.0f}};
        f.wind = {};
        scene.set(ground, f);
    }
    scene::PlantKind& kind() { return scene.get<scene::Foliage>(ground)->kinds[0]; }
    float bright(const Picture& p, float x, float y, float reach = 0.1f) const { // on average, about a place
        float sum = 0.0f;
        int n = 0;
        for (float v = -reach; v <= reach; v += 0.01f)
            for (float u = -reach; u <= reach; u += 0.01f, ++n) sum += p.at(x + u, y + v).y;
        return sum / static_cast<float>(n);
    }
};
} // namespace

TEST_CASE("foliage: plants are drawn where they grow, and as the brush changes them") {
    TerrainData t = TerrainData::flat(2, 0.5f);
    assets::dab(t, {.kind = assets::TerrainBrush::Kind::Paint, .place = {0.25f, 0.5f}, .radius = 0.2f, .soft = 0.0f, .amount = 1.0f, .layer = 1});
    Meadow m(t);
    REQUIRE(m.ok);
    Picture p = m.look();
    CHECK(m.bright(p, 0.75f, 0.5f) > 25.0f);
    CHECK(m.bright(p, 0.25f, 0.5f) < 9.0f);
    // A flower has two parts, the second in its second color.
    m.kind().shape = scene::PlantLook::Flower;
    m.kind().color = {0, 0, 0};
    m.kind().tipColor = {1, 0, 0};
    p = m.look();
    float red = 0.0f, green = 0.0f;
    for (const auto& c : p.p) red += c[2], green += c[1];
    CHECK(red > 4.0f * green); // the black ground shines a little
    CHECK(red > 1000.0f);
    m.kind() = {.color = {1, 1, 1}, .tipColor = {1, 1, 1}, .growsOn = "Soil", .density = 8.0f, .size = 1.0f, .distance = 200.0f};

    render::TerrainCache& cache = *m.materials.terrains;
    const std::shared_ptr<TerrainData> live = cache.data("Ground.terrain");
    REQUIRE(live);
    using enum assets::TerrainBrush::Kind;
    cache.changed("Ground.terrain", assets::dab(*live, {.kind = Clear, .place = {0.75f, 0.75f}, .radius = 0.15f, .soft = 0.0f, .amount = 1.0f}), render::TerrainCache::What::Plants);
    cache.changed("Ground.terrain", assets::dab(*live, {.kind = Plant, .place = {0.25f, 0.5f}, .radius = 0.15f, .soft = 0.0f, .amount = 1.0f}), render::TerrainCache::What::Plants);
    p = m.look();
    CHECK(m.bright(p, 0.75f, 0.75f, 0.07f) < 9.0f);
    CHECK(m.bright(p, 0.25f, 0.5f, 0.07f) > 25.0f);
    // Undo: the file is as it was, and so are they.
    m.write(t);
    m.materials.onAssetsChanged(m.database.refresh());
    p = m.look();
    CHECK(m.bright(p, 0.75f, 0.75f, 0.07f) > 25.0f);
    CHECK(m.bright(p, 0.25f, 0.5f, 0.07f) < 9.0f);
    m.scene.get<scene::Foliage>(m.ground)->enabled = false;
    CHECK(m.bright(m.look(), 0.75f, 0.5f) < 9.0f);
}

TEST_CASE("foliage: the wind moves it, and it bends away from what walks through") {
    Meadow m(TerrainData::flat(2, 0.5f));
    REQUIRE(m.ok);
    const auto at = [&](float time) {
        m.r.world.time = time;
        return m.look();
    };
    const auto differ = [](const Picture& a, const Picture& b) {
        usize n = 0;
        for (usize i = 0; i < a.p.size(); ++i) n += std::abs(int{a.p[i][1]} - int{b.p[i][1]}) > 30;
        return n;
    };
    const Picture still = at(1.0f);
    CHECK(differ(still, at(2.0f)) == 0);
    m.scene.get<scene::Foliage>(m.ground)->wind = {6, 0, 0};
    const Picture first = at(1.0f);
    CHECK(differ(first, at(2.0f)) > 200);
    CHECK(differ(first, at(1.0f)) == 0); // the same at the same time
    // A little more wind long after the start: the gusts go on from where they are.
    const Picture late = at(1000.0f);
    m.scene.get<scene::Foliage>(m.ground)->wind = {6.2f, 0, 0};
    CHECK(differ(late, at(1000.01f)) < differ(late, at(1001.0f)) / 4);
    m.scene.get<scene::Foliage>(m.ground)->wind = {6, 0, 0};
    CHECK(differ(first, at(1.0f)) == 0);
    m.kind().sway = 0.0f;
    CHECK(differ(still, at(2.0f)) == 0);
    m.kind().sway = 1.0f;
    m.scene.get<scene::Foliage>(m.ground)->wind = {};
    // Someone in the middle, who isn't drawn: bare ground shows where they stand, and it's fuller around them.
    const scene::EntityId who = m.scene.create("Walker");
    m.scene.transform(who).position = {0, 0.5f, 0};
    m.scene.set(who, scene::Collider3D{.shape = scene::ColliderShape3D::Sphere, .radius = 1.6f});
    m.scene.set(who, scene::CharacterController3D{});
    const Picture trodden = at(1.0f);
    CHECK(differ(still, trodden) > 60);
    CHECK(m.bright(trodden, 0.5f, 0.5f, 0.02f) < m.bright(still, 0.5f, 0.5f, 0.02f) * 0.75f);
    CHECK(m.bright(trodden, 0.8f, 0.8f) == doctest::Approx(m.bright(still, 0.8f, 0.8f)).epsilon(0.001));
    m.kind().bend = 0.0f;
    CHECK(differ(still, at(1.0f)) == 0);
}

TEST_CASE("foliage: far plants thin out and go, and those outside the view aren't drawn") {
    Meadow m(TerrainData::flat(2, 0.5f));
    REQUIRE(m.ok);
    m.kind().distance = 100.0f;
    const auto drawn = [&] { // the GPU says so some frames later
        m.scene.buildRenderWorld(m.r.world, nullptr, nullptr, nullptr, nullptr, &m.materials);
        m.r.world.drawGrid = m.r.world.drawSky = false;
        m.r.run(6);
        return m.r.renderer.stats().plants;
    };
    const u32 all = drawn(); // 40 by 40 units, 8 to each, from 60 up
    CHECK(all == doctest::Approx(12800).epsilon(0.05));
    m.kind().distance = 72.0f; // from two thirds of it, 48, up to it
    const u32 fewer = drawn();
    CHECK(fewer < all * 0.7);
    CHECK(fewer > all * 0.2);
    m.kind().distance = 40.0f;
    CHECK(drawn() == 0);
    m.kind().distance = 100.0f;
    m.r.camera.position = {0, 5, 0};
    m.r.camera.lookAt({0, 0, -8});
    CHECK(drawn() < all / 3);
    CHECK(drawn() > 0);
}

TEST_CASE("foliage: it casts shadows when asked to") {
    Meadow m(TerrainData::flat(2, 0.5f));
    REQUIRE(m.ok);
    m.terrain().layers[0].color = {1, 1, 1}; // now the ground is bright, and the plants are black
    m.kind() = {.color = {0, 0, 0}, .tipColor = {0, 0, 0}, .growsOn = "Soil", .density = 4.0f, .size = 1.5f, .distance = 200.0f};
    const scene::EntityId sun = m.sun;
    m.scene.get<scene::Light>(sun)->shadows = true;
    m.scene.get<scene::Light>(sun)->shadowDistance = 120.0f;
    m.scene.transform(sun).rotation = math::quat::fromAxisAngle({1, 0, 0}, math::radians(-40.0f));
    const float without = m.bright(m.look(), 0.5f, 0.5f, 0.3f);
    m.kind().castShadows = true;
    const float with = m.bright(m.look(), 0.5f, 0.5f, 0.3f);
    CHECK(with < without * 0.93f);
    m.terrain().castShadows = false; // also where nothing else casts any
    CHECK(m.bright(m.look(), 0.5f, 0.5f, 0.3f) < without * 0.93f);
}

TEST_CASE("foliage: what it costs" * doctest::skip()) {
    TerrainData t = TerrainData::flat(4, 0.2f);
    assets::makeHills(t, {.height = 0.3f, .ridges = 0.0f});
    Land m(t);
    REQUIRE(m.ok);
    m.terrain().size = {200, 200};
    scene::Foliage f;
    f.kinds = {{.growsOn = "Red", .density = 3.0f, .maxSlope = 90.0f, .distance = 300.0f}};
    m.scene.set(m.ground, f);
    m.r.camera.position = {0, 6, 60};
    m.r.camera.lookAt({0, 2, 0});
    m.r.camera.fovY = math::radians(60.0f);
    m.look();
    for (const bool shadows : {false, true}) {
        m.scene.get<scene::Foliage>(m.ground)->kinds[0].castShadows = shadows;
        m.look();
        double cost = 0.0, without = 0.0;
        m.r.run(40, 1920, 1080, &cost);
        const u32 plants = m.r.renderer.stats().plants, triangles = m.r.renderer.stats().triangles;
        const std::string parts = m.r.parts;
        const usize all = m.r.world.foliage.at(0).plants->size();
        m.r.world.foliage.clear();
        m.r.run(40, 1920, 1080, &without);
        MESSAGE(all << " plants, " << plants << " in view, " << triangles << " triangles, shadows " << shadows << ": " << cost << " ms, " << without << " ms without them:" << parts);
    }
}
