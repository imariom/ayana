// Polish 5.3 (D-140): large tilemaps are culled to the view and never lose sprites; bloom's halo covers the
// same share of the picture at every size; a Light 2D grows with its object.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/render/Renderer.h>
#include <ayana/render/TextureCache.h>
#include <ayana/rhi/Device.h>
#include <ayana/scene/Parallax.h>
#include <ayana/scene/Scene.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <vector>

using namespace ayana;

namespace {

struct Gpu {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    bool ok = false;
    Gpu() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend) return;
        device = rhi::createDevice(*backend);
        ok = device && renderer.init(*device, rhi::Format::BGRA8Unorm);
    }
    ~Gpu() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;
};

std::vector<u8> draw(Gpu& gpu, const render::RenderWorld& world, const render::Camera2D& camera, u32 w, u32 h) {
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle target = d.createTexture(
        {.width = w, .height = h, .format = rhi::Format::BGRA8Unorm,
         .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
    const rhi::BufferHandle readback = d.createBuffer(
        {.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
    d.beginFrame();
    rhi::CommandList* cmd = d.beginCommandList();
    gpu.renderer.render2D(*cmd, world, camera, target, w, h, 1.0f);
    cmd->copyTextureToBuffer(target, readback, 0);
    d.submit(cmd);
    d.endFrame();
    d.waitIdle();
    std::vector<u8> px(u64{w} * h * 4);
    std::memcpy(px.data(), d.mappedPointer(readback), px.size());
    d.destroy(readback);
    d.destroy(target);
    return px;
}

int red(const std::vector<u8>& px, u32 w, u32 x, u32 y) { return px[(u64{y} * w + x) * 4 + 2]; } // BGRA

rhi::TextureHandle solid(rhi::Device& d, u8 r, u8 g, u8 b) {
    const std::array<u8, 4> px = {r, g, b, 255};
    return d.createTexture({.width = 1, .height = 1, .format = rhi::Format::RGBA8UnormSrgb,
                            .usage = rhi::TextureUsage::Sampled, .initialData = px.data()});
}

} // namespace

TEST_CASE("large views: a 300 x 200 three-layer map draws only what's in view, and the same pixels") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    // A project holding the Sandbox tileset.
    const auto dir = std::filesystem::temp_directory_path() / ("ayana-tiles-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(dir / "Textures");
    std::filesystem::copy_file(std::string(AYANA_SOURCE_DIR) + "/samples/Sandbox/Assets/Textures/tileset.png",
                               dir / "Textures" / "tileset.png");
    assets::AssetDatabase db;
    REQUIRE(db.open(dir));
    render::TextureCache textures;
    textures.init(*gpu.device, db);
    const render::CachedTexture* tex = textures.get("Textures/tileset.png");
    REQUIRE(tex);

    scene::registerReflection();
    scene::Scene s;
    const scene::EntityId map = s.create("Map");
    scene::Tilemap tm;
    tm.tileset = "Textures/tileset.png";
    tm.columns = std::max<i32>(1, static_cast<i32>(tex->width / 16));
    tm.rows = std::max<i32>(1, static_cast<i32>(tex->height / 16));
    for (int l = 0; l < 3; ++l) {
        scene::TileLayer layer;
        layer.order = l;
        for (i32 y = 0; y < 200; ++y)
            for (i32 x = 0; x < 300; ++x) layer.set(x, y, (x * 7 + y * 3 + l) % tm.tilesetOf(layer).count());
        tm.layers.push_back(std::move(layer));
    }
    s.set(map, std::move(tm));

    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 16.0f; // 16 pixels a tile: a 320 x 192 view shows 20 x 12 tiles
    cam.position = {150.3f, 100.6f};
    constexpr u32 kW = 320, kH = 192;
    const math::vec4 view = cam.visibleRect(kW, kH, 1.0f);
    render::RenderWorld all, culled;
    s.buildRenderWorld(all, &textures);
    s.buildRenderWorld(culled, &textures, nullptr, &view);
    // Blocks of 32 x 32 tiles (D-217): 10 x 7 cover the map and at most 2 x 2 the view, in three layers.
    CHECK(all.sprites.size() == 3u * 10u * 7u);
    CHECK(culled.sprites.size() >= 3u);
    CHECK(culled.sprites.size() <= 3u * 4u);
    all.drawGrid = culled.drawGrid = false;
    // Every sprite is drawn: the buffer grows past 32,768 instead of dropping the rest, so both look the same.
    const auto everything = draw(gpu, all, cam, kW, kH);
    const auto onlyVisible = draw(gpu, culled, cam, kW, kH);
    CHECK(everything == onlyVisible);
    CHECK(gpu.renderer.stats().drawCalls > 0);

    // The same as a sprite for each tile.
    render::RenderWorld tiles;
    tiles.drawGrid = false;
    const scene::Tilemap& drawn = *s.get<scene::Tilemap>(map);
    for (const scene::TileLayer& layer : drawn.layers)
        for (i32 y = 90; y < 111; ++y)
            for (i32 x = 138; x < 163; ++x) {
                const float u = static_cast<float>(layer.get(x, y) % drawn.columns) / static_cast<float>(drawn.columns);
                const float v = static_cast<float>(layer.get(x, y) / drawn.columns) / static_cast<float>(drawn.rows);
                tiles.sprites.push_back({.texture = tex->texture,
                                         .center = {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f},
                                         .uvRect = tex->inTexture({u, v, u + 1.0f / static_cast<float>(drawn.columns),
                                                                   v + 1.0f / static_cast<float>(drawn.rows)}),
                                         .order = layer.order,
                                         .filter = tex->filter});
            }
    const auto oneByOne = draw(gpu, tiles, cam, kW, kH);
    usize different = 0;
    for (usize i = 0; i < oneByOne.size(); i += 4) different += std::memcmp(&oneByOne[i], &onlyVisible[i], 4) != 0;
    CHECK(different <= kW * kH / 100); // rounding, where a pixel's middle is on an edge

    // Nothing is written again while nothing changes, and one tile writes its own block only.
    const auto again = [&] {
        render::RenderWorld w;
        s.buildRenderWorld(w, &textures, nullptr, &view);
        w.drawGrid = false;
        return draw(gpu, w, cam, kW, kH);
    };
    CHECK(again() == onlyVisible);
    CHECK(gpu.renderer.stats().chunksUploaded == 0);
    s.get<scene::Tilemap>(map)->layers[2].set(150, 100, scene::TileLayer::kEmpty);
    s.get<scene::Tilemap>(map)->layers[0].set(150, 100, scene::TileLayer::kEmpty);
    s.get<scene::Tilemap>(map)->layers[1].set(150, 100, scene::TileLayer::kEmpty);
    CHECK(again() != onlyVisible);
    CHECK(gpu.renderer.stats().chunksUploaded == 3);
    s.transform(map).position.x = 0.5f; // moving the map changes none of its blocks
    again();
    CHECK(gpu.renderer.stats().chunksUploaded == 0);

    // Past the old limit, the last sprites in draw order still appear.
    render::RenderWorld many;
    many.drawGrid = false;
    many.clearColor = {0, 0, 0};
    const rhi::TextureHandle white = solid(*gpu.device, 255, 255, 255), redTex = solid(*gpu.device, 255, 0, 0);
    for (int i = 0; i < 50000; ++i) many.sprites.push_back({.texture = white, .center = {-100, -100}, .size = {1, 1}});
    many.sprites.push_back({.texture = redTex, .center = {0, 0}, .size = {2, 2}, .order = 10});
    render::Camera2D c2;
    c2.pixelPerfect = false;
    c2.zoom = 10.0f;
    const auto px = draw(gpu, many, c2, 64, 64);
    CHECK(red(px, 64, 32, 32) == 255);

    gpu.device->destroy(white);
    gpu.device->destroy(redTex);
    textures.shutdown();
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

TEST_CASE("tilemaps: a layer draws with its own tileset, or the map's (D-217)") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    const auto dir = std::filesystem::temp_directory_path() / ("ayana-tilesets-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(dir);
    const std::string art = std::string(AYANA_SOURCE_DIR) + "/samples/Sandbox/Assets/Textures/";
    std::filesystem::copy_file(art + "tileset.png", dir / "tileset.png");
    std::filesystem::copy_file(art + "player.png", dir / "other.png");
    assets::AssetDatabase db;
    REQUIRE(db.open(dir));
    render::TextureCache textures;
    textures.init(*gpu.device, db);
    scene::registerReflection();
    const auto picture = [&](const char* mapSet, const char* layerSet, i32 columns, i32 rows) {
        scene::Scene s;
        scene::Tilemap tm;
        tm.tileset = mapSet;
        tm.layers.resize(1);
        tm.layers[0].tileset = layerSet;
        (*layerSet ? tm.layers[0].columns : tm.columns) = columns;
        (*layerSet ? tm.layers[0].rows : tm.rows) = rows;
        tm.layers[0].fillRect(-2, -2, 1, 1, 0);
        s.set(s.create("Map"), std::move(tm));
        render::RenderWorld w;
        s.buildRenderWorld(w, &textures);
        w.drawGrid = false;
        render::Camera2D cam;
        cam.pixelPerfect = false;
        cam.zoom = 16.0f;
        return draw(gpu, w, cam, 64, 64);
    };
    const auto own = picture("tileset.png", "other.png", 1, 1);
    CHECK(own == picture("other.png", "", 1, 1));
    CHECK(own == picture("", "other.png", 1, 1)); // the map needs none
    CHECK(own != picture("tileset.png", "", 8, 4));
    textures.shutdown();
    std::filesystem::remove_all(dir);
}

TEST_CASE("bloom: the halo covers the same share of the picture at 1x and 2x") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    CHECK(render::Renderer::bloomLevelsFor(720) == 5);
    CHECK(render::Renderer::bloomLevelsFor(1440) == 6);
    CHECK(render::Renderer::bloomLevelsFor(2160) == 7);
    CHECK(render::Renderer::bloomLevelsFor(360) == 4);
    CHECK(render::Renderer::bloomLevelsFor(1) == 1);
    CHECK(render::Renderer::bloomLevelsFor(100000) == render::Renderer::kBloomLevels);

    const rhi::TextureHandle white = solid(*gpu.device, 255, 255, 255);
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0, 0, 0};
    world.bloomStrength = 1.5f;
    world.sprites.push_back({.texture = white, .center = {0, 0}, .size = {2, 2}, .color = {8, 8, 8, 1}});
    render::Camera2D cam;
    cam.pixelPerfect = false;
    // The same picture at 360 and 720 pixels high: the glow at the same place in the picture matches.
    cam.zoom = 22.5f; // 16 units high
    const auto small = draw(gpu, world, cam, 360, 360);
    cam.zoom = 45.0f;
    const auto large = draw(gpu, world, cam, 720, 720);
    for (const float at : {0.6f, 0.65f, 0.7f}) { // to the right of the square, which ends at 0.5625
        const int a = red(small, 360, static_cast<u32>(at * 360), 180);
        const int b = red(large, 720, static_cast<u32>(at * 720), 360);
        CAPTURE(at);
        CAPTURE(a);
        CAPTURE(b);
        CHECK(a > 0);
        CHECK(std::abs(a - b) <= std::max(12, a / 4));
    }
    gpu.device->destroy(white);
}

TEST_CASE("Light 2D: the radius grows with the object's scale") {
    scene::registerReflection();
    scene::Scene s;
    const scene::EntityId lamp = s.create("Lamp");
    scene::Light2D light;
    light.radius = 3.0f;
    s.set(lamp, light);
    s.transform(lamp).scale = {2.0f, 0.5f, 1.0f};
    render::RenderWorld world;
    s.buildRenderWorld(world);
    REQUIRE(world.lights2D.size() == 1);
    CHECK(world.lights2D[0].radius == doctest::Approx(6.0f));
}

// Frame cost of 2D lights and bloom at 1280 x 720 (D-140). Skipped unless AYANA_BENCH is set; run in Release:
//   AYANA_BENCH=1 build/macos-release/bin/ayana_gpu_tests --source-file='*large_views*'
TEST_CASE("benchmark: 2D lights and bloom" * doctest::skip(std::getenv("AYANA_BENCH") == nullptr)) {
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    const rhi::TextureHandle white = solid(d, 255, 255, 255);
    constexpr u32 kW = 1280, kH = 720;
    const rhi::TextureHandle target = d.createTexture(
        {.width = kW, .height = kH, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget});
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 45.0f; // 16 units high
    for (const int lights : {0, 1, 50, 300}) {
        for (const float bloom : {0.0f, 1.0f}) {
            render::RenderWorld world;
            world.drawGrid = false;
            world.ambient2D = {0.3f, 0.3f, 0.4f}; // lit
            world.bloomStrength = bloom;
            for (int i = 0; i < 2000; ++i) // a screenful of sprites
                world.sprites.push_back({.texture = white,
                                         .center = {static_cast<float>(i % 50) * 0.6f - 15.0f,
                                                    static_cast<float>(i / 50) * 0.4f - 8.0f},
                                         .size = {0.5f, 0.35f}});
            for (int i = 0; i < lights; ++i)
                world.lights2D.push_back({{static_cast<float>(i % 20) * 1.5f - 14.0f, static_cast<float>(i / 20) - 7.0f},
                                          4.0f, 2.0f, {1.0f, 0.8f, 0.5f}});
            const auto frame = [&] {
                d.beginFrame();
                rhi::CommandList* cmd = d.beginCommandList();
                gpu.renderer.render2D(*cmd, world, cam, target, kW, kH, 1.0f);
                d.submit(cmd);
                d.endFrame();
            };
            for (int i = 0; i < 10; ++i) frame();
            d.waitIdle();
            constexpr int kFrames = 120;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < kFrames; ++i) frame();
            d.waitIdle();
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / kFrames;
            std::printf("2D frame, 1280x720, 2000 sprites, %3d lights, bloom %s: %.3f ms\n", lights, bloom > 0 ? "on " : "off", ms);
        }
    }
    d.destroy(target);
    d.destroy(white);
}

TEST_CASE("2D shadows: behind a box is dark, beside it is lit, and its far half is dark (D-141)") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    scene::registerReflection();
    scene::Scene s;
    const scene::EntityId lamp = s.create("Lamp");
    scene::Light2D light;
    light.radius = 8.0f;
    light.intensity = 1.0f;
    light.color = {1.0f, 1.0f, 1.0f};
    light.falloff = 0.25f; // nearly flat, so lit pixels are bright everywhere in reach
    light.shadows = true;
    light.softness = 0.0f;
    s.set(lamp, light);
    const scene::EntityId wall = s.create("Wall");
    scene::ShadowCaster2D caster;
    caster.useCollider = false;
    caster.size = {2.0f, 2.0f};
    s.set(wall, caster);
    s.transform(wall).position = {3.0f, 0.0f, 0.0f}; // x 2 to 4
    render::RenderWorld world;
    s.buildRenderWorld(world);
    REQUIRE(world.shadowMap2D.size() == render::kShadowDirections);
    world.drawGrid = false;
    world.clearColor = {0, 0, 0};
    world.ambient2D = {0.0f, 0.0f, 0.0f};
    const rhi::TextureHandle white = solid(*gpu.device, 255, 255, 255);
    world.sprites.push_back({.texture = white, .center = {0, 0}, .size = {20, 20}}); // the lit floor
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 10.0f; // 160 x 160 pixels: 16 x 16 units, 10 pixels a unit, the lamp in the middle
    const auto px = draw(gpu, world, cam, 160, 160);
    const auto pixel = [&](float x, float y) { // world point -> red channel
        return red(px, 160, static_cast<u32>(80.0f + x * 10.0f), static_cast<u32>(80.0f - y * 10.0f));
    };
    CHECK(pixel(1.0f, 0.0f) > 150);  // between the lamp and the box
    CHECK(pixel(2.5f, 0.0f) > 150);  // the box's near half
    CHECK(pixel(3.5f, 0.0f) < 20);   // its far half
    CHECK(pixel(6.0f, 0.0f) < 20);   // behind it
    CHECK(pixel(6.0f, 4.0f) > 50);   // beside the shadow
    CHECK(pixel(-6.0f, 0.0f) > 50);  // the other way
    // Strength 0.5 lets half through.
    world.lights2D[0].shadowStrength = 0.5f;
    const auto half = draw(gpu, world, cam, 160, 160);
    const int behind = red(half, 160, 140, 80), open = red(half, 160, 20, 80);
    CHECK(behind > 40);
    CHECK(behind < open);
    gpu.device->destroy(white);
}

