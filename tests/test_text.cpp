// Fonts, text layout and glyph atlases (polish 3.1, D-101). No GPU: the atlas's CPU side.
#include <ayana/render/Font.h>
#include <ayana/render/FontCache.h>
#include <doctest/doctest.h>

#include <cmath>
#include <string>

using namespace ayana;
using namespace ayana::render;

namespace {

const Font& inter() {
    static const std::shared_ptr<const Font> font =
        Font::load(std::string(AYANA_SOURCE_DIR) + "/editor/assets/fonts/Inter-Regular.ttf");
    REQUIRE(font);
    return *font;
}

std::string text(const TextLayout& t, usize line) {
    std::string out;
    const TextLayout::Line& l = t.lines.at(line);
    for (usize i = l.first; i < l.first + l.count; ++i) out += static_cast<char>(t.glyphs[i].codepoint);
    return out;
}

} // namespace

TEST_CASE("text: a font's names, embedding setting and metrics") {
    const Font& f = inter();
    CHECK(f.family() == "Inter");
    CHECK(f.style() == "Regular");
    CHECK((embeddingOf(f.embeddingFlags()) == Embedding::Installable));
    CHECK((embeddingOf(0x0002) == Embedding::Restricted));
    CHECK((embeddingOf(0x0004) == Embedding::PreviewAndPrint));
    CHECK((embeddingOf(0x0008) == Embedding::Editable));
    const Font::VMetrics m = f.vmetrics(32);
    CHECK(m.ascent > 20);
    CHECK(m.descent < -4);
    CHECK(m.lineHeight() == doctest::Approx(m.ascent - m.descent + m.lineGap));
    CHECK(f.vmetrics(64).ascent == doctest::Approx(m.ascent * 2).epsilon(0.001));
    CHECK(f.glyphIndex(U'A') != 0);
    CHECK(f.glyphIndex(U'é') != 0);
    CHECK(f.glyphIndex(U'\U0001F600') == 0); // no emoji: the missing-glyph box
    CHECK(f.advance(f.glyphIndex(U'W'), 20) > f.advance(f.glyphIndex(U'i'), 20));
    CHECK_FALSE(Font::fromMemory({1, 2, 3}));
    std::string why;
    CHECK_FALSE(Font::load("/no/such/font.ttf", &why));
    CHECK(why.find("can't read") != std::string::npos);
}

TEST_CASE("text: UTF-8 decoding, bad bytes included") {
    const std::string s = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\xFF" "b\xE2\x82";
    std::u32string out;
    for (usize i = 0; i < s.size();) out += nextCodepoint(s, i);
    CHECK(out == U"aé€\U0001F600�b�");
}

