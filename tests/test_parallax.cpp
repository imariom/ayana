// Parallax 2D (TODO 1.8, D-219). Repeated sprites and tiles are in gpu/test_large_views_gpu.cpp: they need textures.
#include <ayana/render/Camera2D.h>
#include <ayana/render/RenderWorld.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Parallax.h>
#include <ayana/scene/Scene.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace ayana;
using namespace ayana::scene;

namespace {

// Where the game camera at `camera` draws each Light 2D of the scene.
std::vector<math::vec2> lights(const Scene& s, math::vec2 camera) {
    const ParallaxView view{camera, 0.0f};
    render::RenderWorld w;
    s.buildRenderWorld(w, nullptr, nullptr, nullptr, &view);
    std::vector<math::vec2> out;
    for (const auto& l : w.lights2D) out.push_back(l.center);
    return out;
}

std::vector<float> copies(float period, float lo, float hi, float viewLo, float viewHi) {
    const math::vec4 view{viewLo, 0.0f, viewHi, 1.0f};
    std::vector<float> at;
    eachParallaxCopy({period, 0.0f}, {lo, 0.0f, hi, 1.0f}, &view, [&](math::vec2 move) { at.push_back(move.x); });
    return at;
}

} // namespace

TEST_CASE("parallax: drawn where it was placed when the camera looks at it, and passing by at its own pace") {
    Scene s;
    const EntityId far_ = s.create("Far");
    s.transform(far_).position = {10.0f, 2.0f, 0.0f};
    s.set(far_, Light2D{});
    CHECK(lights(s, {30.0f, 12.0f})[0].x == 10.0f); // none yet
    s.set(far_, Parallax2D{.scroll = {0.25f, 0.0f}});
    CHECK(lights(s, {10.0f, 2.0f})[0].x == 10.0f);
    CHECK(lights(s, {10.0f, 2.0f})[0].y == 2.0f);
    CHECK(lights(s, {30.0f, 12.0f})[0].x == 25.0f); // 5 units to the left of the middle instead of 20
    CHECK(lights(s, {30.0f, 12.0f})[0].y == 12.0f); // always in the middle
    s.get<Parallax2D>(far_)->scroll = {2.0f, 1.0f}; // the foreground, twice as fast
    CHECK(lights(s, {30.0f, 12.0f})[0].x == -10.0f);
    CHECK(lights(s, {30.0f, 12.0f})[0].y == 2.0f);
    CHECK(s.worldMatrix(far_).cols[3].x == 10.0f); // only the picture moves

    render::RenderWorld w; // the Scene view has no game camera
    s.buildRenderWorld(w);
    CHECK(w.lights2D[0].center.x == 10.0f);
    s.get<Parallax2D>(far_)->enabled = false;
    CHECK(lights(s, {30.0f, 12.0f})[0].x == 10.0f);
}

TEST_CASE("parallax: the objects under it move with it, and one with its own moves by that alone") {
    Scene s;
    const EntityId group = s.create("Hills"), hill = s.create("Hill", group), cloud = s.create("Cloud", group);
    s.transform(hill).position = {4.0f, 0.0f, 0.0f};
    s.transform(cloud).position = {6.0f, 0.0f, 0.0f};
    s.set(group, Parallax2D{.scroll = {0.5f, 1.0f}});
    s.set(hill, Light2D{});
    s.set(cloud, Light2D{});
    auto at = lights(s, {20.0f, 0.0f});
    CHECK(at[0].x == 14.0f); // as far from each other as they were placed
    CHECK(at[1].x == 16.0f);
    s.set(cloud, Parallax2D{.scroll = {0.0f, 1.0f}});
    at = lights(s, {20.0f, 0.0f});
    CHECK(at[0].x == 14.0f);
    CHECK(at[1].x == 20.0f);
}

TEST_CASE("parallax: moves by whole screen pixels with a pixel-perfect camera, and never back and forth") {
    Scene s;
    const EntityId id = s.create("Far");
    s.transform(id).position = {0.3f, 0.0f, 0.0f};
    for (const float scroll : {0.1f, 0.33f, 0.5f, 0.9f}) {
        s.set(id, Parallax2D{.scroll = {scroll, scroll}});
        render::Camera2D camera;
        camera.zoom = 48.0f;
        float before = -std::numeric_limits<float>::infinity();
        for (int i = 0; i < 2000; ++i) {
            camera.position = {static_cast<float>(i) * 0.0137f, 0.0f};
            const ParallaxView view = ParallaxView::of(camera, 1.0f);
            REQUIRE(view.pixels == 48.0f);
            const float shift = parallaxDraw(s, id, view, nullptr).shift.x * view.pixels;
            CHECK(std::abs(shift - std::round(shift)) < 0.01f);
            // On screen it only ever moves one way, as the camera does.
            const float passed = (view.camera.x * view.pixels) - shift;
            CHECK(passed >= before - 0.01f);
            before = passed;
        }
    }
}

TEST_CASE("parallax: copies cover the view wherever it is, and no more than needed") {
    for (const float camera : {-1000.0f, -3.2f, 0.0f, 7.5f, 5000.25f})
        for (const float period : {0.75f, 4.0f, 50.0f}) {
            const float lo = camera - 10.0f, hi = camera + 10.0f;
            const auto at = copies(period, -period * 0.5f, period * 0.5f, lo, hi); // each touches the next
            REQUIRE(!at.empty());
            CHECK(at.front() - period * 0.5f <= lo);
            CHECK(at.back() + period * 0.5f >= hi);
            CHECK(at.size() <= static_cast<usize>(20.0f / period) + 2);
            for (usize i = 1; i < at.size(); ++i) CHECK(at[i] - at[i - 1] == doctest::Approx(period));
        }
    CHECK(copies(0.0f, -1.0f, 1.0f, 50.0f, 60.0f) == std::vector<float>{0.0f}); // not repeated: itself, seen or not
    CHECK(copies(0.001f, 0.0f, 0.001f, 0.0f, 1000.0f).size() == kMaxParallaxCopies);
    CHECK(copies(10.0f, 0.0f, 1.0f, 2.0f, 8.0f).empty()); // between two of them
}

TEST_CASE("parallax: odd values do no harm") {
    Scene s;
    const EntityId id = s.create("Far");
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (const float v : {nan, inf, -inf, -5.0f, 1.0e30f}) {
        s.set(id, Parallax2D{.scroll = {v, v}, .repeatX = true, .repeatY = true, .repeatSize = {v, v}});
        const ParallaxDraw d = parallaxDraw(s, id, {{3.0f, 4.0f}, 64.0f}, nullptr);
        for (const float x : {d.shift.x, d.shift.y, d.period.x, d.period.y}) CHECK(std::isfinite(x));
        const math::vec4 view{0.0f, 0.0f, 10.0f, 10.0f};
        int n = 0;
        eachParallaxCopy(d.period, {0, 0, 1, 1}, &view, [&](math::vec2) { ++n; });
        CHECK(n <= kMaxParallaxCopies * kMaxParallaxCopies);
    }
}
