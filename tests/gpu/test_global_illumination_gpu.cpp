// Real-time global illumination (TODO 4.15, D-290), on every backend: light that bounces off a red wall tints the floor,
// none comes through a wall 0.2 thick into a closed room, a window lets it in, and moving the sun changes it within a
// second.
#include <ayana/render/Camera.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace ayana;
using math::vec3;

namespace {

struct Picture {
    u32 w = 0, h = 0;
    std::vector<std::array<u8, 4>> p; // BGRA
    // The average color of a square about a pixel: r, g, b from 0 to 255.
    vec3 around(u32 x, u32 y, u32 r = 3) const {
        vec3 sum{};
        int n = 0;
        for (u32 j = y - r; j <= y + r; ++j)
            for (u32 i = x - r; i <= x + r; ++i) {
                const auto& c = p[usize{j} * w + i];
                sum = sum + vec3(c[2], c[1], c[0]);
                ++n;
            }
        return sum * (1.0f / static_cast<float>(n));
    }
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
        world.sun.direction = math::normalize(vec3{1.0f, -1.2f, 0.3f});
        world.sun.intensity = 4.0f;
        world.sun.color = {1.0f, 1.0f, 1.0f};
        world.sun.shadows = true;
        world.skyAmbient = world.groundAmbient = {0.15f, 0.15f, 0.15f};
    }
    ~Stage() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    void box(vec3 at, vec3 size, vec3 color) {
        render::DrawItem d;
        d.mesh = render::MeshId::Cube;
        d.model = math::translation(at) * math::scaling(size);
        d.material.baseColor = color;
        d.material.roughness = 1.0f;
        world.draws.push_back(d);
    }
    void bounces(vec3 center, vec3 size, float spacing = 0.5f) {
        world.globalLight = {.enabled = true, .center = center, .size = size, .spacing = spacing, .intensity = 1.0f};
    }

    Picture run(int frames, u32 w = 128, u32 h = 128) {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        for (int f = 0; f < frames; ++f) {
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
        if (const char* dir = std::getenv("AYANA_GI_DUMP")) { // a picture to look at
            static int n = 0;
            std::FILE* f = std::fopen((std::string(dir) + "/gi" + std::to_string(n++) + ".ppm").c_str(), "wb");
            std::fprintf(f, "P6 %u %u 255\n", w, h);
            for (const auto& c : out.p) std::fputc(c[2], f), std::fputc(c[1], f), std::fputc(c[0], f);
            std::fclose(f);
        }
        return out;
    }
};

// A white floor and a red wall standing on it, the sun on the wall's side: light off the wall falls on the floor.
void redWall(Stage& s) {
    s.box({0, -0.1f, 0}, {8, 0.2f, 8}, {0.8f, 0.8f, 0.8f});
    s.box({2.1f, 1.5f, 0}, {0.2f, 3.0f, 8}, {0.9f, 0.05f, 0.05f});
    s.world.sun.direction = math::normalize(vec3{1.0f, -0.15f, 0.1f}); // low: full on the wall's face, glancing over the floor
    s.camera.position = {-1.5f, 2.5f, 0.0f};
    s.camera.lookAt({1.4f, 0.0f, 0.0f});
}

float redness(vec3 c) { return c.x / std::max(c.y, 1.0f); }

} // namespace

TEST_CASE("global illumination: light off a red wall tints the floor beside it") {
    Stage s;
    REQUIRE(s.ok);
    redWall(s);
    const Picture plain = s.run(3);
    s.bounces({0, 1.5f, 0}, {8, 3, 8});
    const Picture lit = s.run(90); // the probes settle
    const vec3 before = plain.around(64, 80), after = lit.around(64, 80);
    CAPTURE(before);
    CAPTURE(after);
    CHECK(redness(after) > redness(before) * 1.15f);
    CHECK(after.x > before.x); // more light, not less
}

