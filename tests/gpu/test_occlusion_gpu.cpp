// Leaving out what's hidden (TODO 3.12, D-269): the picture stays the same, with much less drawn, on every backend.
#include <ayana/render/Camera.h>
#include <ayana/render/MaterialAsset.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

using namespace ayana;
using math::vec3;

namespace {

constexpr u32 kW = 320, kH = 180;
using Pixels = std::vector<std::array<u8, 4>>;

struct House {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    render::RenderWorld world;
    render::Camera camera;
    rhi::TextureHandle target;
    rhi::BufferHandle back;
    bool ok = false;

    House() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend || !(device = rhi::createDevice(*backend)) || !renderer.init(*device, rhi::Format::BGRA8Unorm)) return;
        target = device->createTexture({.width = kW, .height = kH, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        back = device->createBuffer({.size = u64{kW} * kH * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        world.drawGrid = false;
        world.sun.direction = math::normalize(vec3{-0.3f, -1.0f, -0.5f});
        ok = true;
    }
    ~House() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    House(const House&) = delete;
    House& operator=(const House&) = delete;

    void box(vec3 at, vec3 size, vec3 color, render::MeshId mesh = render::MeshId::Cube) {
        world.draws.push_back({.mesh = mesh, .model = math::trs(at, {}, size), .material = {.baseColor = color}});
    }
    // Rooms of 8 x 8, with a doorway in the middle of each wall between them, and things in each.
    void rooms(int across, int along) {
        const auto wall = [&](vec3 at, bool alongZ) {
            for (const float side : {-1.0f, 1.0f}) { // 3 wide on each side of a doorway of 2
                const float off = side * 2.5f;
                box(at + (alongZ ? vec3{0, 1.5f, off} : vec3{off, 1.5f, 0}), alongZ ? vec3{0.2f, 3, 3} : vec3{3, 3, 0.2f}, {0.7f, 0.7f, 0.6f});
            }
            box(at + vec3{0, 2.6f, 0}, alongZ ? vec3{0.2f, 0.8f, 2} : vec3{2, 0.8f, 0.2f}, {0.6f, 0.5f, 0.5f});
        };
        for (int x = 0; x <= across; ++x)
            for (int z = 0; z <= along; ++z) {
                const vec3 at{static_cast<float>(x) * 8, 0, static_cast<float>(z) * -8};
                if (z < along) wall(at + vec3{-4, 0, 0}, true);
                if (x < across) wall(at + vec3{0, 0, 4}, false);
                if (x == across || z == along) continue;
                box(at + vec3{0, -0.1f, 0}, {8, 0.2f, 8}, {0.4f, 0.4f, 0.45f});
                box(at + vec3{0, 3.1f, 0}, {8, 0.2f, 8}, {0.8f, 0.8f, 0.8f});
                for (int i = 0; i < 24; ++i) {
                    const float a = static_cast<float>(i) * 2.4f, r = 1.0f + static_cast<float>(i % 5) * 0.5f;
                    box(at + vec3{std::cos(a) * r, 0.3f + static_cast<float>(i % 3) * 0.6f, std::sin(a) * r}, {0.3f, 0.3f, 0.3f},
                        {static_cast<float>(i % 4) / 4, static_cast<float>(i % 7) / 7, static_cast<float>((x + z) % 3) / 3}, i % 2 ? render::MeshId::Sphere : render::MeshId::Cube);
                }
            }
    }
    Pixels draw(bool occlusion) {
        world.occlusion = occlusion;
        rhi::Device& d = *device;
        for (u32 i = 0; i <= rhi::kMaxFramesInFlight; ++i) { // what was hidden is known that many frames later
            d.beginFrame();
            rhi::CommandList* cmd = d.beginCommandList();
            renderer.render(*cmd, world, camera, target, kW, kH);
            cmd->copyTextureToBuffer(target, back, 0);
            d.submit(cmd);
            d.endFrame();
        }
        d.waitIdle();
        Pixels out(usize{kW} * kH);
        std::memcpy(out.data(), d.mappedPointer(back), out.size() * 4);
        return out;
    }
    // With smooth edges it takes a depth resolve that not every driver has: Linux's software one doesn't. Everything is drawn there, so the pictures are
    // compared all the same.
    bool culls() const { return !world.antiAlias || device->info().resolvesFurthest; }
    // Draws it both ways. Returns how many meshes were hidden, of those in view.
    std::pair<u32, u32> same() {
        const Pixels all = draw(false);
        CHECK(renderer.stats().meshesHidden == 0);
        const Pixels less = draw(true);
        usize differ = 0;
        for (usize i = 0; i < all.size(); ++i) differ += all[i] != less[i];
        CHECK(differ == 0);
        return {renderer.stats().meshesHidden, renderer.stats().meshes};
    }
};

} // namespace

TEST_CASE("occlusion: indoors most of it is hidden, and the picture is the same from everywhere") {
    House h;
    if (!h.ok) return;
    h.rooms(6, 6);
    h.camera.farPlane = 200;
    for (const bool smooth : {false, true}) {
        h.world.antiAlias = smooth;
        u32 hidden = 0, seen = 0;
        for (int i = 0; i < 40; ++i) { // through the rooms, looking about, past doorways and close to walls
            const float t = static_cast<float>(i) / 40.0f;
            h.camera.position = {20.0f + std::sin(t * 19.0f) * 13.0f, 0.4f + t * 2.2f, -20.0f + std::cos(t * 13.0f) * 14.0f};
            h.camera.turnTo(t * 25.0f, std::sin(t * 31.0f) * 0.5f);
            CAPTURE(i);
            const auto [gone, all] = h.same();
            hidden += gone;
            seen += all;
        }
        if (h.culls()) CHECK(hidden * 10 > seen * 6); // what's in view but behind walls
        else CHECK(hidden == 0);
    }
}

TEST_CASE("occlusion: flat views, a crowd of one mesh, and what isn't solid") {
    House h;
    if (!h.ok) return;
    // A wall before a block of 2000 balls, which go into one draw.
    for (int i = 0; i < 2000; ++i) h.box({static_cast<float>(i % 20) - 9.5f, static_cast<float>(i / 20 % 10) - 4.5f, -5.0f - static_cast<float>(i / 200)}, {0.5f, 0.5f, 0.5f}, {1, 0.5f, 0}, render::MeshId::Sphere);
    h.box({-3, 0, 0}, {12, 12, 0.5f}, {0.5f, 0.5f, 1});
    h.camera.position = {0, 0, 12};
    h.camera.lookAt({0, 0, 0});
    const auto [hidden, seen] = h.same();
    CHECK(hidden > 800);
    CHECK(hidden < seen);
    h.camera.orthoHeight = 14;
    CHECK(h.same().first > 800);
    h.camera.orthoHeight = 0;
    h.camera.position = {-3, 0, -0.5f}; // between them: nothing is in the way
    h.camera.lookAt({0, 0, -8});
    h.camera.nearPlane = 0.05f;
    CHECK(h.same().first < 2000);

    render::GpuMaterial glass;
    glass.asset.blend = render::MaterialBlend::Transparent;
    glass.asset.opacity = 0.3f;
    h.world.draws.back().gpuMaterial = &glass;
    h.camera.position = {0, 0, 12};
    h.camera.lookAt({0, 0, 0});
    (void)h.same();
    h.world.draws.resize(10); // too few to look
    CHECK(h.same().first == 0);
}

TEST_CASE("occlusion: what shows through slits thinner than a pixel is still there") {
    House h;
    if (!h.ok) return;
    for (int i = 0; i < 14; ++i) h.box({static_cast<float>(i) - 6.5f, 0, 0}, {0.985f + static_cast<float>(i % 5) * 0.0035f, 8, 0.1f}, {0.3f, 0.3f, 0.3f}); // boards, all but touching
    for (int i = 0; i < 60; ++i) h.box({static_cast<float>(i % 20) * 0.7f - 6.6f, static_cast<float>(i / 20) * 1.5f - 1.5f, -4}, {0.5f, 1.2f, 0.5f}, {1, 1, 1});
    for (const bool smooth : {false, true}) {
        h.world.antiAlias = smooth;
        u32 hidden = 0;
        for (int i = 0; i < 60; ++i) {
            const float t = static_cast<float>(i) / 60.0f;
            h.camera.position = {t * 5.0f - 2.5f, t - 0.5f, 3.5f + t * 6.0f};
            h.camera.turnTo(t * 0.3f - 0.15f, 0.0f);
            CAPTURE(i);
            hidden += h.same().first;
        }
        if (h.culls()) CHECK(hidden > 100);
        else CHECK(hidden == 0);
    }
}
