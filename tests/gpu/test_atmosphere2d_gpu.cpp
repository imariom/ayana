// Cones, patterns, beams and haze in the 2D view (TODO 5.5, D-356), on every backend.
#include "Reference.h"

#include <ayana/assets/Project.h>
#include <ayana/render/Camera2D.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <vector>

using namespace ayana;
using reference::RGB;

namespace {

struct Night {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    render::RenderWorld world;
    rhi::TextureHandle white, halves; // halves: red on the left, clear on the right
    u32 w = 64, h = 64;
    float zoom = 8.0f;
    bool ok = false;

    Night() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        ok = backend && (device = rhi::createDevice(*backend)) && renderer.init(*device, rhi::Format::BGRA8Unorm);
        if (!ok) return;
        white = texture(1, {0xFFFFFFFFu});
        halves = texture(2, {0xFF0000FFu, 0x00000000u});
        world.drawGrid = world.drawSky = false;
        world.clearColor = {0, 0, 0};
        world.ambient2D = {0, 0, 0};
    }
    ~Night() {
        if (!device) return;
        device->waitIdle();
        device->destroy(white);
        device->destroy(halves);
        renderer.shutdown();
        device->waitIdle();
    }
    Night(const Night&) = delete;
    Night& operator=(const Night&) = delete;

    rhi::TextureHandle texture(u32 width, const std::vector<u32>& pixels) {
        return device->createTexture({.width = width, .height = 1, .format = rhi::Format::RGBA8UnormSrgb, .usage = rhi::TextureUsage::Sampled, .initialData = pixels.data(), .debugName = "Test"});
    }
    render::SpriteDraw& sprite(math::vec2 center, math::vec2 size, math::vec4 color, i64 order = 0) {
        render::SpriteDraw s;
        s.texture = white;
        s.center = center;
        s.size = size;
        s.color = color;
        s.order = order;
        return world.sprites.emplace_back(s);
    }
    render::Light2DDraw& light(math::vec2 center, float radius) {
        render::Light2DDraw l;
        l.center = center;
        l.radius = radius;
        l.falloff = 0.05f; // about even
        return world.lights2D.emplace_back(l);
    }
    // 8 units high and wide: a unit is 8 pixels, and (0, 0) the pixel (32, 32).
    std::vector<RGB> draw() {
        render::Camera2D camera;
        camera.pixelsPerUnit = camera.zoom = zoom;
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto readback = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        d.beginFrame();
        rhi::CommandList* cmd = d.beginCommandList();
        renderer.render2D(*cmd, world, camera, target, w, h, 1.0f);
        cmd->copyTextureToBuffer(target, readback, 0);
        d.submit(cmd);
        d.endFrame();
        d.waitIdle();
        const auto* p = static_cast<const u8*>(d.mappedPointer(readback));
        std::vector<RGB> out;
        for (usize i = 0; i < usize{w} * h; ++i) out.push_back({p[i * 4 + 2], p[i * 4 + 1], p[i * 4]});
        d.destroy(readback);
        d.destroy(target);
        return out;
    }
    RGB at(const std::vector<RGB>& p, float x, float y) const { return p[static_cast<usize>(32.0f - y * 8.0f) * w + static_cast<usize>(32.0f + x * 8.0f)]; }
};

} // namespace

TEST_CASE("atmosphere: a 2D light can be a cone, turned any way") {
    Night n;
    REQUIRE(n.ok);
    n.sprite({0, 0}, {8, 8}, {1, 1, 1, 1});
    render::Light2DDraw& l = n.light({0, 0}, 4.0f);
    std::vector<RGB> p = n.draw();
    CHECK(n.at(p, -2, 0)[0] > 200); // all around
    l.halfAngle = math::radians(30.0f);
    p = n.draw();
    CHECK(n.at(p, 2, 0)[0] > 200);
    CHECK(n.at(p, 2, 0.9f)[0] > 200); // 24 degrees
    CHECK(n.at(p, 2, 1.5f)[0] < 5);   // 37
    CHECK(n.at(p, -2, 0)[0] < 5);
    l.direction = math::radians(180.0f); // over the line where angles start again
    p = n.draw();
    CHECK(n.at(p, -2, 0.9f)[0] > 200);
    CHECK(n.at(p, -2, -0.9f)[0] > 200);
    CHECK(n.at(p, 2, 0)[0] < 5);
    l.direction = 0.0f;
    l.edge = 1.0f; // fades from the middle on
    p = n.draw();
    CHECK(n.at(p, 2, 0.6f)[0] < n.at(p, 2, 0)[0] - 20);
    CHECK(n.at(p, 2, 0.6f)[0] > 40);
}

