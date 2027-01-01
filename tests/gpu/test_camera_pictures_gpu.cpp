// Cameras that draw into a picture (TODO 9.6, D-451), on every backend: what a material and a sprite show of it.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Import.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/ModelCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/render/TextureCache.h>
#include <ayana/rhi/Device.h>
#include <ayana/scene/CameraPictures.h>
#include <ayana/scene/Scene.h>
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace ayana;
namespace fs = std::filesystem;
using math::vec3;

namespace {

constexpr u32 kSide = 128;

// A project with a camera picture and a material that glows with it, a scene, and the screen's own view.
struct Show {
    fs::path dir = fs::temp_directory_path() / ("ayana-pictures-" + std::to_string(std::random_device{}()));
    std::unique_ptr<rhi::Device> device;
    assets::AssetDatabase db;
    render::TextureCache textures;
    render::ModelCache models;
    render::MaterialCache materials;
    render::Renderer renderer;
    render::RenderWorld world;
    scene::CameraPictures pictures;
    scene::Scene scene;
    float time = 0.0f;
    bool moves = false; // the scene goes on
    std::function<void(render::RenderWorld&)> each;
    usize drawn = 0; // pictures, in all frames
    bool ok = false;

    Show() {
        fs::create_directories(dir);
        std::ofstream(dir / "monitor.picture") << "# a picture\n";
        std::ofstream(dir / "screen.material") << "base_color = 0 0 0\nroughness = 1\nemissive = 1 1 1\nemissive_texture = monitor.picture\n";
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend || !(device = rhi::createDevice(*backend)) || !renderer.init(*device, rhi::Format::RGBA8Unorm) || !db.open(dir)) return;
        textures.init(*device, db);
        models.init(*device, db);
        materials.init(*device, db, &textures);
        ok = true;
    }
    ~Show() {
        if (device) device->waitIdle();
        pictures.shutdown();
        renderer.shutdown();
        materials.shutdown();
        models.shutdown();
        textures.shutdown();
        if (device) device->waitIdle();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    Show(const Show&) = delete;
    Show& operator=(const Show&) = delete;

    scene::CameraComponent& camera(vec3 at, scene::CameraComponent::Mode mode, const std::string& into) {
        const scene::EntityId id = scene.create("Camera");
        scene.transform(id).position = at;
        scene.transform(id).rotation = {};
        scene::CameraComponent& c = scene.set<scene::CameraComponent>(id);
        c.mode = mode;
        c.drawsInto = into;
        return c;
    }
    std::vector<std::array<u8, 4>> run(int frames, bool flat, bool share = false) {
        const auto target = device->createTexture({.width = kSide, .height = kSide, .format = rhi::Format::RGBA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = device->createBuffer({.size = u64{kSide} * kSide * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        for (int f = 0; f < frames; ++f, time += 1.0f / 60.0f) {
            device->beginFrame();
            rhi::CommandList* cmd = device->beginCommandList();
            if (moves) scene.update(1.0f / 60.0f);
            pictures.prepare(scene, textures, &materials);
            world.time = time;
            scene.buildRenderWorld(world, &textures, &models, nullptr, nullptr, &materials);
            world.drawGrid = world.drawSky = false;
            world.clearColor = {0, 0, 0};
            if (each) each(world);
            pictures.draw(*device, *cmd, scene, {.textures = textures, .models = &models, .materials = &materials, .time = time}, share ? &world : nullptr);
            drawn += pictures.drawn();
            if (const auto parts = scene.screenParts(); !parts.empty())
                pictures.drawParts(*device, *cmd, scene, {.textures = textures, .models = &models, .materials = &materials, .time = time}, parts, renderer, rhi::Format::RGBA8Unorm, world, flat ? nullptr : &world, target, kSide, kSide);
            else if (render::Camera2D c; flat && scene.mainCamera2D(c, kSide)) renderer.render2D(*cmd, world, c, target, kSide, kSide, 1.0f);
            else {
                render::Camera c3;
                if (scene.hasCamera()) scene.camera3D(scene.mainCamera(), c3);
                renderer.render(*cmd, world, c3, target, kSide, kSide);
            }
            if (f == frames - 1) cmd->copyTextureToBuffer(target, back, 0);
            device->submit(cmd);
            device->endFrame();
        }
        device->waitIdle();
        std::vector<std::array<u8, 4>> out(usize{kSide} * kSide);
        std::memcpy(out.data(), device->mappedPointer(back), out.size() * 4);
        device->destroy(back);
        device->destroy(target);
        return out;
    }
};
vec3 at(const std::vector<std::array<u8, 4>>& p, float x, float y) {
    const auto& c = p[static_cast<usize>(y * kSide) * kSide + static_cast<usize>(x * kSide)];
    return {static_cast<float>(c[0]), static_cast<float>(c[1]), static_cast<float>(c[2])};
}
using Mode = scene::CameraComponent::Mode;

// A rectangle of one color in the 2D world.
void patch(Show& s, math::vec2 where, math::vec2 size, vec3 color) {
    const scene::EntityId id = s.scene.create("Patch");
    s.scene.transform(id).position = {where.x, where.y, 0};
    scene::Shape2D& r = s.scene.set<scene::Shape2D>(id);
    r.size = size;
    r.outline = 0;
    r.color = {color.x, color.y, color.z, 1};
}
} // namespace

TEST_CASE("camera pictures: a sprite shows what another 2D camera sees, its colors and the right way up") {
    Show s;
    REQUIRE(s.ok);
    // Far to the right: red above, half-bright green below.
    patch(s, {100, 2}, {40, 4}, {1, 0, 0});
    patch(s, {100, -2}, {40, 4}, {0, 0.5f, 0});
    patch(s, {100, 500}, {4000, 200}, {0, 0, 1}); // and blue far above
    scene::CameraComponent& main = s.camera({0, 0, 0}, Mode::Orthographic2D, "");
    main.viewHeight = 8;
    const scene::EntityId screen = s.scene.create("Screen");
    s.scene.transform(screen).scale = vec3(4.0f * 16.0f / 288.0f); // 4 units high
    scene::CameraComponent& other = s.camera({100, 0, 0}, Mode::Orthographic2D, "monitor.picture");
    other.viewHeight = 8;
    s.scene.set<scene::SpriteRenderer>(screen).texture = "monitor.picture";
    const auto p = s.run(3, true);
    CHECK(s.drawn == 3);
    const vec3 above = at(p, 0.5f, 0.45f), below = at(p, 0.5f, 0.55f);
    MESSAGE("above ", above.x, " ", above.y, ", below ", below.x, " ", below.y);
    CHECK(above.x > 240);
    CHECK(above.y < 10);
    CHECK(below.x < 10);
    CHECK(std::abs(below.y - 128) < 8); // as bright as if it was there itself
    other.viewHeight = 1200; // a map: fewer than one pixel for each of its units, and still all of it
    CHECK(at(s.run(3, true), 0.5f, 0.27f).z > 240);
}

TEST_CASE("camera pictures: a material shows what another 3D camera sees, and the size may change") {
    for (const bool share : {false, true}) {
        CAPTURE(share);
        Show s;
        REQUIRE(s.ok);
        const scene::EntityId wall = s.scene.create("Wall");
        s.scene.transform(wall).scale = {4, 4, 0.1f};
        s.scene.set<scene::MeshRenderer>(wall).materialAsset = "screen.material";
        s.camera({0, 0, 3}, Mode::Perspective, "");
        // Far away, a glowing red box fills its view.
        std::ofstream(s.dir / "red.material") << "base_color = 0 0 0\nroughness = 1\nemissive = 1 0 0\n";
        s.db.refresh();
        const scene::EntityId red = s.scene.create("Red");
        s.scene.transform(red).position = {200, 0, 0};
        s.scene.transform(red).scale = {20, 20, 0.1f};
        s.scene.set<scene::MeshRenderer>(red).materialAsset = "red.material";
        scene::CameraComponent& c = s.camera({200, 0, 3}, Mode::Perspective, "monitor.picture");
        const vec3 seen = at(s.run(6, false, share), 0.5f, 0.5f);
        MESSAGE("seen ", seen.x, " ", seen.y, " ", seen.z);
        CHECK(seen.x > 100);
        CHECK(seen.x > seen.y * 2);
        c.pictureWidth = 64;
        c.pictureHeight = 64;
        const vec3 again = at(s.run(6, false, share), 0.5f, 0.5f);
        CHECK(std::abs(again.x - seen.x) < 12);
        CHECK(s.textures.get("monitor.picture")->width == 64);
        CHECK(s.drawn == 12);
        // Its own screen in its view: no texture is read while it's drawn into.
        s.scene.transform(red).position = {0, 0, 0};
        s.run(3, false, share);
    }
}

TEST_CASE("camera pictures: one that draws into a picture never is the screen's, and a few a second are fewer") {
    Show s;
    REQUIRE(s.ok);
    scene::CameraComponent& c = s.camera({0, 0, 3}, Mode::Perspective, "monitor.picture");
    CHECK(s.scene.mainCamera() == scene::kNoEntity);
    c.picturesPerSecond = 10.0f;
    s.run(60, false);
    CHECK(s.drawn >= 9);
    CHECK(s.drawn <= 12);
    s.time = 0.0f; // the clock begins again
    s.drawn = 0;
    s.run(60, false);
    CHECK(s.drawn >= 9);
    CHECK(s.drawn <= 12);
    c.enabled = false;
    s.drawn = 0;
    s.run(3, false);
    CHECK(s.drawn == 0);
}

TEST_CASE("camera pictures: particles are as far, and as many, in one that's drawn a few times a second") {
    double lit[2]{}, far[2]{};
    for (const int often : {0, 1}) {
        Show s;
        REQUIRE(s.ok);
        s.moves = true;
        const scene::EntityId wall = s.scene.create("Wall");
        s.scene.transform(wall).scale = {4, 4, 0.1f};
        s.scene.set<scene::MeshRenderer>(wall).materialAsset = "screen.material";
        s.camera({0, 0, 3}, Mode::Perspective, "");
        scene::CameraComponent& c = s.camera({200, 0, 6}, Mode::Perspective, "monitor.picture");
        c.pictureWidth = c.pictureHeight = 256;
        c.picturesPerSecond = often ? 10.0f : 0.0f;
        const scene::EntityId fountain = s.scene.create("Fountain");
        s.scene.transform(fountain).position = {200, -2, 0};
        scene::ParticleEmitter3D& e = s.scene.set<scene::ParticleEmitter3D>(fountain);
        e.rate = 400;
        e.lifetime = {9, 9};
        e.speed = {1, 3};
        e.gravity = {};
        e.spread = 20;
        e.startSize = e.endSize = 0.1f;
        e.startColor = e.endColor = {1, 1, 1, 1};
        const auto p = s.run(61, false, true); // without a sky, as the screen's view
        float highest = 1.0f;
        for (u32 y = 0; y < kSide; ++y)
            for (u32 x = 0; x < kSide; ++x)
                if (const float fx = (static_cast<float>(x) + 0.5f) / kSide, fy = (static_cast<float>(y) + 0.5f) / kSide; at(p, fx, fy).x > 90) ++lit[often], highest = std::min(highest, fy);
        far[often] = 1.0 - static_cast<double>(highest);
    }
    MESSAGE("lit ", lit[0], " and ", lit[1], ", up to ", far[0], " and ", far[1]);
    CHECK(lit[0] > 100);
    CHECK(lit[0] < 8000);
    CHECK(std::abs(lit[1] / lit[0] - 1.0) < 0.3);
    CHECK(std::abs(far[1] - far[0]) < 0.1);
}

TEST_CASE("split screen: each camera in its part, flat or not, black where there's none, and the UI over all of it") {
    for (const bool flat : {true, false}) { // whether the first one is a 2D camera
        CAPTURE(flat);
        Show s;
        REQUIRE(s.ok);
        patch(s, {0, 0}, {40, 40}, {1, 0, 0});
        patch(s, {100, 2}, {40, 4}, {0, 0, 1});
        patch(s, {100, -2}, {40, 4}, {0, 1, 0});
        scene::CameraComponent& left = s.camera({0, 0, 3}, flat ? Mode::Orthographic2D : Mode::Perspective, "");
        left.screenSize = {0.5f, 1};
        scene::CameraComponent& right = s.camera({100, 0, 3}, Mode::Orthographic2D, "");
        right.viewHeight = 8;
        right.screenPosition = {0.5f, 0};
        right.screenSize = {0.5f, 0.5f};
        s.each = [&](render::RenderWorld& w) { w.ui.push_back({.texture = s.textures.white()->texture, .rect = {kSide * 0.4f, kSide * 0.2f, kSide * 0.2f, kSide * 0.1f}}); };
        const auto p = s.run(3, flat);
        CHECK(at(p, 0.2f, 0.5f).x > 180);
        CHECK(at(p, 0.49f, 0.9f).x > 180);
        CHECK(at(p, 0.49f, 0.9f).z < 60);
        CHECK(at(p, 0.75f, 0.1f).z > 240); // blue above green, in the upper half of the right
        CHECK(at(p, 0.75f, 0.4f).y > 240);
        CHECK(at(p, 0.51f, 0.05f).z > 240); // it begins at the middle
        CHECK(at(p, 0.75f, 0.75f).x + at(p, 0.75f, 0.75f).y + at(p, 0.75f, 0.75f).z < 1);
        for (const float x : {0.45f, 0.55f}) CHECK(at(p, x, 0.25f).y > 250); // white, across both
        s.each = [](render::RenderWorld& w) { w.colorFilter = std::array<vec3, 3>{vec3{0, 0, 0}, vec3{0, 1, 0}, vec3{0, 0, 1}}; }; // no red
        CHECK(at(s.run(2, flat), 0.2f, 0.5f).x < 30);
    }
}

TEST_CASE("fixed resolution: black bars around the picture, and turned art in large pixels when it's drawn small (TODO 9.10, D-458)") {
    Show s;
    REQUIRE(s.ok);
    patch(s, {0, 0}, {40, 40}, {1, 0, 0}); // behind all of it
    patch(s, {0, 0}, {1.2f, 1.2f}, {0, 0, 1});
    for (const scene::EntityId id : s.scene.all())
        if (const scene::Shape2D* r = s.scene.get<scene::Shape2D>(id); r && r->size.x < 2) s.scene.transform(id).rotation = math::quat::fromAxisAngle({0, 0, 1}, 0.5f);
    scene::CameraComponent& c = s.camera({0, 0, 3}, Mode::Orthographic2D, "");
    c.pixelsPerUnit = 16;
    c.resolution = {40, 20}; // three times in 128 pixels: 120 x 60, from (4, 34) on
    const auto inside = [](u32 x, u32 y) { return x >= 4 && x < 124 && y >= 34 && y < 94; };
    for (const bool small : {false, true}) {
        CAPTURE(small);
        c.drawSmall = small;
        const auto p = s.run(3, true);
        u32 bars = 0, uneven = 0;
        for (u32 y = 0; y < kSide; ++y)
            for (u32 x = 0; x < kSide; ++x) {
                const auto& here = p[usize{y} * kSide + x];
                if (inside(x, y) == (here[0] + here[1] + here[2] < 8)) ++bars;
                if (!inside(x, y)) continue;
                const u32 bx = 4 + (x - 4) / 3 * 3, by = 34 + (y - 34) / 3 * 3; // its large pixel's corner
                if (const auto& first = p[usize{by} * kSide + bx]; first[0] != here[0] || first[2] != here[2]) ++uneven;
            }
        CHECK(bars == 0);
        CHECK((uneven == 0) == small); // the turned square's edges
        CHECK(at(p, 0.5f, 0.5f).z > 240);
    }
}
