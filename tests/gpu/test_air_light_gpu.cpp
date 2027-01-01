// Particles and hair in the light (TODO 9.8, D-456), on every backend: lamps light them, what stands in the light darkens them, and they throw shadows.
#include <ayana/render/Camera.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace ayana;
using math::vec3;

namespace {

constexpr u32 kSize = 192;

struct Room {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    render::RenderWorld world;
    render::Camera camera;
    std::vector<std::array<u8, 4>> picture; // BGRA
    bool ok = false;

    Room() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        ok = backend && (device = rhi::createDevice(*backend)) && renderer.init(*device, rhi::Format::BGRA8Unorm);
        world.drawGrid = world.drawSky = false;
        world.clearColor = {0, 0, 0};
        world.skyAmbient = world.groundAmbient = {0.02f, 0.02f, 0.02f};
        world.sun.intensity = 0.0f;
        world.sun.direction = {0.0001f, -1.0f, 0.0f};
        camera.position = {0, 4, 7};
        camera.lookAt({0, 1, 0});
        box({0, -0.5f, 0}, {12, 1, 12});
    }
    ~Room() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Room(const Room&) = delete;
    Room& operator=(const Room&) = delete;

    void box(vec3 at, vec3 size) {
        render::DrawItem d;
        d.mesh = render::MeshId::Cube;
        d.model = math::translation(at) * math::scaling(size);
        d.material.baseColor = {0.6f, 0.6f, 0.6f};
        d.material.roughness = 1.0f;
        world.draws.push_back(d);
    }
    void lamp(vec3 at, bool shadows) {
        render::LocalLight l;
        l.id = 5;
        l.position = at;
        l.range = 12.0f;
        l.color = {20, 20, 20};
        l.shadows = shadows;
        world.lights.push_back(l);
    }
    // A cloud of puffs that stay where they are.
    render::ParticleDraw3D& smoke(vec3 at) {
        render::ParticleDraw3D e;
        e.id = 1;
        e.model = math::translation(at);
        e.maxParticles = 300;
        e.spawn = 300;
        e.spawnSize = {0.6f, 0.6f, 0.6f};
        e.lifetime = {100.0f, 100.0f};
        e.speed = {0.0f, 0.0f};
        e.gravity = {0, 0, 0};
        e.startColor = e.endColor = {0.8f, 0.8f, 0.8f, 0.3f};
        e.startSize = e.endSize = 0.5f;
        e.blend = render::SpriteBlend::Alpha;
        e.lit = true;
        world.particles3D.push_back(e);
        return world.particles3D.back();
    }
    render::HairDraw& hair(vec3 at) {
        render::HairDraw h;
        h.id = 7;
        h.model = math::translation(at);
        h.strands = 12000;
        h.length = 0.9f;
        h.scalpRadius = 0.5f;
        h.width = 0.008f;
        h.rootColor = h.tipColor = {0.6f, 0.5f, 0.4f};
        h.dt = 1.0f / 60.0f;
        world.hair.push_back(h);
        return world.hair.back();
    }

    void run(int frames = 3) {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = kSize, .height = kSize, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{kSize} * kSize * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        for (int f = 0; f < frames; ++f) {
            d.beginFrame();
            rhi::CommandList* cmd = d.beginCommandList();
            renderer.render(*cmd, world, camera, target, kSize, kSize);
            if (f == frames - 1) cmd->copyTextureToBuffer(target, back, 0);
            d.submit(cmd);
            d.endFrame();
            for (render::ParticleDraw3D& p : world.particles3D) p.spawn = 0; // all at once, in the first frame
        }
        d.waitIdle();
        picture.resize(usize{kSize} * kSize);
        std::memcpy(picture.data(), d.mappedPointer(back), picture.size() * 4);
        d.destroy(back);
        d.destroy(target);
        if (const char* dir = std::getenv("AYANA_AIR_DUMP")) { // pictures to look at
            static int n = 0;
            if (std::FILE* f = std::fopen((std::string(dir) + "/air" + std::to_string(n++) + ".ppm").c_str(), "wb")) {
                std::fprintf(f, "P6 %u %u 255\n", kSize, kSize);
                for (const auto& c : picture) std::fputc(c[2], f), std::fputc(c[1], f), std::fputc(c[0], f);
                std::fclose(f);
            }
        }
    }
    // How bright the picture is around a place in the world.
    float bright(vec3 p, int around = 4) const {
        const math::vec4 c = camera.projection(1.0f) * camera.view() * math::vec4(p, 1.0f);
        const int x = static_cast<int>((c.x / c.w * 0.5f + 0.5f) * static_cast<float>(kSize)), y = static_cast<int>((0.5f - c.y / c.w * 0.5f) * static_cast<float>(kSize));
        float sum = 0.0f, count = 0.0f;
        for (int j = std::max(y - around, 0); j <= std::min(y + around, static_cast<int>(kSize) - 1); ++j)
            for (int i = std::max(x - around, 0); i <= std::min(x + around, static_cast<int>(kSize) - 1); ++i) {
                const auto& q = picture[static_cast<usize>(j) * kSize + static_cast<usize>(i)];
                sum += static_cast<float>(q[0] + q[1] + q[2]) / 3.0f;
                count += 1.0f;
            }
        return sum / count;
    }
};

} // namespace