TEST_CASE("global illumination: none through a wall 0.2 thick into a closed room, and a window lets it in") {
    // A room of 4 x 3 x 4 inside, walls, floor and ceiling 0.2 thick, in bright sun; the camera inside, at the floor.
    const auto room = [](Stage& s, bool window) {
        s.box({0, -0.3f, 0}, {30, 0.2f, 30}, {0.7f, 0.7f, 0.7f}); // the ground outside, under the room's floor
        s.box({0, -0.1f, 0}, {4.4f, 0.2f, 4.4f}, {0.8f, 0.8f, 0.8f});
        s.box({0, 3.1f, 0}, {4.4f, 0.2f, 4.4f}, {0.8f, 0.8f, 0.8f});
        s.box({0, 1.5f, -2.1f}, {4.4f, 3.0f, 0.2f}, {0.8f, 0.8f, 0.8f});
        s.box({0, 1.5f, 2.1f}, {4.4f, 3.0f, 0.2f}, {0.8f, 0.8f, 0.8f});
        s.box({2.1f, 1.5f, 0}, {0.2f, 3.0f, 4.4f}, {0.8f, 0.8f, 0.8f});
        if (!window) {
            s.box({-2.1f, 1.5f, 0}, {0.2f, 3.0f, 4.4f}, {0.8f, 0.8f, 0.8f});
        } else { // the west wall with a window of 2 x 1.4 in its middle
            s.box({-2.1f, 0.4f, 0}, {0.2f, 0.8f, 4.4f}, {0.8f, 0.8f, 0.8f});
            s.box({-2.1f, 2.6f, 0}, {0.2f, 0.8f, 4.4f}, {0.8f, 0.8f, 0.8f});
            s.box({-2.1f, 1.5f, -1.6f}, {0.2f, 1.4f, 1.2f}, {0.8f, 0.8f, 0.8f});
            s.box({-2.1f, 1.5f, 1.6f}, {0.2f, 1.4f, 1.2f}, {0.8f, 0.8f, 0.8f});
        }
        s.world.sun.direction = math::normalize(vec3{1.0f, -0.5f, 0.1f}); // in through the window, onto the floor
        s.world.skyAmbient = s.world.groundAmbient = {0.4f, 0.4f, 0.45f};
        s.camera.position = {1.6f, 2.4f, 1.6f};
        s.camera.lookAt({0.6f, 0.0f, 0.4f});
        s.bounces({0, 1.5f, 0}, {8, 5, 8}, 0.5f);
    };
    Stage closed;
    REQUIRE(closed.ok);
    room(closed, false);
    const vec3 dark = closed.run(120).around(64, 64);
    Stage open;
    REQUIRE(open.ok);
    room(open, true);
    const vec3 light = open.run(120).around(64, 64);
    CAPTURE(dark);
    CAPTURE(light);
    // Without the probes the closed room's floor would be lit by the flat ambient light; with them it's all but black.
    CHECK(dark.x + dark.y + dark.z < 3 * 12.0f);
    CHECK(light.x + light.y + light.z > (dark.x + dark.y + dark.z) * 3.0f + 30.0f);
}

TEST_CASE("global illumination: moving the sun changes the bounced light within a second") {
    Stage s;
    REQUIRE(s.ok);
    redWall(s);
    s.bounces({0, 1.5f, 0}, {8, 3, 8});
    const float lit = redness(s.run(120).around(64, 80));
    s.world.sun.direction = math::normalize(vec3{-1.0f, -0.15f, 0.1f}); // now from behind the wall: no light off its face
    const float later = redness(s.run(60).around(64, 80)); // a second at 60 fps
    const float settled = redness(s.run(240).around(64, 80));
    CAPTURE(lit);
    CAPTURE(later);
    CAPTURE(settled);
    CHECK(settled < lit);
    CHECK(lit - later >= (lit - settled) * 0.8f); // most of the way there in a second
}

TEST_CASE("global illumination: within 3 ms a frame (TODO 4.15)" * doctest::skip()) {
    // Timing means something only on the reference Mac: run with -tc="*within 3 ms*" --no-skip.
    Stage s;
    REQUIRE(s.ok);
    s.box({0, -0.1f, 0}, {40, 0.2f, 40}, {0.8f, 0.8f, 0.8f});
    for (int i = 0; i < 300; ++i) // pillars and blocks, of all colors
        s.box({static_cast<float>(i % 20) * 2.0f - 19.0f, 1.0f, static_cast<float>(i / 20) * 2.5f - 18.0f}, {0.6f, 2.0f + static_cast<float>(i % 3), 0.6f},
              {0.2f + 0.6f * static_cast<float>(i % 5) / 4.0f, 0.3f, 0.8f - 0.6f * static_cast<float>(i % 7) / 6.0f});
    render::LocalLight lamp;
    lamp.position = {0, 2, 0};
    lamp.range = 12.0f;
    lamp.color = {8, 6, 4};
    s.world.lights.push_back(lamp);
    s.bounces({0, 2.5f, 0}, {40, 5, 40}, 1.0f); // 41 x 6 x 41 probes
    s.camera.position = {0, 6, 20};
    s.camera.lookAt({0, 0, 0});
    s.device->setTimings(true);
    s.run(30, 1280, 720);
    double gi = 0.0;
    int frames = 0;
    for (int f = 0; f < 60; ++f) {
        s.run(1, 1280, 720);
        for (const rhi::GpuPassTime& p : s.device->gpuTimes().passes)
            if (p.name == "GlobalIllumination") {
                gi += p.ms;
                ++frames;
            }
    }
    REQUIRE(frames > 0);
    MESSAGE("probes brought up to date: " << gi / frames << " ms a frame on the GPU");
    CHECK(gi / frames < 3.0);
}