TEST_CASE("atmosphere: a 2D light shines through a pattern") {
    Night n;
    REQUIRE(n.ok);
    n.sprite({0, 0}, {8, 8}, {1, 1, 1, 1});
    n.light({0, 0}, 4.0f).pattern = n.halves;
    std::vector<RGB> p = n.draw();
    CHECK(n.at(p, -2, 0)[0] > 200); // red glass on the left
    CHECK(n.at(p, -2, 0)[1] < 5);
    CHECK(n.at(p, 2.5f, 0)[0] < 60); // and nothing on the right
    n.world.lights2D[0].direction = math::radians(180.0f); // turned with the light
    p = n.draw();
    CHECK(n.at(p, 2, 0)[0] > 200);
    CHECK(n.at(p, -2.5f, 0)[0] < 60);
    // Across a cone: its left, seen from the light, is the picture's left.
    n.world.lights2D[0].direction = 0.0f;
    n.world.lights2D[0].halfAngle = math::radians(45.0f);
    p = n.draw();
    CHECK(n.at(p, 2, 1.4f)[0] > 200);
    CHECK(n.at(p, 2, -1.4f)[0] < 60);
    // Another light beside it, without one.
    n.light({0, 0}, 4.0f).halfAngle = math::radians(20.0f);
    n.world.lights2D[1].direction = math::radians(-90.0f);
    p = n.draw();
    CHECK(n.at(p, 0, -2)[1] > 200);
    CHECK(n.at(p, 2, 1.4f)[0] > 200);
}

TEST_CASE("atmosphere: a beam shows in the air, stops at walls and lies between the sprites") {
    Night n;
    REQUIRE(n.ok);
    render::Light2DDraw& l = n.light({-3, 0}, 7.0f);
    l.halfAngle = math::radians(20.0f);
    CHECK(n.at(n.draw(), 0, 0)[0] < 5); // no sprite, no light to see
    l.beam = 0.5f;
    l.beamOrder = 5;
    std::vector<RGB> p = n.draw();
    CHECK(n.at(p, 0, 0)[0] > 100);
    CHECK(n.at(p, 0, 2)[0] < 5); // outside its cone
    // In shadow from 3 units on, a wall in the way: the row says where.
    l.shadowRow = 0;
    l.softness = 0.0f;
    n.world.shadowMap2D.assign(render::kShadowDirections, 3.0f / 7.0f);
    p = n.draw();
    CHECK(n.at(p, -1, 0)[0] > 100);
    CHECK(n.at(p, 1, 0)[0] < 5);
    // Over what's behind it, under what's in front.
    n.sprite({-1, 0.3f}, {0.5f, 0.5f}, {0, 0, 0, 1}, 5);
    n.sprite({-1, -0.3f}, {0.5f, 0.5f}, {0, 0, 0, 1}, 6);
    p = n.draw();
    CHECK(n.at(p, -1, 0.3f)[0] > 100);
    CHECK(n.at(p, -1, -0.3f)[0] < 5);
    n.world.lighting2D = false; // the Scene view's full brightness
    CHECK(n.at(n.draw(), -1, 0)[0] < 5);
}

