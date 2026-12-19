// Simulated pixel worlds (TODO 4.23, D-298), on every backend: the cells drawn as they are, and a chunk that changed
// copied in again on the next frame.
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <cstring>
#include <memory>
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
    const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
    const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
    d.beginFrame();
    rhi::CommandList* cmd = d.beginCommandList();
    gpu.renderer.render2D(*cmd, world, camera, target, w, h, 1.0f);
    cmd->copyTextureToBuffer(target, back, 0);
    d.submit(cmd);
    d.endFrame();
    d.waitIdle();
    const auto* src = static_cast<const u8*>(d.mappedPointer(back));
    std::vector<u8> out(src, src + usize{w} * h * 4);
    d.destroy(back);
    d.destroy(target);
    return out;
}

std::array<int, 3> rgb(const std::vector<u8>& bgra, u32 w, u32 x, u32 y) {
    const usize i = (usize{y} * w + x) * 4;
    return {bgra[i + 2], bgra[i + 1], bgra[i + 0]};
}

u32 rgba(u32 r, u32 g, u32 b) { return r | g << 8 | b << 16 | 255u << 24; }

} // namespace

TEST_CASE("pixel world: drawn as its cells are, and a changed chunk copied in on the next frame") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    // 128 x 128 cells: the bottom half red, the top half empty; on a blue background, 1 unit = 1 cell = 1 pixel.
    constexpr u32 n = 128;
    std::vector<u32> pixels(usize{n} * n, 0);
    for (u32 y = 64; y < n; ++y) // rows from the top: these are the bottom half
        for (u32 x = 0; x < n; ++x) pixels[usize{y} * n + x] = rgba(255, 0, 0);
    std::vector<u32> counts(4, 1); // 2 x 2 chunks
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0.0f, 0.0f, 1.0f};
    world.pixelWorlds.push_back({.id = 1, .generation = 1, .width = n, .height = n, .pixels = pixels.data(), .chunkCounts = counts.data(),
                                 .center = {64.0f, 64.0f}, .size = {128.0f, 128.0f}});
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 1.0f;
    cam.position = {64.0f, 64.0f};
    auto px = draw(gpu, world, cam, n, n);
    CHECK(rgb(px, n, 30, 100)[0] > 200); // the bottom (picture rows go down): red
    CHECK(rgb(px, n, 30, 30)[2] > 200);  // the top: empty, so the blue behind
    CHECK(rgb(px, n, 30, 30)[0] < 40);

    // A green blob in the top-left chunk (bottom-left of the picture is chunk 0: this is chunk 2), its count raised.
    for (u32 y = 10; y < 20; ++y)
        for (u32 x = 10; x < 20; ++x) pixels[usize{y} * n + x] = rgba(0, 255, 0);
    ++counts[2];
    px = draw(gpu, world, cam, n, n);
    CHECK(rgb(px, n, 15, 15)[1] > 200);
    CHECK(rgb(px, n, 15, 15)[0] < 40);
    CHECK(rgb(px, n, 30, 100)[0] > 200); // the rest as it was
}
