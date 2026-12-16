// Sprite frames, pivots and what's skipped outside the view (D-210).
#include <ayana/scene/Sprites.h>
#include <doctest/doctest.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace ayana;

namespace {

render::CachedTexture sheet(std::vector<assets::SpriteFrame> frames = {}) {
    render::CachedTexture t;
    t.width = 64;
    t.height = 32;
    t.frames = std::move(frames);
    return t;
}

math::mat4 at(float x, float y, float degrees = 0.0f, float scale = 1.0f) {
    const float a = degrees * std::numbers::pi_v<float> / 180.0f;
    math::mat4 m = math::mat4::identity();
    m.cols[0] = {std::cos(a) * scale, std::sin(a) * scale, 0, 0};
    m.cols[1] = {-std::sin(a) * scale, std::cos(a) * scale, 0, 0};
    m.cols[3] = {x, y, 0, 1};
    return m;
}

} // namespace

TEST_CASE("sprites: a grid works as before, whether the texture has frames or not") {
    for (const auto& t : {sheet(), sheet({{.x = 1, .y = 1, .width = 5, .height = 5}})}) {
        CHECK(render::frameCount(t, 4, 2) == 8);
        const render::FrameView v = render::frameView(t, 4, 2, 5);
        CHECK(v.uv.x == 0.25f);
        CHECK(v.uv.y == 0.5f);
        CHECK(v.uv.z == 0.5f);
        CHECK(v.uv.w == 1.0f);
        CHECK(v.size.x == 16.0f);
        CHECK(v.pivot.x == 0.5f);
        scene::SpriteRenderer s;
        s.columns = 4;
        s.rows = 2;
        const scene::SpritePlacement p = scene::placeSprite(s, t, at(3, 4));
        CHECK(p.center.x == 3.0f);
        CHECK(p.center.y == 4.0f);
        CHECK(p.size.x == 1.0f);
    }
    const render::FrameView whole = render::frameView(sheet(), 1, 1, 9); // no frames: the image
    CHECK(whole.size.x == 64.0f);
    CHECK(whole.uv.z == 1.0f);
}

TEST_CASE("sprites: a frame of the texture has its own rectangle, and the object is at its pivot") {
    const render::CachedTexture t = sheet({{.width = 8, .height = 8},
                                           {.x = 16, .y = 8, .width = 32, .height = 16, .pivot = {0.0f, 0.0f}}});
    scene::SpriteRenderer s;
    s.firstFrame = 1;
    s.frameCount = 1;
    const scene::SpritePlacement p = scene::placeSprite(s, t, at(10, 20));
    CHECK(p.uv.x == 0.25f);
    CHECK(p.uv.y == 0.25f);
    CHECK(p.uv.z == 0.75f);
    CHECK(p.uv.w == 0.75f);
    CHECK(p.size.x == 2.0f);
    CHECK(p.size.y == 1.0f);
    CHECK(p.center.x == 11.0f); // up and right of its bottom left corner
    CHECK(p.center.y == 20.5f);
    // Turned a quarter and twice as large, around the pivot.
    const scene::SpritePlacement q = scene::placeSprite(s, t, at(10, 20, 90.0f, 2.0f));
    CHECK(q.center.x == doctest::Approx(9.0f));
    CHECK(q.center.y == doctest::Approx(22.0f));
    // Flipped: mirrored at the pivot.
    s.flipX = true;
    CHECK(scene::placeSprite(s, t, at(10, 20)).center.x == 9.0f);
    // Animated through the frames, and past the end stays on the last.
    s.firstFrame = 0;
    s.frameCount = 2;
    s.fps = 1.0f;
    s.time = 1.5f;
    CHECK(scene::spriteRect(s, t).size.x == 2.0f);
    s.firstFrame = 7;
    CHECK(scene::spriteRect(s, t).size.x == 2.0f);
}

TEST_CASE("sprites: only what's surely outside the view is skipped") {
    const math::vec4 view{0, 0, 10, 10};
    CHECK(scene::rectInView({5, 5}, {1, 1}, 0.0f, view));
    CHECK(scene::rectInView({-5, 5}, {12, 1}, 0.0f, view));
    CHECK_FALSE(scene::rectInView({-5, 5}, {2, 1}, 0.0f, view));
    CHECK_FALSE(scene::rectInView({5, 20}, {2, 2}, 0.0f, view));
    // A long sprite above the view reaches into it once it's turned.
    CHECK_FALSE(scene::rectInView({5, 15}, {20, 1}, 0.0f, view));
    CHECK(scene::rectInView({5, 15}, {20, 1}, std::numbers::pi_v<float> * 0.5f, view));
    CHECK(scene::rectInView({-1.5f, 5}, {-4, 1}, 0.0f, view)); // a flipped size
}
