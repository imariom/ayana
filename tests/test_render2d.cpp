#include <span>
#include <ayana/render/Camera2D.h>
#include <ayana/render/Sprite.h>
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
    for (auto [metal, spirv] : {std::pair{sh::grid::metalCode(), sh::grid::spirvCode()},
                                std::pair{sh::grid2d::metalCode(), sh::grid2d::spirvCode()},
                                std::pair{sh::bloom::metalCode(), sh::bloom::spirvCode()},
                                std::pair{sh::light2d::metalCode(), sh::light2d::spirvCode()},
                                std::pair{sh::mesh_pbr::metalCode(), sh::mesh_pbr::spirvCode()},
                                std::pair{sh::sky::metalCode(), sh::sky::spirvCode()},
                                std::pair{sh::sprite::metalCode(), sh::sprite::spirvCode()},
                                std::pair{sh::tonemap::metalCode(), sh::tonemap::spirvCode()}}) {
        CHECK(metal.size() > 100);
        CHECK(isSpirv(spirv));
    }
}
