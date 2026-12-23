// Cloth (TODO 4.17, D-292), on every backend: a sheet drawn where its points are, seen from both sides, and moved when
// they move.
#include <ayana/render/Camera.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <cstring>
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
        rhi::Device& d = *device;
        constexpr u32 w = 64, h = 64;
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
        std::array<u8, 4> px{};
        std::memcpy(px.data(), static_cast<const u8*>(d.mappedPointer(back)) + (u64{h / 2} * w + w / 2) * 4, 4);
        d.destroy(back);
        d.destroy(target);
        return px;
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
