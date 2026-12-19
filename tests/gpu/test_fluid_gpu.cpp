// Fluids (TODO 4.19, D-294), on every backend: particles poured into a basin, moved on the GPU, drawn as a surface.
#include <ayana/render/Camera.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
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
        world.sun.direction = math::normalize(vec3{0.3f, -1.0f, -0.4f});
        camera.position = {0, 1.5f, 4};
        camera.lookAt({0, 0.4f, 0});
    }
    ~Stage() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;
    render::FluidDraw fluid(u32 max, float rate, u32& active, float dt) {
        render::FluidDraw f;
        f.id = 9;
        f.generation = 1;
        f.low = {-1, 0, -1};
        f.high = {1, 2.2f, 1};
        f.spout = {-0.3f, 1.9f, 0.2f};
        f.velocity = {0.8f, -3.0f, 0};
        f.spoutRadius = 0.18f;
        f.maxParticles = max;
        f.rim = 1.2f;
        f.radius = 0.018f;
        f.dt = dt;
        f.emit = std::min(static_cast<u32>(rate * dt), max - active);
        active += f.emit;
        f.active = active;
        return f;
    }
    // BGRA of a pixel.
    std::vector<std::array<u8, 4>> run(int frames, const std::function<void()>& each, u32 w = 96, u32 h = 96) {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        for (int f = 0; f < frames; ++f) {
            each();
            d.beginFrame();
            rhi::CommandList* cmd = d.beginCommandList();
            renderer.render(*cmd, world, camera, target, w, h);
            if (f == frames - 1) cmd->copyTextureToBuffer(target, back, 0);
            d.submit(cmd);
            d.endFrame();
        }
        d.waitIdle();
        std::vector<std::array<u8, 4>> out(usize{w} * h);
        std::memcpy(out.data(), d.mappedPointer(back), out.size() * 4);
        d.destroy(back);
        d.destroy(target);
        return out;
    }
};
} // namespace

TEST_CASE("fluid: timing (TODO 4.19)" * doctest::skip()) {
    Stage s;
    REQUIRE(s.ok);
    s.device->setTimings(true);
    u32 active = 0;
    std::map<std::string, double> passes;
    int frames = 0;
    s.run(400, [&] {
        s.world.fluids = {s.fluid(50000, 8000, active, 1.0f / 60.0f)};
        for (const rhi::GpuPassTime& p : s.device->gpuTimes().passes) passes[p.name] += p.ms;
        ++frames;
    }, 1280, 720);
    std::string each;
    for (const auto& [name, ms] : passes) each += name + " " + std::to_string(ms / frames).substr(0, 6) + ", ";
    const render::RenderStats& st = s.renderer.stats();
    MESSAGE(active << " particles; on average " << each << "; inside " << st.fluidInside << ", top " << st.fluidTop << ", bottom " << st.fluidBottom);
}

TEST_CASE("fluid: poured particles fill the basin, stay in it and lie below its rim, drawn as a surface") {
    Stage s;
    REQUIRE(s.ok);
    u32 active = 0;
    const auto pixels = s.run(360, [&] { s.world.fluids = {s.fluid(6000, 3000, active, 1.0f / 60.0f)}; });
    const render::RenderStats& st = s.renderer.stats();
    CAPTURE(st.fluidParticles);
    CAPTURE(st.fluidInside);
    CAPTURE(st.fluidTop);
    CAPTURE(st.fluidBottom);
    CHECK(st.fluidParticles == 6000);
    CHECK(st.fluidBottom > -0.01f);              // on the floor, not through it
    CHECK(st.fluidInside >= st.fluidParticles * 9 / 10); // in the basin, below its rim
    // 6000 particles 0.036 apart are 0.28 cubic units: in a basin 2 x 2, about 7 cm deep. Settled: no higher than a few times that.
    CHECK(st.fluidTop < 0.5f);
    // And it shows, the water's color, where the basin is in the picture.
    usize blue = 0;
    for (const auto& p : pixels) blue += p[0] > 60 && p[0] > p[2] + 20;
    CHECK(blue > pixels.size() / 20);
}
