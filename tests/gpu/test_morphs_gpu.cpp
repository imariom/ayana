// Morph targets (TODO 9.7, D-454), on every backend: a model whose shape is changed looks like a mesh made that way by hand, and so do its shadows.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Import.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/ModelCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/render/TextureCache.h>
#include <ayana/rhi/Device.h>
#include <ayana/scene/Animation3D.h>
#include <ayana/scene/Scene.h>
#include <doctest/doctest.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace ayana;
namespace fs = std::filesystem;
using math::vec3;

namespace {
constexpr u32 kSide = 160;
using Picture = std::vector<std::array<u8, 4>>;

// The face of tests/gameplay/morphs in front of a wall, in the sun and by a lamp, both with shadows.
struct Show {
    fs::path dir = fs::temp_directory_path() / ("ayana-morphs-" + std::to_string(std::random_device{}()));
    std::unique_ptr<rhi::Device> device;
    assets::AssetDatabase db;
    render::TextureCache textures;
    render::ModelCache models;
    render::MaterialCache materials;
    render::Renderer renderer;
    render::RenderWorld world;
    scene::Scene scene;
    scene::EntityId face = scene::kNoEntity;
    render::GpuMesh byHand;
    rhi::TextureHandle target;
    rhi::BufferHandle back;
    bool ok = false;