TEST_CASE("text: lines, wrapping and alignment") {
    const Font& f = inter();
    TextStyle style;
    style.size = 20;

    const TextLayout one = layoutText(f, "Hello  world", style);
    REQUIRE(one.lines.size() == 1);
    CHECK(one.glyphs.size() == 10); // spaces take room but draw nothing
    CHECK(one.size.x == doctest::Approx(one.lines[0].width));
    // Each glyph is right of the one before.
    for (usize i = 1; i < one.glyphs.size(); ++i) CHECK(one.glyphs[i].pen.x > one.glyphs[i - 1].pen.x);

    const TextLayout two = layoutText(f, "Hello\nworld", style);
    REQUIRE(two.lines.size() == 2);
    const float lineHeight = f.vmetrics(20).lineHeight();
    CHECK(two.lines[1].baseline - two.lines[0].baseline == doctest::Approx(lineHeight));
    CHECK(two.size.y == doctest::Approx(lineHeight * 2));
    style.lineSpacing = 1.5f;
    const TextLayout spaced = layoutText(f, "Hello\nworld", style);
    CHECK(spaced.lines[1].baseline - spaced.lines[0].baseline == doctest::Approx(lineHeight * 1.5f));
    style.lineSpacing = 1.0f;

    // Words move to the next line; trailing spaces don't count.
    const float hello = layoutText(f, "Hello", style).size.x;
    const TextLayout wrapped = layoutText(f, "Hello world again", style, {hello + 30, 0});
    REQUIRE(wrapped.lines.size() == 3);
    CHECK(text(wrapped, 0) == "Hello");
    CHECK(text(wrapped, 1) == "world");
    CHECK(text(wrapped, 2) == "again");
    for (const TextLayout::Line& l : wrapped.lines) CHECK(l.width <= hello + 30);
    CHECK(wrapped.glyphs[wrapped.lines[1].first].pen.x == doctest::Approx(0)); // a new line starts at the left
    // A word longer than the line breaks between characters; without wrapping it doesn't break.
    const TextLayout longWord = layoutText(f, "Extraordinarily", style, {60, 0});
    CHECK(longWord.lines.size() > 1);
    for (const TextLayout::Line& l : longWord.lines) CHECK(l.width <= 60.01f);
    style.wrap = false;
    CHECK(layoutText(f, "Hello world again", style, {hello + 30, 0}).lines.size() == 1);
    style.wrap = true;

    // Alignment in a box.
    const float w = layoutText(f, "Hi", style).size.x;
    style.align = TextAlign::Center;
    CHECK(layoutText(f, "Hi", style, {200, 0}).glyphs[0].pen.x == doctest::Approx((200 - w) / 2).epsilon(0.02));
    style.align = TextAlign::Right;
    const TextLayout right = layoutText(f, "Hi", style, {200, 0});
    CHECK(right.lines[0].width + right.glyphs[0].pen.x == doctest::Approx(200).epsilon(0.001));
    style.align = TextAlign::Left;
    style.valign = TextVAlign::Bottom;
    const TextLayout bottom = layoutText(f, "Hi", style, {200, 100});
    CHECK(bottom.lines[0].baseline > 100 - lineHeight);
    CHECK(bottom.lines[0].baseline < 100);
    style.valign = TextVAlign::Middle;
    const TextLayout middle = layoutText(f, "Hi", style, {200, 100});
    CHECK(middle.lines[0].baseline == doctest::Approx((bottom.lines[0].baseline + layoutText(f, "Hi", {}, {}).lines[0].baseline * 20 / 16) / 2).epsilon(0.1));

    // Empty text: one empty line.
    const TextLayout empty = layoutText(f, "", style);
    CHECK(empty.glyphs.empty());
    CHECK(empty.lines.size() == 1);
}

TEST_CASE("text: the glyph atlas packs once per glyph and size, and adds pages when full") {
    const Font& f = inter();
    GlyphAtlas atlas(128);
    const AtlasGlyph& a = atlas.glyph(f, f.glyphIndex(U'A'), 24);
    REQUIRE(a.visible);
    CHECK(a.size.x > 10);
    CHECK(a.offset.y < 0); // above the baseline
    CHECK(a.uv.z > a.uv.x);
    CHECK(atlas.pageCount() == 1);
    CHECK(atlas.dirty(0));
    atlas.markClean(0);
    CHECK(&atlas.glyph(f, f.glyphIndex(U'A'), 24.2f) == &a); // the same pixel size: the same glyph
    CHECK_FALSE(atlas.dirty(0));
    CHECK(atlas.glyph(f, f.glyphIndex(U'A'), 25).size.x >= a.size.x);
    CHECK(atlas.dirty(0));
    CHECK_FALSE(atlas.glyph(f, f.glyphIndex(U' '), 24).visible);

    // The coverage is where the uv says.
    const auto page = atlas.coverage(a.page);
    const usize x = static_cast<usize>(a.uv.x * 128 + a.size.x / 2), y = static_cast<usize>(a.uv.y * 128 + a.size.y / 2);
    u32 inside = 0;
    for (usize dy = 0; dy < static_cast<usize>(a.size.y); ++dy)
        for (usize dx = 0; dx < static_cast<usize>(a.size.x); ++dx)
            inside += page[(static_cast<usize>(a.uv.y * 128) + dy) * 128 + static_cast<usize>(a.uv.x * 128) + dx];
    CHECK(inside > 1000);
    (void)x;
    (void)y;

    // Big glyphs fill pages; one bigger than a page isn't drawn.
    for (char32_t c = U'A'; c <= U'Z'; ++c) atlas.glyph(f, f.glyphIndex(c), 60);
    CHECK(atlas.pageCount() > 1);
    CHECK_FALSE(atlas.glyph(f, f.glyphIndex(U'W'), 400).visible);
}