TEST_CASE("large views: sprites outside the view are skipped, and a texture's frame is drawn at its pivot") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    const auto dir = std::filesystem::temp_directory_path() / ("ayana-frames-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(dir / "Textures");
    std::filesystem::copy_file(std::string(AYANA_SOURCE_DIR) + "/samples/Sandbox/Assets/Textures/tileset.png",
                               dir / "Textures" / "tileset.png");
    const std::string path = "Textures/tileset.png";
    {
        // One frame: the tileset's second 16 x 16 cell, standing on its bottom edge.
        assets::ImportSettings settings;
        assets::TextureImport{.frames = {{.x = 16, .width = 16, .height = 16, .pivot = {0.5f, 0.0f}}}}.store(settings);
        std::ofstream(dir / "Textures" / "tileset.png.meta", std::ios::binary) << assets::metaText(Guid::generate(), settings);
    }
    assets::AssetDatabase db;
    REQUIRE(db.open(dir));
    render::TextureCache textures;
    textures.init(*gpu.device, db);
    const render::CachedTexture* tex = textures.get(path);
    REQUIRE(tex);
    REQUIRE(tex->frames.size() == 1);

    scene::registerReflection();
    const auto sprite = [&](scene::Scene& s, math::vec3 at, i32 columns, i32 rows, i32 frame) {
        const scene::EntityId e = s.create("Sprite");
        s.transform(e).position = at;
        scene::SpriteRenderer r;
        r.texture = path;
        r.columns = columns;
        r.rows = rows;
        r.firstFrame = frame;
        s.set(e, std::move(r));
    };
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 32.0f;
    constexpr u32 kW = 256, kH = 192;
    const math::vec4 view = cam.visibleRect(kW, kH, 1.0f);

    // The frame standing at y = 0 is the grid's cell centered at y = 0.5.
    scene::Scene framed, grid;
    const i32 cols = static_cast<i32>(tex->width / 16), rows = static_cast<i32>(tex->height / 16);
    REQUIRE(cols > 1);
    sprite(framed, {0, 0, 0}, 1, 1, 0);
    sprite(grid, {0, 0.5f, 0}, cols, rows, 1);
    render::RenderWorld a, b;
    framed.buildRenderWorld(a, &textures, nullptr, &view);
    grid.buildRenderWorld(b, &textures, nullptr, &view);
    a.drawGrid = b.drawGrid = false;
    CHECK(a.sprites.size() == 1);
    CHECK(draw(gpu, a, cam, kW, kH) == draw(gpu, b, cam, kW, kH));

    scene::Scene many;
    for (int y = -40; y < 40; ++y)
        for (int x = -40; x < 40; ++x) sprite(many, {static_cast<float>(x) * 1.3f, static_cast<float>(y) * 1.3f, 0}, 1, 1, 0);
    render::RenderWorld all, culled;
    many.buildRenderWorld(all, &textures);
    many.buildRenderWorld(culled, &textures, nullptr, &view);
    all.drawGrid = culled.drawGrid = false;
    CHECK(all.sprites.size() == 6400);
    CHECK(culled.sprites.size() < 100);
    CHECK(draw(gpu, all, cam, kW, kH) == draw(gpu, culled, cam, kW, kH));

    // Sorting layers (D-214): sprites and tiles among each other by how low they are, everything else by the order.
    const std::vector<assets::SortingLayer> layers{{"Default"}, {"Actors", true}, {"Front"}};
    scene::Scene town;
    const auto actor = [&](float y, const char* layer, i32 order, float offset = 0.0f) {
        sprite(town, {0, y, 0}, 1, 1, 0);
        scene::SpriteRenderer& r = *town.get<scene::SpriteRenderer>(town.all().back());
        r.sortingLayer = layer;
        r.order = order;
        r.ySortOffset = offset;
        r.color = {static_cast<float>(town.all().size()) / 100.0f, 1, 1, 1}; // tells them apart
    };
    actor(0.0f, "Front", -5);          // 1: last
    actor(1.5f, "Actors", 0);          // 2: in front of the tile at y = 2, behind the one at y = 1
    actor(5.0f, "Actors", 0, -4.5f);   // 3: stands at 0.5
    actor(0.0f, "", 1000);             // 4: first, whatever its order
    {
        const scene::EntityId e = town.create("Map");
        scene::Tilemap map;
        map.tileset = path;
        map.columns = cols;
        map.rows = rows;
        map.layers.emplace_back();
        map.layers[0].sortingLayer = "Actors";
        map.layers[0].set(0, 1, 3);
        map.layers[0].set(0, 2, 3);
        town.set(e, std::move(map));
    }
    const auto drawn = [&](std::span<const assets::SortingLayer> project) {
        render::RenderWorld w;
        w.sortingLayers = project;
        town.buildRenderWorld(w, &textures);
        std::vector<u32> sorted;
        render::buildSpriteBatches(w.sprites, sorted);
        std::string out;
        for (const u32 i : sorted) { // tiles are named by their row
            const render::SpriteDraw& d = w.sprites[i];
            const bool tile = d.chunk >= 0;
            out += tile ? "t" + std::to_string(static_cast<int>(w.chunks[static_cast<usize>(d.chunk)]->quads[d.first].center.y)) : "s";
            if (!tile)
                for (int n = 1; n <= 4; ++n) {
                    const float c = static_cast<float>(n) / 100.0f, linear = c <= 0.04045f ? c / 12.92f : 0.0f;
                    if (std::abs(d.color.x - linear) < 1e-6f) out += std::to_string(n);
                }
            out += ' ';
        }
        return out;
    };
    CHECK(drawn(layers) == "s4 t2 s2 t1 s3 s1 ");
    const std::string plain = drawn({}); // no layers: the order alone, then as listed (a layer's tiles in any order)
    CHECK(plain.starts_with("s1 s2 s3 t"));
    CHECK(plain.ends_with("s4 "));
    textures.shutdown();
    std::filesystem::remove_all(dir);
}