TEST_CASE("lit air: smoke throws a shadow on the floor, as dark as it's asked to") {
    Room r;
    if (!r.ok) return;
    r.world.sun.intensity = 3.0f;
    r.world.sun.shadows = true;
    r.camera.position = {0, 1.2f, 7}; // from the side: the floor below is seen past the smoke
    r.camera.lookAt({0, 1.2f, 0});
    r.smoke({0, 2.5f, 0});
    const vec3 under{0, 0, 0}, beside{3, 0, 0};
    r.run();
    const float without = r.bright(under, 2), open = r.bright(beside, 2);
    CHECK(without == doctest::Approx(open).epsilon(0.05));
    r.world.particles3D[0].shadow = 0.3f;
    r.run();
    const float some = r.bright(under, 2);
    r.world.particles3D[0].shadow = 1.0f;
    r.run();
    const float full = r.bright(under, 2);
    INFO("without ", without, " some ", some, " full ", full, " beside ", r.bright(beside, 2));
    CHECK(some < without * 0.93f);
    CHECK(full < some * 0.9f);
    CHECK(r.bright(beside, 2) == doctest::Approx(open).epsilon(0.03));
    r.world.particles3D[0].blend = render::SpriteBlend::Additive; // fire throws none
    r.run();
    CHECK(r.bright(under, 2) == doctest::Approx(open).epsilon(0.05));
}

TEST_CASE("lit air: a lamp lights smoke, and what stands before the lamp keeps it dark") {
    Room r;
    if (!r.ok) return;
    r.lamp({3.5f, 1.5f, 0}, true);
    r.smoke({0, 1.5f, 0});
    const vec3 middle{0, 1.5f, 0};
    r.run();
    const float before = r.bright(middle); // of the sky and the sun alone
    r.world.particles3D[0].lamps = true;
    r.run();
    const float lit = r.bright(middle);
    r.box({1.8f, 1.5f, 0}, {0.1f, 3, 3});
    r.run();
    const float behind = r.bright(middle);
    INFO("before ", before, " lit ", lit, " behind ", behind);
    CHECK(lit > before + 25.0f);
    CHECK(behind < before + (lit - before) * 0.3f);
}

TEST_CASE("lit air: smoke under a roof is out of the sun") {
    Room r;
    if (!r.ok) return;
    r.world.sun.intensity = 4.0f;
    r.world.sun.shadows = true;
    r.smoke({0, 1.5f, 0}).lamps = true;
    r.run();
    const float open = r.bright({0, 1.5f, 0});
    r.box({0, 4.5f, 0}, {4, 0.1f, 4});
    r.camera.position = {0, 1.5f, 7};
    r.camera.lookAt({0, 1.5f, 0});
    r.run();
    INFO("open ", open, " under ", r.bright({0, 1.5f, 0}));
    CHECK(r.bright({0, 1.5f, 0}) < open * 0.6f);
}

