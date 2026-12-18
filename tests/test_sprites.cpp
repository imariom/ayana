// Sprite frames, pivots and what's skipped outside the view (D-210).
#include <ayana/render/Atlas.h>
#include <ayana/scene/Sprites.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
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

TEST_CASE("sprites: packed images keep their pixels, don't overlap and repeat their edges") {
    std::vector<assets::ImageData> images;
    for (u32 i = 0; i < 40; ++i) {
        assets::ImageData im{.width = 1 + (i * 7) % 60, .height = 1 + (i * 13) % 50, .rgba = {}};
        for (u32 p = 0; p < im.width * im.height; ++p)
            for (const u8 v : {static_cast<u8>(i + 1), static_cast<u8>(p), static_cast<u8>(p >> 8), u8{255}}) im.rgba.push_back(v);
        images.push_back(std::move(im));
    }
    std::vector<const assets::ImageData*> list;
    for (const auto& im : images) list.push_back(&im);
    const render::AtlasPage page = render::packAtlas(list, 1024);
    CHECK(page.image.width <= 512);
    CHECK(page.image.height <= 512);
    const auto pixel = [](const assets::ImageData& im, u32 x, u32 y) { return im.rgba.data() + (usize{y} * im.width + x) * 4; };
    usize wrong = 0;
    for (usize i = 0; i < images.size(); ++i) {
        REQUIRE(page.places[i]);
        const auto [px, py] = *page.places[i];
        const assets::ImageData& im = images[i];
        for (i32 y = -2; y < static_cast<i32>(im.height) + 2; ++y)
            for (i32 x = -2; x < static_cast<i32>(im.width) + 2; ++x) {
                const u32 fx = static_cast<u32>(std::clamp(x, 0, static_cast<i32>(im.width) - 1));
                const u32 fy = static_cast<u32>(std::clamp(y, 0, static_cast<i32>(im.height) - 1));
                wrong += std::memcmp(pixel(im, fx, fy), pixel(page.image, static_cast<u32>(static_cast<i32>(px) + x), static_cast<u32>(static_cast<i32>(py) + y)), 4) != 0;
            }
    }
    CHECK(wrong == 0);
    // What doesn't fit is left for the next page.
    const render::AtlasPage small = render::packAtlas(list, 64);
    usize placed = 0;
    for (const auto& p : small.places) placed += p.has_value();
    CHECK(placed > 0);
    CHECK(placed < images.size());
    CHECK(small.image.width == 64);
}

TEST_CASE("sprites: the index of pages packed when a game is built reads back, and a damaged one doesn't (D-274)") {
    render::BuiltAtlas atlas;
    atlas.entries["Sprites/coin.png"] = {.page = "Atlases/0.png", .x = 2, .y = 2, .width = 64, .height = 16, .sourceWidth = 128, .sourceHeight = 32};
    atlas.entries["Sprites/a b.png"] = {.page = "Atlases/1.png", .x = 70, .y = 2, .width = 8, .height = 8, .sourceWidth = 8, .sourceHeight = 8};
    const std::string text = render::writeBuiltAtlasIndex(atlas);
    const auto back = render::parseBuiltAtlasIndex(text);
    REQUIRE(back);
    REQUIRE(back->entries.size() == 2);
    const render::BuiltAtlas::Entry& coin = back->entries.at("Sprites/coin.png");
    CHECK(coin.page == "Atlases/0.png");
    CHECK((coin.x == 2 && coin.y == 2 && coin.width == 64 && coin.height == 16 && coin.sourceWidth == 128 && coin.sourceHeight == 32));
    CHECK(back->entries.at("Sprites/a b.png").x == 70); // spaces in a name
    CHECK(render::writeBuiltAtlasIndex(*back) == text); // the same every time
    CHECK_FALSE(render::parseBuiltAtlasIndex("something else\n"));
    CHECK_FALSE(render::parseBuiltAtlasIndex("ayana-atlases 1\nAtlases/0.png\t2\tx\t4\t4\t4\t4\tc.png\n"));
    CHECK_FALSE(render::parseBuiltAtlasIndex("ayana-atlases 1\nAtlases/0.png\t2\t2\n"));
    CHECK(render::parseBuiltAtlasIndex("ayana-atlases 1\n")->entries.empty());
}

TEST_CASE("sprites: a frame's collision shape becomes the object's, around its pivot (D-213)") {
    const render::CachedTexture t = sheet({{.width = 8, .height = 8},
                                           {.x = 16, .width = 32, .height = 16, .pivot = {0.5f, 0.0f}, .shape = {{0, 16}, {32, 16}, {8, 0}}}});
    scene::SpriteRenderer s;
    CHECK(scene::spriteShape(s, t).empty());
    s.firstFrame = 1;
    std::vector<math::vec2> shape = scene::spriteShape(s, t);
    REQUIRE(shape.size() == 3);
    CHECK(shape[0] == math::vec2{-1.0f, 0.0f}); // the bottom left, beside the pivot at the feet
    CHECK(shape[1] == math::vec2{1.0f, 0.0f});
    CHECK(shape[2] == math::vec2{-0.5f, 1.0f});
    s.flipX = true;
    CHECK(scene::spriteShape(s, t)[2] == math::vec2{0.5f, 1.0f});
    s.columns = 4; // a grid: not the texture's frames
    CHECK(scene::spriteShape(s, t).empty());
}

TEST_CASE("sorting layers: the layer, then the order, then how low it is (D-214)") {
    const std::vector<assets::SortingLayer> layers{{"Back"}, {"Default"}, {"Actors", true}, {"Front"}};
    const auto at = [&](const char* layer, i32 order, float y = 0.0f) { return scene::drawOrder(layers, layer, order, y); };
    constexpr i32 lowest = std::numeric_limits<i32>::min(), highest = std::numeric_limits<i32>::max();
    CHECK(at("Back", highest) < at("", lowest));
    CHECK(at("Default", highest) < at("Actors", lowest));
    CHECK(at("Actors", highest) < at("Front", lowest));
    // Within a layer sorted by Y: the order, then what's lower is in front.
    CHECK(at("Actors", 0, 5.0f) < at("Actors", 0, 4.9f));
    CHECK(at("Actors", 0, -5.0f) < at("Actors", 1, 5.0f));
    CHECK(at("Front", 0, 5.0f) == at("Front", 0, -5.0f));
    // As before without layers; an unknown name is Default, and Default can be anywhere.
    CHECK(scene::drawOrder({}, "", -20, 3.0f) == scene::DrawOrder{-20, 0.0f});
    CHECK(scene::drawOrder({}, "Actors", 7, 3.0f) == scene::DrawOrder{7, 0.0f});
    CHECK(at("", -20, 3.0f) == scene::DrawOrder{-20, 0.0f});
    CHECK(at("Gone", 7) == at("Default", 7));
    // A position that isn't a number can't upset the sort.
    CHECK(at("Actors", 0, std::nanf("")).sortY == 0.0f);
}