TEST_CASE("large views: small textures end up sharing one, look the same and draw together") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    const auto dir = std::filesystem::temp_directory_path() / ("ayana-atlas-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(dir);
    const std::vector<std::string> names{"a.png", "b.png", "c.png"};
    for (const std::string& n : names)
        std::filesystem::copy_file(std::string(AYANA_SOURCE_DIR) + "/samples/Sandbox/Assets/Textures/tileset.png", dir / n);
    {
        assets::ImportSettings smooth;
        assets::TextureImport{.smooth = true}.store(smooth);
        std::ofstream(dir / "c.png.meta", std::ios::binary) << assets::metaText(Guid::generate(), smooth);
    }
    assets::AssetDatabase db;
    REQUIRE(db.open(dir));
    render::TextureCache textures;
    textures.init(*gpu.device, db);

    scene::registerReflection();
    scene::Scene s;
    // Whole images, grid cells and turned ones, taking turns, so without sharing every sprite is a batch of its own.
    for (int i = 0; i < 12; ++i) {
        const scene::EntityId e = s.create("Sprite");
        s.transform(e).position = {static_cast<float>(i % 4) * 2.0f - 3.0f, static_cast<float>(i / 4) * 2.0f - 2.0f, 0.0f};
        scene::SpriteRenderer r;
        r.texture = names[static_cast<usize>(i) % 2];
        r.columns = i % 3 ? 8 : 1;
        r.rows = i % 3 ? 4 : 1;
        r.firstFrame = i;
        r.pixelsPerUnit = i % 3 ? 11.0f : 80.0f;
        s.set(e, std::move(r));
    }
    const scene::EntityId blurred = s.create("Smooth");
    scene::SpriteRenderer r;
    r.texture = "c.png";
    r.pixelsPerUnit = 37.0f;
    r.order = -1;
    s.set(blurred, std::move(r));

    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 37.0f;
    constexpr u32 kW = 320, kH = 256;
    const auto shot = [&](u32& draws) {
        render::RenderWorld world;
        s.buildRenderWorld(world, &textures);
        world.drawGrid = false;
        auto px = draw(gpu, world, cam, kW, kH);
        draws = gpu.renderer.stats().drawCalls;
        return px;
    };
    const auto sameLook = [](const std::vector<u8>& x, const std::vector<u8>& y) { // smooth sampling may round differently
        usize off = 0;
        for (usize i = 0; i < x.size(); ++i) off += std::abs(int{x[i]} - int{y[i]}) > 2;
        return off;
    };
    u32 apart = 0, together = 0, changed = 0;
    const auto before = shot(apart);
    CHECK(textures.get("a.png")->texture != textures.get("b.png")->texture);
    for (int i = 0; i < 40; ++i) textures.update();
    const rhi::TextureHandle shared = textures.get("a.png")->texture;
    CHECK(shared == textures.get("b.png")->texture);
    CHECK(shared == textures.get("c.png")->texture);
    const auto after = shot(together);
    CHECK(sameLook(before, after) == 0);
    CHECK(together + 10 <= apart);

    // A file that changes leaves the shared texture, which stays for the others.
    const assets::AssetChange change{.kind = assets::AssetChange::Kind::Modified, .path = "a.png"};
    textures.onAssetsChanged({&change, 1});
    CHECK(textures.get("a.png")->texture != shared);
    CHECK(textures.get("b.png")->texture == shared);
    CHECK(sameLook(before, shot(changed)) == 0);
    // And goes with the last of them.
    for (const char* n : {"b.png", "c.png"}) {
        CHECK(gpu.device->textureDesc(shared));
        const assets::AssetChange gone{.kind = assets::AssetChange::Kind::Removed, .path = n};
        textures.onAssetsChanged({&gone, 1});
    }
    CHECK_FALSE(gpu.device->textureDesc(shared));

    textures.shutdown();
    std::filesystem::remove_all(dir);
}

