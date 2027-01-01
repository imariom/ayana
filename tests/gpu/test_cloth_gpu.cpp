// Cloth (TODO 4.17, D-292), on every backend: a sheet drawn where its points are, seen from both sides, and moved when
// they move.
#include "../AnimatedModel.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/render/Camera.h>
#include <ayana/render/ClothMesh.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/ModelCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <ayana/scene/ClothShape.h>
#include <ayana/scene/Scene.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <memory>
#include <vector>

using namespace ayana;
using math::vec3;

namespace {
struct Stage {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    render::RenderWorld world;
    render::Camera camera;
    bool ok = false;
    Stage() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        ok = backend && (device = rhi::createDevice(*backend)) && renderer.init(*device, rhi::Format::BGRA8Unorm);
        world.drawGrid = world.drawSky = false;
        world.clearColor = {0.0f, 0.0f, 0.0f};
        world.sun.direction = math::normalize(vec3{0.2f, -1.0f, -0.4f});
        world.skyAmbient = world.groundAmbient = {0.5f, 0.5f, 0.5f};
    }
    ~Stage() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;
    // BGRA of the middle pixel.
    std::array<u8, 4> middle() {
        draw();
        return picture[usize{h / 2} * w + w / 2];
    }
    // And of where a place in the world is seen.
    std::array<u8, 4> at(vec3 place) const {
        const math::vec4 p = camera.projection(1.0f) * camera.view() * math::vec4(place, 1.0f);
        const float x = (p.x / p.w * 0.5f + 0.5f) * static_cast<float>(w), y = (0.5f - p.y / p.w * 0.5f) * static_cast<float>(h);
        return picture[static_cast<usize>(std::clamp(y, 0.0f, static_cast<float>(h - 1))) * w + static_cast<usize>(std::clamp(x, 0.0f, static_cast<float>(w - 1)))];
    }
    static constexpr u32 w = 128, h = 128;
    std::vector<std::array<u8, 4>> picture;
    void draw() {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        for (int f = 0; f < 3; ++f) {
            d.beginFrame();
            rhi::CommandList* cmd = d.beginCommandList();
            renderer.render(*cmd, world, camera, target, w, h);
            if (f == 2) cmd->copyTextureToBuffer(target, back, 0);
            d.submit(cmd);
            d.endFrame();
        }
        d.waitIdle();
        picture.resize(usize{w} * h);
        std::memcpy(picture.data(), d.mappedPointer(back), picture.size() * 4);
        d.destroy(back);
        d.destroy(target);
    }
};

// A sheet of 2 x 2 units facing +Z at z = `z`, its middle at the origin.
render::ClothDraw sheet(float z) {
    render::ClothDraw c;
    c.id = 7;
    c.columns = 5;
    c.rows = 5;
    c.material.baseColor = {0.9f, 0.1f, 0.1f};
    for (u32 j = 0; j < 5; ++j)
        for (u32 i = 0; i < 5; ++i) c.points.push_back({-1.0f + 0.5f * static_cast<float>(i), 1.0f - 0.5f * static_cast<float>(j), z});
    return c;
}
bool red(std::array<u8, 4> bgra) { return bgra[2] > 60 && bgra[2] > bgra[1] * 2 && bgra[2] > bgra[0] * 2; }
} // namespace

TEST_CASE("cloth: drawn where its points are, from both sides") {
    Stage s;
    REQUIRE(s.ok);
    s.world.cloths.push_back(sheet(0.0f));
    s.camera.position = {0, 0, 4};
    s.camera.lookAt({0, 0, 0});
    CHECK(red(s.middle()));
    s.camera.position = {0, 0, -4}; // from behind
    s.camera.lookAt({0, 0, 0});
    CHECK(red(s.middle()));
    // Its points moved away: nothing there now.
    s.world.cloths[0] = sheet(0.0f);
    for (vec3& p : s.world.cloths[0].points) p.x += 5.0f;
    const auto gone = s.middle();
    CHECK(gone[0] + gone[1] + gone[2] < 10);
}