TEST_CASE("atmosphere: haze covers what's behind it, thins upwards and takes the light") {
    Night n;
    REQUIRE(n.ok);
    n.world.ambient2D = {1, 1, 1};
    n.sprite({-2, 0}, {3, 8}, {0, 0, 0, 1}, 0);
    n.sprite({2, 0}, {3, 8}, {0, 0, 0, 1}, 10);
    render::Haze2DDraw haze;
    haze.color = {0, 0, 1, 0.5f};
    haze.order = 5;
    n.world.haze2D.push_back(haze);
    std::vector<RGB> p = n.draw();
    CHECK(n.at(p, -2, 0)[2] > 150); // half, in linear light
    CHECK(n.at(p, -2, 0)[2] < 220);
    CHECK(n.at(p, 2, 0)[2] < 5);    // in front of it
    n.world.haze2D[0].bottom = -2.0f;
    n.world.haze2D[0].thins = 3.0f;
    p = n.draw();
    CHECK(n.at(p, -2, -3)[2] > 150);
    CHECK(n.at(p, -2, -0.5f)[2] < n.at(p, -2, -3)[2] - 20);
    CHECK(n.at(p, -2, 2)[2] < 5);
    // Patches: not the same everywhere, and they move.
    n.world.haze2D[0].thins = 0.0f;
    n.world.haze2D[0].patches = 1.0f;
    n.world.haze2D[0].patchSize = 1.0f;
    const auto column = [&] {
        const std::vector<RGB> q = n.draw();
        std::vector<int> v;
        for (int y = -30; y < 30; ++y) v.push_back(n.at(q, -2, static_cast<float>(y) * 0.12f)[2]);
        return v;
    };
    const std::vector<int> before = column();
    CHECK(*std::ranges::max_element(before) > *std::ranges::min_element(before) + 60);
    n.world.haze2D[0].moved = {1.4f, 0.0f};
    CHECK(column() != before);
    // At night it's dark, but for a lamp.
    n.world.haze2D[0].patches = 0.0f;
    n.world.ambient2D = {0, 0, 0};
    n.light({-2, 0}, 1.0f);
    p = n.draw();
    CHECK(n.at(p, -2, 0)[2] > 100);
    CHECK(n.at(p, -2, 3)[2] < 5);
    n.world.haze2D[0].lit = 0.0f;
    CHECK(n.at(n.draw(), -2, 3)[2] > 150);
}

TEST_CASE("atmosphere: cost" * doctest::skip()) {
    Night n;
    REQUIRE(n.ok);
    n.w = 1920;
    n.h = 1080;
    n.sprite({0, 0}, {240, 140}, {1, 1, 1, 1});
    const auto best = [&](const char* what) {
        n.device->setTimings(true);
        double least = 1e9;
        for (int i = 0; i < 30; ++i) {
            (void)n.draw();
            double sum = 0.0;
            for (const auto& t : n.device->gpuTimes().passes) sum += t.ms;
            if (i >= 8 && sum > 0.0) least = std::min(least, sum); // the times come a few frames late
        }
        std::printf("%s: %.3f ms\n", what, least);
    };
    for (int i = 0; i < 8; ++i) n.light({static_cast<float>(i) * 25.0f - 90.0f, 0}, 30.0f);
    best("8 round lights");
    for (auto& l : n.world.lights2D) l.halfAngle = 0.5f;
    best("8 cones");
    for (auto& l : n.world.lights2D) l.beam = 0.3f;
    best("8 cones with beams");
    n.world.haze2D.push_back({.color = {0.5f, 0.6f, 0.8f, 0.4f}});
    best("and even haze");
    n.world.haze2D[0].patches = 1.0f;
    best("and patchy haze");
}

// --- Weather (D-447) ---

namespace {
render::Weather2DDraw side(float roof) { // the ground at y = -2, and over the left half a roof
    render::Weather2DDraw w;
    w.heights.assign(1024, {-2, -2, -2, 0});
    for (usize i = 0; i < 512; ++i) w.heights[i] = {roof, roof, roof, 0};
    w.from = {-4, -4, -4};
    w.columnsPerUnit = {128, 128, 128};
    w.order = 10;
    w.groundOrder = 5;
    return w;
}
int brighter(const std::vector<RGB>& a, const std::vector<RGB>& b, u32 w, u32 x0, u32 x1, u32 y0, u32 y1) { // how many pixels of b are other than a's
    int n = 0;
    for (u32 y = y0; y < y1; ++y)
        for (u32 x = x0; x < x1; ++x) {
            const RGB &p = a[y * w + x], &q = b[y * w + x];
            n += std::abs(p[0] - q[0]) + std::abs(p[1] - q[1]) + std::abs(p[2] - q[2]) > 6;
        }
    return n;
}
} // namespace