TEST_CASE("pixel grid: lines between the art's pixels, with or without the cells (D-220)") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::Camera2D cam; // 16 art pixels a unit
    cam.zoom = 160.0f;    // 10 screen pixels each
    constexpr u32 kSize = 320;
    render::RenderWorld world;
    world.clearColor = {0, 0, 0};
    world.gridColor2D = {1, 1, 1, 1};
    world.drawGrid = false;
    const auto lit = [&](const std::vector<u8>& px, u32 x, u32 y) { return red(px, kSize, x, y) > 8; };
    auto px = draw(gpu, world, cam, kSize, kSize);
    CHECK_FALSE(std::ranges::any_of(px, [n = 0](u8 v) mutable { return n++ % 4 != 3 && v != 0; }));
    world.pixelGrid2D = 1.0f;
    px = draw(gpu, world, cam, kSize, kSize);
    for (u32 at = 10; at < kSize; at += 10) { // on an edge between two screen pixels: one of them at least
        CHECK((lit(px, at, 5) || lit(px, at - 1, 5)));
        CHECK((lit(px, 5, at) || lit(px, 5, at - 1)));
        CHECK_FALSE(lit(px, at - 5, 5));
        CHECK_FALSE(lit(px, 5, at - 5));
    }
    const int alone = std::max(red(px, kSize, 160, 5), red(px, kSize, 159, 5));
    world.drawGrid = true; // the axis is brighter than a pixel's line
    px = draw(gpu, world, cam, kSize, kSize);
    CHECK(std::max(red(px, kSize, 160, 5), red(px, kSize, 159, 5)) > alone);
}