TEST_CASE("broken pieces (D-293): meshes made while the game runs, drawn where their pieces are") {
    Stage s;
    REQUIRE(s.ok);
    // Two pieces of a box, each half of it, made here as a broken object's are.
    render::MeshData left = render::makeCube(), right = render::makeCube();
    for (render::Vertex& v : left.vertices) v.position = {v.position.x * 0.5f - 0.25f, v.position.y, v.position.z};
    for (render::Vertex& v : right.vertices) v.position = {v.position.x * 0.5f + 0.25f, v.position.y, v.position.z};
    for (const auto& [mesh, key] : {std::pair{&left, 1}, std::pair{&right, 2}}) {
        render::DrawItem d;
        d.shape = mesh;
        d.shapeKey = static_cast<u64>(key);
        d.material.baseColor = {0.1f, 0.8f, 0.1f};
        s.world.draws.push_back(d);
    }
    s.camera.position = {0, 0, 4};
    s.camera.lookAt({0, 0, 0});
    const auto both = s.middle();
    CHECK(both[1] > 60);
    CHECK(both[1] > both[2] * 2);
    s.world.draws[0].model = math::translation({-3, 0, 0}); // both moved away: nothing in the middle
    s.world.draws[1].model = math::translation({3, 0, 0});
    const auto none = s.middle();
    CHECK(none[0] + none[1] + none[2] < 10);
}

TEST_CASE("water's foam (D-443): along a shore under the water, round what stands in it, where it was left, and nowhere else") {
    Stage s;
    REQUIRE(s.ok);
    // Water at height 0, 8 units across, seen from above, over a slope that comes out of it at x = 2.
    render::ClothDraw water;
    water.id = 9;
    water.columns = water.rows = 33;
    water.material.baseColor = {0.02f, 0.05f, 0.08f};
    water.opacity = 0.8f;
    for (u32 j = 0; j < 33; ++j)
        for (u32 i = 0; i < 33; ++i) water.points.push_back({-4.0f + 0.25f * static_cast<float>(i), 0.0f, -4.0f + 0.25f * static_cast<float>(j)});
    render::DrawItem ground;
    ground.mesh = render::MeshId::Cube;
    ground.model = math::translation({2, 0, 0}) * math::rotation(math::quat::fromAxisAngle({0, 0, 1}, math::radians(30.0f))) * math::translation({0, -0.5f, 0}) * math::scaling({20, 1, 20});
    ground.material.baseColor = {0.02f, 0.02f, 0.02f};
    s.world.draws.push_back(ground);
    s.camera.position = {0, 9, 0.01f};
    s.camera.lookAt({0, 0, 0});
    // How bright a strip of the picture is, from one x of the world to another.
    const auto strip = [&](float from, float to) {
        double sum = 0;
        int n = 0;
        for (float x = from; x < to; x += 0.1f)
            for (float z = -2; z < 2; z += 0.1f) {
                sum += s.at({x, 0, z})[1];
                ++n;
            }
        return sum / n;
    };
    s.world.cloths = {water};
    s.draw();
    const double plain = strip(-3, -1), shoreBefore = strip(1.2f, 1.9f);
    water.foam = 1.0f;
    water.foamWidth = 0.8f;
    water.foamAt.assign(water.points.size(), {0, 0});
    s.world.cloths = {water};
    s.draw();
    CHECK(strip(-3, -1) == doctest::Approx(plain).epsilon(0.02)); // deep water stays as it was
    CHECK(strip(1.2f, 1.9f) > shoreBefore + 25);
    // Left by something, on the left; nowhere else.
    for (u32 j = 0; j < 33; ++j)
        for (u32 i = 0; i < 8; ++i) water.foamAt[usize{j} * 33 + i].x = 0.9f;
    s.world.cloths = {water};
    s.draw();
    CHECK(strip(-3.6f, -2.6f) > plain + 40);
    CHECK(strip(-1.5f, -0.5f) == doctest::Approx(plain).epsilon(0.05));
}

