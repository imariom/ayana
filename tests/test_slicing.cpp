// Finding the sprites in a sheet, and shapes around them (D-213).
#include <ayana/assets/Slicing.h>
#include <doctest/doctest.h>

#include <initializer_list>
#include <string_view>
#include <vector>

using namespace ayana;
using namespace ayana::assets;

namespace {

// '#' can be seen, anything else can't.
ImageData drawn(std::initializer_list<std::string_view> rows) {
    ImageData im;
    im.height = static_cast<u32>(rows.size());
    im.width = static_cast<u32>(rows.begin()->size());
    for (const std::string_view r : rows)
        for (const char c : r)
            for (const u8 v : {u8{200}, u8{100}, u8{50}, c == '#' ? u8{255} : u8{0}}) im.rgba.push_back(v);
    return im;
}

bool is(const SpriteFrame& f, i32 x, i32 y, i32 w, i32 h) { return f.x == x && f.y == y && f.width == w && f.height == h; }

} // namespace

TEST_CASE("slicing: a grid gives the whole cells, and leaves out empty ones unless asked") {
    const ImageData im = drawn({"##..##.", "##..##.", "....#..", "......."});
    GridSlice g{.cellWidth = 2, .cellHeight = 2, .pivot = {0.5f, 0.0f}};
    std::vector<SpriteFrame> f = sliceGrid(im, g);
    REQUIRE(f.size() == 3); // the seventh column is no whole cell
    CHECK(is(f[0], 0, 0, 2, 2));
    CHECK(is(f[1], 4, 0, 2, 2));
    CHECK(is(f[2], 4, 2, 2, 2));
    CHECK(f[0].pivot.y == 0.0f);
    g.keepEmpty = true;
    CHECK(sliceGrid(im, g).size() == 6);
    g.margin = 1;
    g.spacing = 1;
    f = sliceGrid(im, g);
    REQUIRE(f.size() == 2);
    CHECK(is(f[1], 4, 1, 2, 2));
    for (const GridSlice& odd : {GridSlice{.cellWidth = 100}, GridSlice{.margin = 2000000000}}) CHECK(sliceGrid(im, odd).empty());
    CHECK(sliceGrid(im, {.cellWidth = 0, .cellHeight = -5}).size() == 9); // at least a pixel: the visible ones
}

TEST_CASE("slicing: gaps separate sprites, in reading order") {
    const ImageData im = drawn({
        "......##...",
        "###...##...",
        "#.#...##.#.",
        "###........",
        "...........",
        ".#......##.",
        "..#......#.",
    });
    std::vector<SpriteFrame> f = sliceGaps(im);
    REQUIRE(f.size() == 4);
    CHECK(is(f[0], 0, 1, 3, 3)); // level with the taller one beside it, and to its left
    CHECK(is(f[1], 6, 0, 2, 3));
    CHECK(is(f[2], 1, 5, 2, 2)); // diagonal neighbors touch
    CHECK(is(f[3], 8, 5, 2, 2));
    CHECK(sliceGaps(im, 1).size() == 5); // the lone pixel too
    // A ring with a dot inside is one sprite; a full image is one frame; an empty one has none.
    CHECK(sliceGaps(drawn({"#####", "#...#", "#.#.#", "#...#", "#####"})).size() == 1);
    REQUIRE(sliceGaps(drawn({"##", "##"})).size() == 1);
    CHECK(sliceGaps(drawn({"..", ".."})).empty());
}

TEST_CASE("slicing: a fitted shape holds everything that can be seen, with few corners") {
    const ImageData box = drawn({"....", ".##.", ".##.", "...."});
    const std::vector<math::vec2> square = fitShape(box, {.width = 4, .height = 4});
    REQUIRE(square.size() == 4);
    for (const math::vec2 p : square) {
        CHECK((p.x == 1.0f || p.x == 3.0f));
        CHECK((p.y == 1.0f || p.y == 3.0f));
    }
    ImageData disc{.width = 40, .height = 40, .rgba = std::vector<u8>(40 * 40 * 4)};
    for (u32 y = 0; y < 40; ++y)
        for (u32 x = 0; x < 40; ++x) {
            const float dx = static_cast<float>(x) - 19.5f, dy = static_cast<float>(y) - 19.5f;
            disc.rgba[(y * 40 + x) * 4 + 3] = dx * dx + dy * dy < 300.0f ? 255 : 0;
        }
    // With room around it, and in the tight frame slicing by gaps gives it.
    const std::vector<SpriteFrame> tight = sliceGaps(disc);
    REQUIRE(tight.size() == 1);
    for (const SpriteFrame& f : {SpriteFrame{.width = 40, .height = 40}, tight[0]}) {
        const std::vector<math::vec2> round = fitShape(disc, f);
        CHECK(round.size() == 8);
        usize outside = 0;
        float area = 0.0f;
        for (usize i = 0; i < round.size(); ++i) {
            const math::vec2 a = round[i], b = round[(i + 1) % round.size()];
            area += (a.x * b.y - a.y * b.x) * 0.5f;
            CHECK((a.x >= 0.0f && a.y >= 0.0f && a.x <= static_cast<float>(f.width) && a.y <= static_cast<float>(f.height)));
            for (i32 y = 0; y < f.height; ++y)
                for (i32 x = 0; x < f.width; ++x)
                    if (disc.rgba[static_cast<usize>((y + f.y) * 40 + x + f.x) * 4 + 3]) {
                        const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
                        outside += (b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x) < 0.0f;
                    }
        }
        CHECK(outside == 0);
        CHECK(area < 942.0f * 1.15f); // and not much more than the disc
    }
    CHECK(fitShape(drawn({"..", ".."}), {.width = 2, .height = 2}).empty());
    CHECK(fitShape(box, {.x = 2, .y = 2, .width = 50, .height = 50}).size() == 4); // past the image's edge
}