TEST_CASE("parallax: a repeated sprite and a repeated map look the same as copies placed by hand (D-219)") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    const auto dir = std::filesystem::temp_directory_path() / ("ayana-parallax-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(dir / "Textures");
    std::filesystem::copy_file(std::string(AYANA_SOURCE_DIR) + "/samples/Sandbox/Assets/Textures/tileset.png",
                               dir / "Textures" / "tileset.png");
    assets::AssetDatabase db;
    REQUIRE(db.open(dir));
    render::TextureCache textures;
    textures.init(*gpu.device, db);
    scene::registerReflection();

    scene::SpriteRenderer sprite;
    sprite.texture = "Textures/tileset.png";
    scene::Tilemap map;
    map.tileset = "Textures/tileset.png";
    map.layers.emplace_back();
    for (i32 y = 0; y < 2; ++y)
        for (i32 x = 0; x < 3; ++x) map.layers[0].set(x - 1, y - 4, x + y * 3);

    render::Camera2D cam;
    cam.zoom = 16.0f;
    cam.position = {103.0f, 1.0f};
    constexpr u32 kW = 480, kH = 192; // 30 x 12 units
    const math::vec4 view = cam.visibleRect(kW, kH, 1.0f);
    const scene::ParallaxView parallax = scene::ParallaxView::of(cam, 1.0f);

    scene::Scene s;
    const scene::EntityId hills = s.create("Hills"), tiles = s.create("Tiles");
    s.transform(hills).position = {3.0f, 3.0f, 0.0f};
    s.set(hills, sprite);
    s.set(hills, scene::Parallax2D{.scroll = {0.5f, 1.0f}, .repeatX = true});
    s.set(tiles, map);
    s.set(tiles, scene::Parallax2D{.scroll = {0.25f, 1.0f}, .repeatX = true});
    const scene::ParallaxRepeat size = scene::parallaxRepeat(s, hills, &textures); // its own size, unless set
    REQUIRE(size.period.x > 0.0f);
    CHECK(size.period.y == 0.0f);
    CHECK(size.center.x == 3.0f);
    const scene::ParallaxRepeat three = scene::parallaxRepeat(s, tiles, &textures);
    CHECK(three.period.x == 3.0f); // three tiles
    CHECK(three.center.x == 0.5f);
    CHECK(three.center.y == -3.0f);
    render::RenderWorld repeated;
    s.buildRenderWorld(repeated, &textures, nullptr, &view, &parallax);
    repeated.drawGrid = false;

    scene::Scene byHand;
    for (int i = -60; i <= 60; ++i) {
        const scene::EntityId a = byHand.create("a"), b = byHand.create("b");
        byHand.transform(a).position = {3.0f + 50.0f + static_cast<float>(i) * size.period.x, 3.0f, 0.0f}; // (103 - 3) / 2
        byHand.set(a, sprite);
        byHand.transform(b).position = {77.25f + static_cast<float>(i) * 3.0f, 0.0f, 0.0f}; // 103 * 3 / 4
        byHand.set(b, map);
    }
    render::RenderWorld placed;
    byHand.buildRenderWorld(placed, &textures, nullptr, &view);
    placed.drawGrid = false;
    const auto a = draw(gpu, repeated, cam, kW, kH), b = draw(gpu, placed, cam, kW, kH);
    CHECK(a == b);
    render::RenderWorld once; // and it isn't an empty picture
    s.buildRenderWorld(once, &textures, nullptr, &view);
    once.drawGrid = false;
    CHECK(draw(gpu, once, cam, kW, kH) != a);
    // The map is across two blocks of tiles, and a copy at each end can be partly in view.
    CHECK(repeated.sprites.size() <= static_cast<usize>(30.0f / size.period.x) + 2u + 2u * (30u / 3u + 2u));
    textures.shutdown();
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}
