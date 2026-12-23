// 2D global illumination (TODO 4.22, D-297), on every backend: an emissive sprite lights the floor around it, more near
// than far, not through a wall, and a wall that the direct light falls on gives back its color.
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace ayana;
using math::vec2;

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

rhi::TextureHandle solid(rhi::Device& device, u8 r, u8 g, u8 b) {
    const std::array<u8, 4> px = {r, g, b, 255};
    return device.createTexture({.width = 1, .height = 1, .format = rhi::Format::RGBA8UnormSrgb, .usage = rhi::TextureUsage::Sampled, .initialData = px.data()});
}

struct Picture {
    u32 w = 0;
    std::vector<u8> bgra;
    std::array<int, 3> at(u32 x, u32 y) const {
        const usize i = (usize{y} * w + x) * 4;
        return {bgra[i + 2], bgra[i + 1], bgra[i + 0]};
    }
    int bright(u32 x, u32 y) const {
        const auto c = at(x, y);
        return c[0] + c[1] + c[2];
    }
};

Picture draw2D(Gpu& gpu, const render::RenderWorld& world, const render::Camera2D& camera, u32 w, u32 h, int frames = 2) {
    rhi::Device& d = *gpu.device;
    const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
    const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
    for (int f = 0; f < frames; ++f) {
        d.beginFrame();
        rhi::CommandList* cmd = d.beginCommandList();
        gpu.renderer.render2D(*cmd, world, camera, target, w, h, 1.0f);
        if (f == frames - 1) cmd->copyTextureToBuffer(target, back, 0);
        d.submit(cmd);
        d.endFrame();
    }
    d.waitIdle();
    const auto* src = static_cast<const u8*>(d.mappedPointer(back));
    Picture out{w, std::vector<u8>(src, src + usize{w} * h * 4)};
    d.destroy(back);
    d.destroy(target);
    return out;
}

// A dark cave: a white floor over all of it, a crystal glowing cyan in the middle; 10 pixels a unit, x -16..16, y -8..8.
struct Cave {
    render::RenderWorld world;
    render::Camera2D camera;
    rhi::TextureHandle white, cyan, red;
    explicit Cave(rhi::Device& d) {
        white = solid(d, 255, 255, 255);
        cyan = solid(d, 60, 255, 230);
        red = solid(d, 255, 40, 30);
        camera.pixelPerfect = false;
        camera.zoom = 10.0f;
        world.drawGrid = false;
        world.clearColor = {0, 0, 0};
        world.ambient2D = {0.0f, 0.0f, 0.0f}; // no light but what it makes
        world.sprites.push_back({.texture = white, .center = {0, 0}, .size = {40, 20}, .order = 0});
        world.sprites.push_back({.texture = cyan, .center = {0, 0}, .size = {1.2f, 1.2f}, .order = 2, .emissive = 1.0f});
        world.globalLight2D = {.enabled = true, .intensity = 4.0f, .bounce = 0.8f};
    }
    void wall(vec2 low, vec2 high) { // a shadow caster, and what's drawn there
        world.occluders2D.insert(world.occluders2D.end(), {low, {high.x, low.y}, high, low, high, {low.x, high.y}});
        world.sprites.push_back({.texture = red, .center = (low + high) * 0.5f, .size = high - low, .order = 1});
    }
};

} // namespace

TEST_CASE("2D global illumination: a glowing sprite lights the floor around it, more near than far") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    Cave cave(*gpu.device);
    const Picture lit = draw2D(gpu, cave.world, cave.camera, 320, 160);
    cave.world.globalLight2D.enabled = false;
    const Picture dark = draw2D(gpu, cave.world, cave.camera, 320, 160);
    // The floor 2 units right of the crystal, and 10.
    const int near = lit.bright(180, 80), far = lit.bright(260, 80);
    CAPTURE(near);
    CAPTURE(far);
    CHECK(dark.bright(180, 80) < 10); // no light at all without it
    CHECK(near > 60);
    CHECK(near > far * 1.3); // less further off (on the screen, after the tone curve, which squeezes what's bright)
    CHECK(far > 20);
    const auto tint = lit.at(180, 80);
    CHECK(tint[1] > tint[0]); // the crystal's cyan
}

TEST_CASE("2D global illumination: not through a wall") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    Cave cave(*gpu.device);
    cave.wall({3.0f, -8.0f}, {3.6f, 8.0f}); // right of the crystal, floor to ceiling
    cave.world.globalLight2D.bounce = 0.0f; // the crystal's light alone
    const Picture lit = draw2D(gpu, cave.world, cave.camera, 320, 160);
    const int open = lit.bright(110, 80), behind = lit.bright(210, 80); // 5 units left and right
    CAPTURE(open);
    CAPTURE(behind);
    CHECK(open > 30);
    CHECK(behind < open / 4);
}

TEST_CASE("2D global illumination: light bounces once off a lit wall, in its color") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    Cave cave(*gpu.device);
    cave.world.sprites.pop_back(); // no crystal: a lamp on a red wall, and the floor beside it out of the lamp's reach
    cave.wall({-12.0f, -8.0f}, {-11.0f, 8.0f});
    cave.world.lights2D.push_back({.center = {-13.5f, 0}, .radius = 2.6f, .falloff = 1.0f, .color = {3, 3, 3}});
    cave.world.globalLight2D.bounce = 1.0f;
    const Picture lit = draw2D(gpu, cave.world, cave.camera, 320, 160);
    cave.world.globalLight2D.enabled = false;
    const Picture direct = draw2D(gpu, cave.world, cave.camera, 320, 160);
    // Right of the wall, 2 units on: the lamp can't reach (it's behind the wall, and out of range).
    const auto bounced = lit.at(65, 80), none = direct.at(65, 80);
    CAPTURE(bounced);
    CAPTURE(none);
    CHECK(none[0] + none[1] + none[2] < 10);
    CHECK(bounced[0] > 25);
    CHECK(bounced[0] > bounced[1] * 2); // red, as the wall is
}

#include <chrono>

TEST_CASE("2D global illumination: within 2 ms at 1080p (TODO 4.22)" * doctest::skip()) {
    // Timing means something only on the reference Mac: run with -tc="*within 2 ms at 1080p*" --no-skip.
    Gpu gpu;
    REQUIRE(gpu.ok);
    Cave cave(*gpu.device);
    for (int i = 0; i < 12; ++i) cave.wall({-15.0f + static_cast<float>(i) * 2.6f, -8.0f}, {-14.4f + static_cast<float>(i) * 2.6f, -2.0f + static_cast<float>(i % 3)});
    cave.camera.zoom = 60.0f; // the same cave across 1920 x 1080
    gpu.device->setTimings(true);
    draw2D(gpu, cave.world, cave.camera, 1920, 1080, 10);
    double sum = 0.0;
    int frames = 0;
    std::map<std::string, double> each;
    for (int f = 0; f < 30; ++f) {
        draw2D(gpu, cave.world, cave.camera, 1920, 1080, 1);
        double gi = 0.0;
        for (const rhi::GpuPassTime& p : gpu.device->gpuTimes().passes)
            if (std::string_view(p.name).starts_with("Gi2D")) {
                gi += p.ms;
                each[p.name] += p.ms / 30.0;
            }
        sum += gi;
        ++frames;
    }
    std::string parts;
    for (const auto& [name, ms] : each) parts += name + " " + std::to_string(ms).substr(0, 5) + ", ";
    MESSAGE("2D global illumination at 1920 x 1080: " << sum / frames << " ms a frame on the GPU (" << parts << ")");
    CHECK(sum / frames < 2.0);
}
