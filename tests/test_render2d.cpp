#include <cmath>
#include <span>
#include <ayana/render/Camera2D.h>
#include <ayana/render/Sprite.h>
#include <ayana/render/SteadySize.h>
#include <doctest/doctest.h>

using namespace ayana;
using namespace ayana::render;

namespace {
rhi::TextureHandle tex(u32 i) { return {i, 1}; }
} // namespace

TEST_CASE("sprites are sorted by order then depth, and batched by texture") {
    std::vector<SpriteDraw> s(5);
    s[0].texture = tex(1); s[0].order = 1;
    s[1].texture = tex(2); s[1].order = 0;
    s[2].texture = tex(2); s[2].order = 0;
    s[3].texture = {};    // no texture: skipped
    s[4].texture = tex(1); s[4].order = 1;
    std::vector<u32> sorted;
    const auto batches = buildSpriteBatches(s, sorted);
    REQUIRE(sorted.size() == 4);
    CHECK(sorted == std::vector<u32>{1, 2, 0, 4}); // stable within equal keys
    REQUIRE(batches.size() == 2);
    CHECK(batches[0].texture == tex(2));
    CHECK(batches[0].count == 2);
    CHECK(batches[1].first == 2);
    CHECK(batches[1].count == 2);
}

TEST_CASE("different filters split a batch") {
    std::vector<SpriteDraw> s(2);
    s[0].texture = s[1].texture = tex(3);
    s[1].filter = SpriteFilter::Linear;
    std::vector<u32> sorted;
    CHECK(buildSpriteBatches(s, sorted).size() == 2);
}

TEST_CASE("a different blend mode splits a batch and keeps the draw order") {
    std::vector<SpriteDraw> s(3);
    for (SpriteDraw& d : s) d.texture = tex(3);
    s[1].blend = SpriteBlend::Additive;
    std::vector<u32> sorted;
    const auto batches = buildSpriteBatches(s, sorted);
    CHECK(sorted == std::vector<u32>{0, 1, 2});
    REQUIRE(batches.size() == 3);
    CHECK(batches[1].blend == SpriteBlend::Additive);
}

TEST_CASE("pixel-perfect camera uses integer art-pixel scales") {
    Camera2D cam;
    cam.pixelsPerUnit = 16.0f;
    cam.zoom = 50.0f; // 50 pt per unit at 2x = 100 px -> 6.25 art-pixel scale -> 6
    CHECK(cam.pixelScale(2.0f) == 6);
    CHECK(cam.screenPixelsPerUnit(2.0f) == doctest::Approx(96.0f));
    cam.pixelPerfect = false;
    CHECK(cam.screenPixelsPerUnit(2.0f) == doctest::Approx(100.0f));
}

TEST_CASE("pixel-perfect camera snaps its position to screen pixels") {
    Camera2D cam;
    cam.zoom = 32.0f; // 64 px per unit at 2x
    cam.position = {1.0f + 0.3f / 64.0f, -2.0f};
    const math::vec2 p = cam.renderPosition(2.0f);
    CHECK(p.x == doctest::Approx(1.0f));
    CHECK(p.y == doctest::Approx(-2.0f));
}

TEST_CASE("screen and world conversions round-trip") {
    Camera2D cam;
    cam.position = {10.0f, 5.0f};
    cam.zoom = 32.0f;
    const math::vec2 viewport{800.0f, 600.0f};
    const math::vec2 center = cam.screenToWorld({400.0f, 300.0f}, viewport, 2.0f);
    CHECK(center.x == doctest::Approx(10.0f));
    CHECK(center.y == doctest::Approx(5.0f));
    const math::vec2 right = cam.screenToWorld({432.0f, 300.0f}, viewport, 2.0f);
    CHECK(right.x == doctest::Approx(11.0f)); // 32 points = 1 unit
    const math::vec2 up = cam.screenToWorld({400.0f, 268.0f}, viewport, 2.0f);
    CHECK(up.y == doctest::Approx(6.0f)); // screen y grows down, world y up
    const math::vec2 back = cam.worldToScreen(up, viewport, 2.0f);
    CHECK(back.x == doctest::Approx(400.0f));
    CHECK(back.y == doctest::Approx(268.0f));
}

TEST_CASE("view-projection puts the camera position at the view center") {
    Camera2D cam;
    cam.position = {3.0f, -1.0f};
    const math::vec4 c = cam.viewProj(800, 600, 2.0f) * math::vec4(3.0f, -1.0f, 0.0f, 1.0f);
    CHECK(c.x / c.w == doctest::Approx(0.0f).epsilon(1e-5));
    CHECK(c.y / c.w == doctest::Approx(0.0f).epsilon(1e-5));
}

#include <ayana/shaders/bloom.h>
#include <ayana/shaders/grid.h>
#include <ayana/shaders/grid2d.h>
#include <ayana/shaders/light2d.h>
#include <ayana/shaders/mesh_pbr.h>
#include <ayana/shaders/sky.h>
#include <ayana/shaders/sprite.h>
#include <ayana/shaders/tonemap.h>

