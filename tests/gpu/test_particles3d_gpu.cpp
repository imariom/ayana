// GPU particles in 3D (TODO 4.12, D-287), on every backend: emitted and moved on the GPU, bounced off what the camera
// saw, lit by the sun, and drawn among see-through meshes by how far they are.
#include <ayana/render/Camera.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <vector>

using namespace ayana;
using math::vec3;

namespace {

struct Picture {
    u32 w = 0, h = 0;
    std::vector<std::array<u8, 4>> p; // BGRA
    int red(u32 x, u32 y) const { return p[usize{y} * w + x][2]; }
    int bright(u32 x, u32 y) const { return int{p[usize{y} * w + x][0]} + p[usize{y} * w + x][1] + p[usize{y} * w + x][2]; }
};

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
        world.sun.intensity = 0.0f;
        world.skyAmbient = world.groundAmbient = {0.0f, 0.0f, 0.0f};
        camera.position = {0, 1, 8};
        camera.lookAt({0, 1, 0});
    }
    ~Stage() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    // `frames` frames of `dt`, the emitters moved on each: the last one's picture.
    Picture run(int frames, float dt = 1.0f / 60.0f, u32 w = 128, u32 h = 128) {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        for (int f = 0; f < frames; ++f) {
            for (render::ParticleDraw3D& e : world.particles3D) { // what Scene::update does
                e.dt = dt;
                e.spawn = std::min<u32>(static_cast<u32>(e.speed.y > 0 ? rate * dt : 0), e.maxParticles);
                if (f == 0) e.spawn = std::min(e.maxParticles, burst + e.spawn);
                e.head = (e.head + previous) % e.maxParticles;
                e.emitted += previous;
                previous = e.spawn;
            }
            d.beginFrame();
            rhi::CommandList* cmd = d.beginCommandList();
            renderer.render(*cmd, world, camera, target, w, h);
            if (f == frames - 1) cmd->copyTextureToBuffer(target, back, 0);
            d.submit(cmd);
            d.endFrame();
        }
        d.waitIdle();
        Picture out{w, h, std::vector<std::array<u8, 4>>(usize{w} * h)};
        std::memcpy(out.p.data(), d.mappedPointer(back), out.p.size() * 4);
        d.destroy(back);
        d.destroy(target);
        return out;
    }
    float rate = 0.0f;
    u32 burst = 0, previous = 0;

    std::array<u32, 2> at(vec3 p, u32 w = 128, u32 h = 128) const {
        const math::vec4 c = camera.projection(static_cast<float>(w) / static_cast<float>(h)) * camera.view() * math::vec4(p, 1.0f);
        const float x = (c.x / c.w * 0.5f + 0.5f) * static_cast<float>(w), y = (0.5f - c.y / c.w * 0.5f) * static_cast<float>(h);
        return {static_cast<u32>(std::clamp(x, 0.0f, static_cast<float>(w - 1))), static_cast<u32>(std::clamp(y, 0.0f, static_cast<float>(h - 1)))};
    }
};

render::ParticleDraw3D emitter(u64 id, vec3 at) {
    render::ParticleDraw3D e;
    e.id = id;
    e.model = math::translation(at);
    e.maxParticles = 100000;
    e.shape = 1;
    e.spawnSize = {0.5f, 0.5f, 0.5f};
    e.lifetime = {100.0f, 100.0f}; // they stay for the test
    e.speed = {0.0f, 0.0f};
    e.gravity = {0, 0, 0};
    e.startColor = e.endColor = {1, 1, 1, 1};
    e.startSize = e.endSize = 0.05f;
    return e;
}

i64 sum(const Picture& p, u32 x0, u32 y0, u32 x1, u32 y1) {
    i64 s = 0;
    for (u32 y = y0; y <= y1; ++y)
        for (u32 x = x0; x <= x1; ++x) s += p.bright(x, y);
    return s;
}

} // namespace

TEST_CASE("3D particles: a hundred thousand are emitted and drawn on the GPU (TODO 4.12, D-287)") {
    Stage s;
    REQUIRE(s.ok);
    s.world.particles3D.push_back(emitter(1, {0, 1, 0}));
    s.burst = 100000; // all at once
    const Picture p = s.run(2);
    const auto c = s.at({0, 1, 0});
    CHECK(p.bright(c[0], c[1]) > 300); // the middle of the ball of them is white
    const auto out = s.at({1.5f, 1, 0});
    CHECK(p.bright(out[0], out[1]) < 10); // and nothing outside its radius
    // A new generation starts afresh: nothing until it emits.
    s.world.particles3D[0].generation = 1;
    s.burst = 0;
    s.previous = 0;
    CHECK(s.run(1).bright(c[0], c[1]) < 10);
}