    Show() {
        fs::create_directories(dir);
        fs::copy_file(fs::path(AYANA_SOURCE_DIR) / "tests/gameplay/morphs/project/Assets/Models/face.gltf", dir / "face.gltf");
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend || !(device = rhi::createDevice(*backend)) || !renderer.init(*device, rhi::Format::RGBA8Unorm) || !db.open(dir)) return;
        textures.init(*device, db);
        models.init(*device, db);
        materials.init(*device, db, &textures);
        target = device->createTexture({.width = kSide, .height = kSide, .format = rhi::Format::RGBA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        back = device->createBuffer({.size = u64{kSide} * kSide * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        face = scene.create("Face");
        scene.set<scene::MeshRenderer>(face).model = "face.gltf";
        ok = true;
    }
    ~Show() {
        if (device) {
            device->waitIdle();
            if (byHand.vertexBuffer) render::destroyMesh(*device, byHand);
            renderer.shutdown();
            materials.shutdown();
            models.shutdown();
            textures.shutdown();
            device->destroy(target);
            device->destroy(back);
            device->waitIdle();
        }
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    Show(const Show&) = delete;
    Show& operator=(const Show&) = delete;

    void frame(bool keep, bool hand = false) {
        device->beginFrame();
        rhi::CommandList* cmd = device->beginCommandList();
        scene.buildRenderWorld(world, &textures, &models, nullptr, nullptr, &materials);
        world.drawGrid = world.drawSky = world.occlusion = false;
        world.clearColor = {0, 0, 0};
        world.skyAmbient = world.groundAmbient = {0.2f, 0.2f, 0.2f};
        world.sun.direction = math::normalize(vec3{-0.5f, -0.3f, -1.0f});
        world.sun.shadows = true;
        world.lights.push_back({.position = {2, 1, 2.5f}, .range = 12, .color = {4, 4, 6}, .shadows = true, .id = 3});
        if (hand)
            for (render::DrawItem& d : world.draws) {
                d.gpuMesh = &byHand;
                d.morph = nullptr;
                d.firstJoint = -1;
            }
        world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::trs({0, 0, -1}, {}, {8, 8, 0.1f}), .material = {{0.6f, 0.6f, 0.6f}, 0.0f, 1.0f}});
        render::Camera camera;
        camera.position = {1.5f, 1.0f, 4.0f};
        camera.lookAt({0, 0, 0});
        renderer.render(*cmd, world, camera, target, kSide, kSide);
        if (keep) cmd->copyTextureToBuffer(target, back, 0);
        device->submit(cmd);
        device->endFrame();
    }
    Picture read() {
        device->waitIdle();
        Picture out(usize{kSide} * kSide);
        std::memcpy(out.data(), device->mappedPointer(back), out.size() * 4);
        return out;
    }
    Picture shown() {
        frame(true);
        return read();
    }
    // The same model with its vertices where these shapes put them, as a mesh that knows nothing of shapes.
    Picture made(const std::vector<float>& shapes) {
        const auto m = assets::importModel(dir / "face.gltf", {}, {}, nullptr, assets::ModelForm::Whole);
        REQUIRE(m);
        const assets::ModelMesh& mesh = m->meshes[0];
        std::vector<render::Vertex> vertices;
        for (const assets::ModelVertex& v : mesh.vertices) vertices.push_back({v.position, v.normal, v.uv});
        for (const assets::ShapeChange& c : mesh.changes)
            for (const auto& moved : c.moved) {
                vertices[moved.vertex].position += moved.position * shapes[c.shape];
                vertices[moved.vertex].normal += moved.normal * shapes[c.shape];
            }
        for (render::Vertex& v : vertices) v.normal = math::normalize(v.normal);
        device->waitIdle();
        if (byHand.vertexBuffer) render::destroyMesh(*device, byHand);
        byHand = render::uploadMesh(*device, vertices, mesh.indices, "by hand", mesh.tangents);
        frame(true, true);
        return read();
    }
};
usize differ(const Picture& a, const Picture& b) {
    usize n = 0;
    for (usize i = 0; i < a.size(); ++i)
        n += std::max({std::abs(a[i][0] - b[i][0]), std::abs(a[i][1] - b[i][1]), std::abs(a[i][2] - b[i][2])}) > 3;
    return n;
}
} // namespace

TEST_CASE("morph targets: a changed model looks as if it was made that way, its shadows too") {
    Show s;
    REQUIRE(s.ok);
    const Picture rest = s.shown();
    CHECK(differ(rest, s.made({0, 0.25f, 0})) <= 3); // as the file has it at rest

    s.scene.set<scene::MorphTargets>(s.face).values = {{"Wide", 1.0f}, {"Nose", 1.0f}, {"Unknown", 1.0f}};
    const Picture want = s.made({1, 1, 0});
    CHECK(differ(want, rest) > 500);
    CHECK(differ(s.shown(), want) <= 3);
    s.scene.get<scene::MorphTargets>(s.face)->enabled = false;
    CHECK(differ(s.shown(), rest) <= 3);
    s.scene.get<scene::MorphTargets>(s.face)->enabled = true;
    // Changed each frame, with several frames on the way at once.
    for (int i = 0; i < 9; ++i) {
        s.scene.get<scene::MorphTargets>(s.face)->values = {{"Wide", 0.1f * static_cast<float>(i)}, {"Nose", 0.3f}, {"Shape 1", 0.5f}};
        s.frame(false);
    }
    const Picture half = s.made({0.5f, 0.5f, 1});
    s.scene.get<scene::MorphTargets>(s.face)->values = {{"Wide", 0.5f}, {"Nose", 0.5f}, {"Shape 1", 1.0f}};
    CHECK(differ(s.shown(), half) <= 3);
    for (int i = 0; i < 5; ++i) s.frame(false); // as it is
    CHECK(differ(s.shown(), half) <= 3);
    // Two of them, each with a shape of its own, and one that goes.
    const scene::EntityId other = s.scene.create("Other");
    s.scene.set<scene::MeshRenderer>(other).model = "face.gltf";
    s.scene.set<scene::MorphTargets>(other).values = {{"Nose", 0.0f}};
    s.scene.transform(other).position = {0, 0, -40};
    CHECK(differ(s.shown(), half) <= 3);
    s.scene.destroy(other);
    CHECK(differ(s.shown(), half) <= 3);
    s.scene.get<scene::MorphTargets>(s.face)->values = {{"Nose", 0.0f}}; // as the vertices are
    CHECK(differ(s.shown(), s.made({0, 0, 0})) <= 3);
}

TEST_CASE("morph targets: a clip changes an animated model's shape, and its Morph Targets go over it") {
    Show s;
    REQUIRE(s.ok);
    scene::AnimatorSystem3D animators;
    animators.setAssets(&s.db);
    s.scene.set<scene::Animator3D>(s.face).clip = "Talk";
    (void)animators.update(s.scene, 0.5f);
    CHECK(differ(s.shown(), s.made({1, 0.25f, 0})) <= 3);
    s.scene.set<scene::MorphTargets>(s.face).values = {{"Nose", 1.0f}};
    CHECK(differ(s.shown(), s.made({1, 1, 0})) <= 3);
}