TEST_CASE("cloth from a mesh (D-462): each of its looks has its own material, and a cut opens where its points part") {
    Stage s;
    REQUIRE(s.ok);
    const scene::Cloth grid{.size = {2, 2}, .columns = 9, .rows = 9};
    render::ClothMesh mesh = scene::clothSheet(grid);
    const auto half = static_cast<u32>(mesh.indices.size() / 2); // the upper rows red, the lower ones blue
    mesh.looks = {{.material = 0, .first = 0, .count = half}, {.material = 1, .first = half, .count = half}};
    render::GpuMaterial red2, blue;
    red2.asset.baseColor = {0.9f, 0.05f, 0.05f};
    blue.asset.baseColor = {0.05f, 0.05f, 0.9f};
    render::ClothDraw c;
    c.id = 11;
    c.looks = {&red2, &blue};
    c.points = mesh.rest;
    for (vec3& p : c.points) p.y += 1.0f; // its middle at the origin
    c.mesh = std::make_shared<const render::ClothMesh>(mesh);
    s.camera.position = {0, 0, 4};
    s.camera.lookAt({0, 0, 0});
    const auto isBlue = [](std::array<u8, 4> v) { return v[0] > 60 && v[0] > v[1] * 2 && v[0] > v[2] * 2; };
    const auto dark = [](std::array<u8, 4> v) { return v[0] + v[1] + v[2] < 20; };
    for (const bool behind : {false, true}) {
        s.camera.position = {0, 0, behind ? -4.0f : 4.0f};
        s.camera.lookAt({0, 0, 0});
        s.world.cloths = {c};
        s.draw();
        CHECK(red(s.at({0.3f, 0.5f, 0})));
        CHECK(isBlue(s.at({0.3f, -0.5f, 0})));
    }
    std::vector<u32> copies;
    REQUIRE(scene::cutCloth(mesh, c.points, {-0.02f, 1.5f, 0.1f}, {0.02f, -1.5f, -0.1f}, copies));
    for (const u32 from : copies) c.points.push_back(vec3(c.points[from]));
    std::vector<bool> left(mesh.rest.size(), false);
    left[0] = true;
    left = scene::clothHeld(mesh, left);
    for (usize i = 0; i < left.size(); ++i) c.points[i].x += left[i] ? -0.5f : 0.5f;
    c.mesh = std::make_shared<const render::ClothMesh>(mesh);
    s.world.cloths = {c};
    s.draw();
    CHECK(dark(s.at({0, 0.5f, 0})));
    CHECK(dark(s.at({0, -0.5f, 0})));
    CHECK(red(s.at({0.8f, 0.5f, 0})));
    CHECK(red(s.at({-0.8f, 0.5f, 0})));
    CHECK(isBlue(s.at({-0.8f, -0.5f, 0})));
    c.points.resize(3); // not its mesh's: it isn't drawn
    s.world.cloths = {c};
    s.draw();
    CHECK(dark(s.at({0.8f, 0.5f, 0})));
}

TEST_CASE("cloth worn by a character (D-462): drawn once, as cloth, where its skin has it") {
    Stage s;
    REQUIRE(s.ok);
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "ayana_worn_cloth";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    writeAnimatedModel(dir / "column.gltf");
    {
        assets::AssetDatabase db;
        db.open(dir);
        render::ModelCache models;
        models.init(*s.device, db);
        scene::Scene scene;
        const scene::EntityId body = scene.create("Body");
        scene.set(body, scene::MeshRenderer{.model = "column.gltf"});
        scene.set<scene::Animator3D>(body, {});
        const scene::EntityId hat = scene.create("Cloth", body);
        scene.set<scene::Cloth>(hat, {.part = "Hat"});
        s.camera.position = {0, 2, 8};
        s.camera.lookAt({0, 2, 0});
        const auto lit = [](std::array<u8, 4> v) { return v[2] > 40; };
        const auto gather = [&] {
            scene.buildRenderWorld(s.world, nullptr, &models);
            s.world.drawGrid = s.world.drawSky = false;
            s.world.environment.fogDensity = 0.0f;
            s.world.skyAmbient = s.world.groundAmbient = {1, 1, 1};
            s.draw();
        };
        const auto drawn = [&] {
            u32 n = 0;
            for (const render::DrawItem& d : s.world.draws)
                if (d.gpuMesh) n += d.gpuMesh->indexCount;
            return n;
        };
        gather();
        REQUIRE(s.world.cloths.size() == 1);
        CHECK(s.world.cloths[0].points.size() == 5);
        CHECK(drawn() == 12 * 8 * 6); // the column alone
        CHECK(lit(s.at({0, 3.4f, 0}))); // and the hat is there
        CHECK(lit(s.at({0, 1.5f, 0})));
        scene.get<scene::Cloth>(hat)->enabled = false; // then it's the character's own again
        gather();
        CHECK(s.world.cloths.empty());
        CHECK(drawn() == 12 * 8 * 6 + 18);
        CHECK(lit(s.at({0, 3.4f, 0})));
        *scene.get<scene::Cloth>(hat) = {.part = "Nothing"}; // no such part: nothing's missing
        gather();
        CHECK(s.world.cloths.empty());
        CHECK(drawn() == 12 * 8 * 6 + 18);
        *scene.get<scene::Cloth>(hat) = {.model = "column.gltf", .part = "Hat"}; // a model of its own, beside the character's
        scene.transform(hat).position = {1.5f, 1, 0};
        gather();
        REQUIRE(s.world.cloths.size() == 1);
        CHECK(drawn() == 12 * 8 * 6 + 18);
        CHECK(lit(s.at({1.5f, 1.3f, 0})));
        s.device->waitIdle();
        models.shutdown();
    }
    std::filesystem::remove_all(dir);
}