TEST_CASE("3D particles fall onto a floor and bounce off what the camera sees, or pass through without collide") {
    const auto onFloor = [](bool collide) {
        Stage s;
        REQUIRE(s.ok);
        s.camera.position = {0, 0.6f, 6};
        s.camera.lookAt({0, 0, 0});
        s.world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::translation({0, -0.5f, 0}) * math::scaling({8, 1, 8}),
                                 .material = {.baseColor = {0.02f, 0.02f, 0.02f}, .roughness = 1}, .id = 9});
        render::ParticleDraw3D e = emitter(1, {0, 1.5f, 0});
        e.maxParticles = 20000;
        e.gravity = {0, -9.8f, 0};
        e.collide = collide;
        e.bounce = 0.0f;
        e.startSize = e.endSize = 0.04f;
        s.world.particles3D.push_back(e);
        s.burst = 20000;
        const Picture p = s.run(90); // 1.5 s: long enough to land
        const auto a = s.at({-0.5f, 0.03f, 0}), b = s.at({0.5f, 0.03f, 0});
        return sum(p, a[0], a[1] - 2, b[0], a[1] + 1); // a band just above the floor's top
    };
    const i64 resting = onFloor(true), through = onFloor(false);
    CHECK(resting > 2000);
    CHECK(resting > through * 5);
}

TEST_CASE("3D particles are lit by the sun when lit, and sort with see-through meshes by distance") {
    Stage s;
    REQUIRE(s.ok);
    render::ParticleDraw3D e = emitter(1, {0, 1, 0});
    e.blend = render::SpriteBlend::Alpha;
    e.lit = true;
    e.startSize = e.endSize = 0.08f;
    s.world.particles3D.push_back(e);
    s.burst = 100000;
    const auto c = s.at({0, 1, 0});
    const int dark = s.run(2).bright(c[0], c[1]);
    s.world.sun = {.direction = math::normalize(vec3{0, -0.3f, -1}), .color = {1, 1, 1}, .intensity = 3.0f};
    s.world.skyAmbient = s.world.groundAmbient = {0.3f, 0.3f, 0.3f};
    const int lit = s.run(1).bright(c[0], c[1]);
    CHECK(lit > dark + 100);

    // A red glass pane: particles behind it are drawn first and tinted; in front, after it.
    render::GpuMaterial glass;
    glass.asset.blend = render::MaterialBlend::Transparent;
    glass.asset.opacity = 0.7f;
    glass.asset.baseColor = {1.0f, 0.0f, 0.0f};
    glass.asset.roughness = 1.0f;
    s.world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::translation({0, 1, 1.5f}) * math::scaling({3, 3, 0.05f}), .gpuMaterial = &glass, .id = 5});
    s.world.particles3D[0].blend = render::SpriteBlend::Alpha; // green and solid: not added up to white
    s.world.particles3D[0].lit = false;
    s.world.particles3D[0].startColor = s.world.particles3D[0].endColor = {0, 1, 0, 1};
    s.world.particles3D[0].model = math::translation({0, 1, 0}); // behind the glass
    const Picture behind = s.run(1);
    s.world.particles3D[0].model = math::translation({0, 1, 3}); // in front of it
    s.world.particles3D[0].generation = 2;
    s.previous = 0;
    const Picture front = s.run(2);
    const auto cb = s.at({0, 1, 0}), cf = s.at({0, 1, 3});
    // In front, green over the red glass; behind, the glass drawn over them turns them red.
    const auto green = [](const Picture& p, std::array<u32, 2> at) { return p.p[usize{at[1]} * p.w + at[0]][1]; };
    CHECK(green(front, cf) > 200);
    CHECK(front.red(cf[0], cf[1]) < 30);
    CHECK(behind.red(cb[0], cb[1]) > green(behind, cb));
}

#include <chrono>

TEST_CASE("3D particles: a hundred thousand, moving, within a 60 fps frame (TODO 4.12)" * doctest::skip()) {
    // Timing means something only on the reference Mac: run with -tc="*hundred thousand, moving*" --no-skip.
    Stage s;
    REQUIRE(s.ok);
    render::ParticleDraw3D e = emitter(1, {0, 1, 0});
    e.speed = {0.5f, 2.0f};
    e.gravity = {0, -1, 0};
    e.lifetime = {1.0f, 2.0f};
    e.collide = true;
    s.world.particles3D.push_back(e);
    s.burst = 100000;
    s.rate = 70000; // as many born each second as die
    s.run(10, 1.0f / 60.0f, 1280, 720); // warm up
    const auto start = std::chrono::steady_clock::now();
    s.run(120, 1.0f / 60.0f, 1280, 720);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 120.0;
    MESSAGE("100,000 particles: " << ms << " ms a frame (with the frame's own work)");
    CHECK(ms < 16.6);
}