TEST_CASE("lit air: a lamp's light stops at smoke, also as the smoke goes") {
    Room r;
    if (!r.ok) return;
    r.lamp({0, 4, 0}, true);
    r.camera.position = {0, 1.0f, 7};
    r.camera.lookAt({0, 1.0f, 0});
    r.smoke({0, 2.2f, 0}).dt = 1.0f / 60.0f;
    const vec3 under{0, 0, 0};
    r.run();
    const float open = r.bright(under, 2);
    r.world.particles3D[0].shadow = 1.0f;
    r.run();
    const float dark = r.bright(under, 2);
    INFO("open ", open, " dark ", dark);
    CHECK(dark < open * 0.7f);
    r.world.particles3D.clear(); // and the lamp's map is drawn once more
    r.run();
    CHECK(r.bright(under, 2) == doctest::Approx(open).epsilon(0.05));
}

TEST_CASE("lit air: smoke that its emitter left behind keeps its shadow") {
    Room r;
    if (!r.ok) return;
    r.world.sun.intensity = 3.0f;
    r.world.sun.shadows = true;
    r.world.sun.shadowDistance = 12.0f;
    r.camera.position = {0, 1.2f, 7};
    r.camera.lookAt({0, 1.2f, 0});
    r.smoke({0, 2.5f, 0}).shadow = 1.0f;
    r.run();
    const float dark = r.bright({0, 0, 0}, 2);
    CHECK(dark < r.bright({3, 0, 0}, 2) * 0.7f);
    r.world.particles3D[0].model = math::translation({200, 2.5f, 0});
    r.world.particles3D[0].dt = 1.0f / 60.0f;
    r.run();
    CHECK(r.bright({0, 0, 0}, 2) == doctest::Approx(dark).epsilon(0.1));
}

TEST_CASE("lit air: hair throws a shadow, stands in others', and lamps light it") {
    Room r;
    if (!r.ok) return;
    r.world.sun.intensity = 3.0f;
    r.world.sun.shadows = true;
    r.camera.position = {0, 1.2f, 7};
    r.camera.lookAt({0, 1.2f, 0});
    const vec3 under{0, 0, 0.3f}, side{0.75f, 2.0f, 0.2f};
    r.hair({0, 2.2f, 0});
    r.run(20);
    const float open = r.bright(under, 2), shiny = r.bright(side);
    r.world.hair[0].shadows = true;
    r.run();
    INFO("floor open ", open, " shaded ", r.bright(under, 2));
    CHECK(r.bright(under, 2) < open * 0.6f);
    SUBCASE("under a roof") {
        r.world.hair[0].lamps = true;
        r.box({0, 4.5f, 0}, {5, 0.1f, 5});
        r.run();
        INFO("hair in the sun ", shiny, " under a roof ", r.bright(side));
        CHECK(r.bright(side) < shiny * 0.6f);
    }
    SUBCASE("by a lamp") {
        r.world.sun.intensity = 0.0f;
        r.run();
        const float dark = r.bright(side);
        r.world.hair[0].lamps = true;
        r.lamp({2.5f, 2.2f, 2.0f}, true);
        r.run();
        INFO("without a lamp ", dark, " with one ", r.bright(side));
        CHECK(r.bright(side) > dark + 20.0f);
    }
}

TEST_CASE("lit air: what it costs (D-456)" * doctest::skip()) {
    Room r;
    REQUIRE(r.ok);
    r.world.sun.intensity = 3.0f;
    r.world.sun.shadows = true;
    r.lamp({2, 3, 1}, true);
    const auto measure = [&] { // milliseconds a frame, the picture so small that it's the vertices and the maps that count
        r.run(30);
        const auto start = std::chrono::steady_clock::now();
        r.run(240);
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 240.0;
    };
    const double none = measure();
    render::ParticleDraw3D& p = r.smoke({0, 1.5f, 0});
    p.maxParticles = p.spawn = 5000;
    p.startSize = p.endSize = 0.2f;
    p.dt = 1.0f / 60.0f;
    const double smoke = measure();
    p.lamps = true;
    const double lit = measure();
    p.shadow = 0.5f;
    const double dark = measure();
    r.world.particles3D.clear();
    r.hair({0, 1.5f, 0}).strands = 20000;
    const double hair = measure();
    r.world.hair[0].lamps = true;
    const double hairLit = measure();
    r.world.hair[0].shadows = true;
    MESSAGE("nothing " << none << " ms, 5000 puffs " << smoke << ", lit by lamps " << lit << ", with a shadow " << dark << "; 20000 strands " << hair << ", lit " << hairLit << ", with a shadow "
                       << measure());
}