TEST_CASE("every shader is embedded as Metal source and as SPIR-V") {
    auto isSpirv = [](std::span<const std::uint8_t> code) {
        if (code.size() < 20 || code.size() % 4 != 0) return false;
        const std::uint32_t magic = std::uint32_t{code[0]} | (std::uint32_t{code[1]} << 8) | (std::uint32_t{code[2]} << 16) |
                                    (std::uint32_t{code[3]} << 24);
        return magic == 0x07230203u;
    };
    namespace sh = ayana::shaders;
    for (const sh::ShaderCodes& codes : {sh::grid::codes(), sh::grid2d::codes(), sh::bloom::codes(), sh::light2d::codes(), sh::mesh_pbr::codes(), sh::sky::codes(),
                                         sh::sprite::codes(), sh::tonemap::codes()}) {
        CHECK(codes.metal.size() > 100);
        CHECK(isSpirv(codes.spirv));
    }
}

TEST_CASE("a steady speed: the 3D picture gets as small as it must, stays there, and grows back (TODO 9.11, D-459)") {
    // A GPU that takes `fixed` and `pixels` x the share of the pixels, known three frames later.
    struct Gpu {
        SteadySize steady;
        std::vector<float> sizes{1.0f};
        u64 frame = 0;
        float fixed = 1.0f, pixels = 10.0f, largest = 1.0f, smallest = 0.5f, noise = 0.0f;
        float ms(u64 f) const { return (fixed + pixels * sizes[f] * sizes[f]) * (1.0f + noise * std::sin(static_cast<float>(f * f % 97))); }
        void run(int frames, float fps, int hiccup = -1) {
            for (int i = 0; i < frames; ++i) {
                ++frame;
                const u64 measured = frame > 3 ? frame - 3 : 0;
                sizes.push_back(steady.next(fps, largest, smallest, measured, measured ? static_cast<f64>(ms(measured)) * (i == hiccup ? 10.0 : 1.0) : 0.0, frame));
            }
        }
        int changes(usize last) const {
            int n = 0;
            for (usize i = sizes.size() - last; i < sizes.size(); ++i) n += sizes[i] != sizes[i - 1];
            return n;
        }
    };
    Gpu g;
    g.run(300, 60.0f); // 11 ms of 16.7
    CHECK(g.sizes.back() == 1.0f);
    g.run(50, 60.0f, 20); // one frame that hangs changes nothing
    CHECK(g.sizes.back() == 1.0f);
    g.pixels = 24.0f; // 25 ms
    g.run(12, 60.0f); // within a fifth of a second
    CHECK(g.ms(g.frame) < 1000.0f / 60.0f);
    const float held = g.sizes.back();
    CHECK(held > 0.7f); // and no smaller than that takes
    g.run(600, 60.0f);
    CHECK(g.changes(500) <= 4); // it tries a larger one now and then, and less and less often
    g.run(3000, 60.0f);
    CHECK(g.changes(2000) <= 4);
    CHECK(g.ms(g.frame) < 1000.0f / 60.0f);
    g.pixels = 10.0f;
    g.run(600, 60.0f);
    CHECK(g.sizes.back() == 1.0f);
    // What doesn't go with the number of pixels takes more steps, but ends well too.
    g.fixed = 8.0f;
    g.pixels = 14.0f;
    g.run(60, 60.0f);
    CHECK(g.ms(g.frame) < 1000.0f / 60.0f);
    // Any load settles.
    for (float load = 5.0f; load < 80.0f; load += 3.7f) {
        CAPTURE(load);
        g.fixed = 2.0f;
        g.pixels = load;
        g.run(900, 60.0f);
        CHECK(g.changes(500) <= 6);
        int late = 0;
        for (u64 f = g.frame - 500; f <= g.frame; ++f) late += g.sizes[f] > 0.5f && g.ms(f) > 1000.0f / 60.0f;
        CHECK(late <= 15);
    }
    // A frame that hardly depends on the size isn't left small for nothing.
    g.fixed = 20.0f;
    g.pixels = 1.0f;
    g.run(60, 60.0f);
    CHECK(g.sizes.back() == 0.5f);
    g.fixed = 13.0f;
    g.run(900, 60.0f);
    CHECK(g.sizes.back() == 1.0f);
    // Times that go up and down by a tenth, about as long as a frame may take: it doesn't go back and forth all the time.
    g.fixed = 2.0f;
    g.pixels = 18.0f;
    g.noise = 0.1f;
    g.run(1200, 60.0f);
    CHECK(g.changes(900) < 12);
    g.noise = 0.0f;
    // The limits.
    g.smallest = 0.72f;
    g.largest = 0.9f;
    g.run(60, 60.0f);
    CHECK(g.sizes.back() == doctest::Approx(0.72f));
    g.pixels = 1.0f;
    g.run(900, 60.0f);
    CHECK(g.sizes.back() == doctest::Approx(0.9f));
}