TEST_CASE("2D weather: rain and snow fall where nothing is above, in the light there is (D-447)") {
    Night n;
    REQUIRE(n.ok);
    n.w = n.h = 512; // 64 pixels a unit
    n.zoom = 64.0f;
    n.world.ambient2D = {1, 1, 1};
    const std::vector<RGB> dry = n.draw();
    for (const bool snow : {false, true}) {
        INFO((snow ? "snow" : "rain"));
        n.world.weather2D = side(3.0f);
        (snow ? n.world.weather2D.snow : n.world.weather2D.rain) = 1.0f;
        const std::vector<RGB> wet = n.draw();
        const int outside = brighter(dry, wet, 512, 260, 512, 0, 380), above = brighter(dry, wet, 512, 0, 250, 0, 60), under = brighter(dry, wet, 512, 0, 250, 70, 380), below = brighter(dry, wet, 512, 260, 512, 390, 512);
        INFO("outside ", outside, ", above the roof ", above, ", under it ", under, ", in the ground ", below);
        CHECK(outside > 400);
        CHECK(above > 40);
        CHECK(under == 0);
        CHECK(below == 0);
        // They fall.
        (snow ? n.world.weather2D.snowCome : n.world.weather2D.rainCome).y = 17.0f;
        CHECK(brighter(wet, n.draw(), 512, 260, 512, 0, 380) > outside / 2);
        // In the dark they're not seen, but for where a lamp is.
        n.world.ambient2D = {0, 0, 0};
        const int dark = brighter(dry, n.draw(), 512, 260, 512, 0, 380);
        n.light({2, 1}, 3.0f);
        CHECK(brighter(dry, n.draw(), 512, 260, 512, 0, 380) > dark + 100);
        n.world.lights2D.clear();
        n.world.ambient2D = {1, 1, 1};
        // From above there's no roof.
        n.world.weather2D.above = true;
        CHECK(brighter(dry, n.draw(), 512, 0, 250, 70, 380) > 100);
    }
}

TEST_CASE("2D weather: snow lies on the ground and the roof, before the sprites up to its order (D-447)") {
    Night n;
    REQUIRE(n.ok);
    n.w = n.h = 512;
    n.zoom = 64.0f;
    n.world.ambient2D = {1, 1, 1};
    n.sprite({0, -3}, {8, 2}, {0.2f, 0.1f, 0.0f, 1}, 0);       // the ground
    n.sprite({2, -1.9f}, {0.5f, 0.6f}, {1, 0, 0, 1}, 8);       // somebody on it
    const std::vector<RGB> bare = n.draw();
    n.world.weather2D = side(3.0f);
    n.world.weather2D.white = 1.0f;
    const std::vector<RGB> white = n.draw();
    const auto at = [&](float x, float y) { return white[static_cast<usize>(256 - y * 64) * 512 + static_cast<usize>(256 + x * 64)]; };
    CHECK(at(3.0f, -1.97f)[2] > 180);   // on the ground
    CHECK(at(-2.0f, 3.03f)[2] > 180);   // on the roof
    CHECK(at(-2.0f, -1.97f)[2] < 60);   // not under it
    CHECK(at(3.0f, -2.6f)[2] < 60);     // nor in the ground
    CHECK(at(2.0f, -1.97f)[0] > 200);   // who stands there is before it
    CHECK(at(2.0f, -1.97f)[2] < 60);
    n.world.weather2D.white = 0.0f;
    n.world.weather2D.wet = 1.0f;
    const std::vector<RGB> wet = n.draw();
    CHECK(brighter(bare, wet, 512, 300, 512, 380, 420) > 500);
    CHECK(brighter(bare, wet, 512, 300, 512, 440, 512) == 0);
    n.world.weather2D = {};
    CHECK(brighter(bare, n.draw(), 512, 0, 512, 0, 512) == 0);
}

TEST_CASE("2D weather: what it costs" * doctest::skip()) {
    Night n;
    REQUIRE(n.ok);
    n.w = 1920, n.h = 1080;
    n.zoom = 108.0f; // ten units high
    n.world.ambient2D = {0.9f, 0.9f, 0.9f};
    const auto took = [&](const char* what) {
        double best = 1e9;
        for (int i = 0; i < 30; ++i) {
            n.device->setTimings(true);
            n.draw();
            double sum = 0.0;
            for (const auto& p : n.device->gpuTimes().passes) sum += p.ms;
            if (sum > 0.0 && i >= 8) best = std::min(best, sum);
        }
        std::printf("%s: %.2f ms\n", what, best);
    };
    n.world.weather2D = side(3.0f);
    n.world.weather2D.heights.assign(1024, {-4, -4, -4, 0});
    took("none");
    n.world.weather2D.rain = n.world.weather2D.wet = 1.0f;
    took("a storm");
    n.world.weather2D.rain = 0.0f;
    n.world.weather2D.snow = n.world.weather2D.white = 1.0f;
    took("snow");
}
