// Fonts, text layout and glyph atlases (polish 3.1, D-101). No GPU: the atlas's CPU side.
#include <ayana/render/Font.h>
#include <ayana/render/FontCache.h>
#include <doctest/doctest.h>

#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <set>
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

#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>

namespace {

std::vector<u8> fileBytes(const std::string& name) {
    std::ifstream in(std::string(AYANA_SOURCE_DIR) + "/editor/assets/fonts/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void put32(std::vector<u8>& v, usize at, u32 x) {
    for (int i = 0; i < 4; ++i) v[at + static_cast<usize>(i)] = static_cast<u8>(x >> (24 - 8 * i));
}
u32 get32(const std::vector<u8>& v, usize at) {
    return (u32{v[at]} << 24) | (u32{v[at + 1]} << 16) | (u32{v[at + 2]} << 8) | v[at + 3];
}

// A .ttc of these fonts, as font tools write one: a header, each face's offset table and records, then the tables
// (offsets absolute).
std::vector<u8> collection(const std::vector<std::vector<u8>>& fonts) {
    std::vector<u8> out(12 + 4 * fonts.size(), 0);
    out[0] = 't';
    out[1] = 't';
    out[2] = 'c';
    out[3] = 'f';
    put32(out, 4, 0x00010000);
    put32(out, 8, static_cast<u32>(fonts.size()));
    std::vector<usize> headers;
    for (usize f = 0; f < fonts.size(); ++f) {
        put32(out, 12 + 4 * f, static_cast<u32>(out.size()));
        headers.push_back(out.size());
        const usize count = (usize{fonts[f][4]} << 8) | fonts[f][5];
        out.insert(out.end(), fonts[f].begin(), fonts[f].begin() + static_cast<std::ptrdiff_t>(12 + 16 * count));
    }
    for (usize f = 0; f < fonts.size(); ++f) {
        const usize count = (usize{fonts[f][4]} << 8) | fonts[f][5];
        for (usize t = 0; t < count; ++t) {
            const usize rec = headers[f] + 12 + 16 * t;
            const u32 off = get32(out, rec + 8), len = get32(out, rec + 12);
            while (out.size() % 4) out.push_back(0);
            put32(out, rec + 8, static_cast<u32>(out.size()));
            out.insert(out.end(), fonts[f].begin() + off, fonts[f].begin() + off + len);
        }
    }
    return out;
}

} // namespace

TEST_CASE("text: describing font files, collections, and taking a face out of one") {
    const std::vector<u8> inter = fileBytes("Inter-Regular.ttf"), mono = fileBytes("JetBrainsMono-Regular.ttf");
    const FontFileInfo one = describeFont(inter);
    CHECK((one.format == FontFormat::TrueType));
    REQUIRE(one.faces.size() == 1);
    CHECK(one.faces[0].family == "Inter");
    CHECK_FALSE(one.faces[0].monospace);
    CHECK(describeFont(mono).faces.at(0).monospace);
    CHECK(describeFont({1, 2, 3}).faces.empty());

    const std::vector<u8> ttc = collection({inter, mono});
    const FontFileInfo both = describeFont(ttc);
    CHECK((both.format == FontFormat::Collection));
    REQUIRE(both.faces.size() == 2);
    CHECK(both.faces[1].family == "JetBrains Mono");
    CHECK(both.faces[1].index == 1);
    // stb_truetype reads a collection's first face; the second, taken out, is a font of its own.
    CHECK(Font::fromMemory(ttc)->family() == "Inter");
    const std::shared_ptr<const Font> second = Font::fromMemory(extractFontFace(ttc, 1));
    REQUIRE(second);
    CHECK(second->family() == "JetBrains Mono");
    CHECK(second->glyphIndex(U'M') != 0);
    CHECK(extractFontFace(ttc, 2).empty());
    CHECK(extractFontFace(inter, 0) == inter);

    // Scanning folders: every face of every font file, sorted; other files skipped.
    const auto dir = std::filesystem::temp_directory_path() / ("ayana-fonts-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(dir / "sub");
    std::ofstream(dir / "Pair.TTC", std::ios::binary).write(reinterpret_cast<const char*>(ttc.data()),
                                                             static_cast<std::streamsize>(ttc.size()));
    std::ofstream(dir / "sub" / "Inter.ttf", std::ios::binary)
        .write(reinterpret_cast<const char*>(inter.data()), static_cast<std::streamsize>(inter.size()));
    std::ofstream(dir / "notes.txt") << "not a font";
    std::ofstream(dir / "broken.otf") << "not a font either";
    const std::vector<InstalledFont> found = findInstalledFonts({dir, dir / "missing"});
    REQUIRE(found.size() == 3);
    CHECK(found[0].face.family == "Inter");
    CHECK(found[2].face.family == "JetBrains Mono");
    CHECK((found[2].format == FontFormat::Collection));
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    CHECK_FALSE(systemFontFolders().empty());
}

// --- Every script (D-441) ---

namespace {

const Font& noto(const char* script) {
    static std::map<std::string, std::shared_ptr<const Font>> fonts;
    std::shared_ptr<const Font>& font = fonts[script];
    if (!font) font = Font::load(std::string(AYANA_SOURCE_DIR) + "/tests/fonts/NotoSans" + script + "-Regular.ttf");
    REQUIRE(font);
    return *font;
}

} // namespace

TEST_CASE("text: Hebrew runs from right to left, and numbers in it from left to right") {
    const Font& f = noto("Hebrew");
    TextStyle style;
    style.size = 20;
    const TextLayout t = layoutText(f, "אבג 12", style, {300, 0}); // read: alef, bet, gimel, then twelve
    REQUIRE(t.lines.size() == 1);
    CHECK(t.lines[0].rtl);
    REQUIRE(t.cells.size() == 6);
    CHECK(t.cells[0].left > t.cells[1].left);
    CHECK(t.cells[1].left > t.cells[2].left);
    CHECK(t.cells[4].left < t.cells[5].left); // 1 before 2
    CHECK(t.cells[5].right <= t.cells[2].left); // and both left of the word
    CHECK_FALSE(t.cells[4].rtl);
    // Align Left is where reading begins: the right edge. Right is the other.
    CHECK(t.cells[0].right == doctest::Approx(300).epsilon(0.001));
    CHECK(t.carets[0].x == doctest::Approx(300).epsilon(0.001));
    CHECK(t.carets[1].x == doctest::Approx(t.cells[0].left));
    style.align = TextAlign::Right;
    CHECK(layoutText(f, "אבג 12", style, {300, 0}).cells[4].left == doctest::Approx(0).epsilon(0.001));
    style.align = TextAlign::Center;
    const TextLayout middle = layoutText(f, "אבג", style, {300, 0});
    CHECK(middle.cells[0].right + middle.cells[2].left == doctest::Approx(300).epsilon(0.001));
    // Each paragraph by its own first letter; Direction decides for all.
    style.align = TextAlign::Left;
    const TextLayout two = layoutText(f, "אב\n12", style, {300, 0});
    REQUIRE(two.lines.size() == 2);
    CHECK(two.lines[0].rtl);
    CHECK_FALSE(two.lines[1].rtl);
    style.direction = TextDirection::RightToLeft;
    CHECK(layoutText(f, "אב\n12", style, {300, 0}).lines[1].rtl);
    CHECK(layoutText(f, "12", style, {300, 0}).cells[1].right == doctest::Approx(300).epsilon(0.001));
    style.direction = TextDirection::LeftToRight;
    CHECK_FALSE(layoutText(f, "אב", style, {300, 0}).lines[0].rtl);
}

TEST_CASE("text: Arabic letters join, and accents take no room of their own") {
    const Font& f = noto("Arabic");
    TextStyle style;
    style.size = 32;
    // Beh in a word isn't the glyph of beh alone, and has three looks: first, inside and last.
    const TextLayout word = layoutText(f, "ببب", style);
    REQUIRE(word.cells.size() == 3);
    const TextLayout one = layoutText(f, "ب", style);
    CHECK(word.size.x < one.size.x * 3 * 0.9f);
    std::set<u32> looks;
    for (const TextLayout::Glyph& g : word.glyphs) looks.insert(g.glyph);
    CHECK(looks.size() >= 3);
    // Lam and alef become one: each has half of it for the caret.
    const TextLayout both = layoutText(f, "لا", style);
    REQUIRE(both.cells.size() == 2);
    CHECK(both.cells[0].left >= both.cells[1].right - 0.01f);
    CHECK(both.cells[1].right > both.cells[1].left);
    // A fatha over beh: the same width as without.
    const TextLayout marked = layoutText(f, "بَ", style);
    REQUIRE(marked.cells.size() == 2);
    CHECK(marked.size.x == doctest::Approx(one.size.x).epsilon(0.001));
    CHECK(marked.cells[1].joined);
    CHECK(marked.cells[1].left == marked.cells[1].right);
    CHECK(marked.glyphs.size() > one.glyphs.size());
    // Room between letters would tear them.
    style.letterSpacing = 5;
    CHECK(layoutText(f, "ببب", style).size.x == doctest::Approx(word.size.x));
}

TEST_CASE("text: Devanagari vowels move before their letter, and letters combine") {
    const Font& f = noto("Devanagari");
    TextStyle style;
    style.size = 32;
    // "ki": the vowel is typed after the letter and drawn before it.
    const TextLayout ki = layoutText(f, "कि", style);
    REQUIRE(ki.glyphs.size() == 2);
    const u32 ka = f.glyphIndex(U'क');
    CHECK(ki.glyphs[1].glyph == ka);
    CHECK(ki.glyphs[1].pen.x > ki.glyphs[0].pen.x);
    // Ka, virama, ssa: one shape, narrower than the two letters.
    CHECK(layoutText(f, "क्ष", style).glyphs.size() == 1);
    CHECK_FALSE(layoutText(f, "नमस्ते दुनिया", style).lines[0].rtl);
}

TEST_CASE("text: shaped text wraps at words, in either direction, and long words are cut") {
    const Font& f = noto("Hebrew");
    TextStyle style;
    style.size = 20;
    const float word = layoutText(f, "שלום", style).size.x;
    const TextLayout t = layoutText(f, "שלום שלום שלום", style, {word * 2.3f, 0});
    REQUIRE(t.lines.size() == 2);
    CHECK(t.cells[0].line == 0);
    CHECK(t.cells[5].line == 0);
    CHECK(t.cells[10].line == 1); // the third word
    CHECK(t.cells[10].right == doctest::Approx(word * 2.3f).epsilon(0.001)); // begins at the right again
    CHECK(t.lines[1].baseline > t.lines[0].baseline);
    CHECK(layoutText(f, "שלוםשלוםשלום", style, {word * 1.5f, 0}).lines.size() >= 2);
    const TextLayout hinted = layoutText(f, "שלום\u200Bשלום", style, {word * 1.5f, 0}); // a line may end at a zero-width space
    REQUIRE(hinted.lines.size() == 2);
    CHECK(hinted.cells[5].line == 1);
    CHECK(hinted.cells[3].line == 0);
    const TextLayout ends = layoutText(f, "שלום\n", style);
    CHECK(ends.lines.size() == 2);
    CHECK(ends.carets.back().line == 1);
    for (const float width : {1.0f, 5.0f, 40.0f}) CHECK(layoutText(f, "ש ל ום\r\n\n", style, {width, 0}).carets.size() == 10); // any width ends
}

TEST_CASE("text: characters the first font lacks come from the next, each glyph knowing which") {
    const Font* fonts[] = {&inter(), &noto("Hebrew"), &noto("Arabic")};
    TextStyle style;
    style.size = 24;
    const TextLayout t = layoutText(fonts, "Hi שלום سلام", style);
    REQUIRE(t.glyphs.size() >= 9);
    std::set<u32> used;
    for (const TextLayout::Glyph& g : t.glyphs) {
        used.insert(g.font);
        CHECK(g.glyph != 0);
    }
    CHECK(used == std::set<u32>{0, 1, 2});
    CHECK_FALSE(t.lines[0].rtl); // it began with a Latin letter
    // Text all in the first font is laid out as with it alone.
    const TextLayout a = layoutText(fonts, "Tomato: 3.50", style), b = layoutText(inter(), "Tomato: 3.50", style);
    CHECK(a.size.x == doctest::Approx(b.size.x).epsilon(0.02));
    // Nonsense stays within bounds: lone joiners, marks, direction signs that are never closed.
    for (const char* odd : {"\u200D", "\u0301", "\u202E\u202Eab", "\u2067א", "ab\u200F", "\u05D0\t\u05D1", "\xFF\u05D0\xC3"}) {
        const TextLayout o = layoutText(fonts, odd, style, {30, 0});
        CHECK(o.carets.size() == o.cells.size() + 1);
        CHECK(o.lines.size() >= 1);
    }
}

// --- Emoji (D-442) ---

namespace {

// How much of each color a picture has, where it's seen at all.
struct Look {
    float r = 0, g = 0, b = 0, seen = 0;
};
Look lookOf(const Font::Bitmap& b) {
    Look l;
    for (usize i = 0; i + 3 < b.rgba.size(); i += 4) {
        const float a = static_cast<float>(b.rgba[i + 3]) / 255.0f;
        l.r += static_cast<float>(b.rgba[i]) * a;
        l.g += static_cast<float>(b.rgba[i + 1]) * a;
        l.b += static_cast<float>(b.rgba[i + 2]) * a;
        l.seen += a;
    }
    if (l.seen > 0) l = {l.r / l.seen, l.g / l.seen, l.b / l.seen, l.seen};
    return l;
}

std::shared_ptr<const Font> emojiFont(const char* name) {
    std::string why;
    std::shared_ptr<const Font> f = Font::load(std::string(AYANA_SOURCE_DIR) + "/tests/fonts/NotoColorEmoji-" + name + ".ttf", &why);
    REQUIRE_MESSAGE(f, why);
    return f;
}

} // namespace

TEST_CASE("text: emoji in color, from shapes and from pictures, and the same look from both") {
    CHECK_FALSE(inter().colored());
    const std::shared_ptr<const Font> shapes = emojiFont("Few"), pictures = emojiFont("Pictures");
    CHECK(shapes->colored());
    CHECK(pictures->colored());
    Look looks[2];
    for (int i = 0; i < 2; ++i) {
        const Font& f = i ? *pictures : *shapes;
        const Font::Bitmap b = f.rasterize(f.glyphIndex(U'\U0001F34E'), 64); // a red apple
        REQUIRE(b.rgba.size() == static_cast<usize>(b.width) * static_cast<usize>(b.height) * 4);
        CHECK(b.coverage.empty());
        CHECK(b.width > 50);
        CHECK(b.width < 100);
        CHECK(b.top < 0); // above the line
        CHECK(b.rgba[3] == 0); // room around it
        looks[i] = lookOf(b);
        CHECK(looks[i].r > looks[i].g * 1.5f);
        CHECK(looks[i].r > 150);
        // The leaf is at the top, the right way up: more green there than at the bottom.
        const auto green = [&](int from, int to) {
            int n = 0;
            for (int y = from; y < to; ++y)
                for (int x = 0; x < b.width; ++x) {
                    const u8* p = &b.rgba[(static_cast<usize>(y) * static_cast<usize>(b.width) + static_cast<usize>(x)) * 4];
                    n += p[3] > 128 && p[1] > p[0] ? 1 : 0;
                }
            return n;
        };
        CHECK(green(0, b.height / 3) > green(b.height * 2 / 3, b.height) + 10);
        // Small and large ones cover the same share.
        const float large = lookOf(f.rasterize(f.glyphIndex(U'\U0001F34E'), 200)).seen / (200.0f * 200.0f), small = looks[i].seen / (64.0f * 64.0f);
        CHECK(large == doctest::Approx(small).epsilon(0.05));
    }
    CHECK(looks[0].r == doctest::Approx(looks[1].r).epsilon(0.06));
    CHECK(looks[0].seen == doctest::Approx(looks[1].seen).epsilon(0.08));
}

TEST_CASE("text: emoji made of several characters are one glyph and one step for the caret") {
    const std::shared_ptr<const Font> emoji = emojiFont("Few");
    const Font* fonts[] = {&inter(), emoji.get()};
    TextStyle style;
    style.size = 24;
    for (const char* one : {"\U0001F34E", "\U0001F469\u200D\U0001F680", "\U0001F1F5\U0001F1F9", "\U0001F44D\U0001F3FD", "1\uFE0F\u20E3", "\u2764\uFE0F"}) {
        CAPTURE(one);
        const TextLayout t = layoutText(fonts, one, style);
        usize drawn = 0;
        for (const TextLayout::Glyph& g : t.glyphs) {
            CHECK(g.font == 1);
            drawn += emoji->rasterize(g.glyph, 24).rgba.empty() ? 0 : 1;
        }
        CHECK(drawn == 1);
        for (usize i = 1; i < t.cells.size(); ++i) CHECK(t.cells[i].joined);
        CHECK(t.cells[0].right == doctest::Approx(t.size.x));
    }
    // Two flags are two; a digit alone stays the text's own; letters round a joiner aren't joined.
    const TextLayout flags = layoutText(fonts, "\U0001F1F5\U0001F1F9\U0001F1F5\U0001F1F9", style);
    CHECK_FALSE(flags.cells[2].joined);
    CHECK(flags.cells[3].joined);
    CHECK(layoutText(fonts, "1\U0001F34E", style).glyphs[0].font == 0);
    const TextLayout spaced = layoutText(fonts, "\U0001F34E a", style);
    CHECK(spaced.cells[1].right - spaced.cells[1].left < 24 * 0.4f); // the text's own space, not the emoji font's wide one
    CHECK_FALSE(joinsPrevious(std::u32string_view(U"\u0628\u200D\u0628"), 2));
}

TEST_CASE("text: an atlas keeps emoji apart from letters, and their shapes with the letters") {
    const std::shared_ptr<const Font> emoji = emojiFont("Few");
    GlyphAtlas atlas(128);
    const u32 apple = emoji->glyphIndex(U'\U0001F34E');
    const AtlasGlyph picture = atlas.glyph(*emoji, apple, 32), shape = atlas.glyph(*emoji, apple, 32, true);
    CHECK(picture.color);
    CHECK_FALSE(shape.color);
    CHECK(picture.page != shape.page);
    CHECK(picture.size.x == shape.size.x);
    CHECK(atlas.colors(picture.page));
    CHECK(atlas.coverage(picture.page).size() == 128 * 128 * 4);
    CHECK(atlas.coverage(shape.page).size() == 128 * 128);
    const usize pages = atlas.pageCount();
    CHECK(atlas.glyph(inter(), inter().glyphIndex(U'a'), 32).page == shape.page); // each kind goes on in its own page
    CHECK(atlas.glyph(*emoji, emoji->glyphIndex(U'\U0001F600'), 32).page == picture.page);
    CHECK(atlas.pageCount() == pages);
}

TEST_CASE("text: a damaged emoji font is refused or draws something, and never more than it may") {
    for (const char* name : {"Few", "Pictures"}) {
        const std::string path = std::string(AYANA_SOURCE_DIR) + "/tests/fonts/NotoColorEmoji-" + name + ".ttf";
        std::ifstream in(path, std::ios::binary);
        const std::vector<char> raw((std::istreambuf_iterator<char>(in)), {});
        REQUIRE(raw.size() > 1000);
        std::mt19937 random(7);
        for (int round = 0; round < 60; ++round) {
            std::vector<u8> bad(raw.begin(), raw.end());
            for (int i = 0; i < 12; ++i) bad[random() % bad.size()] = static_cast<u8>(random());
            if (round % 5 == 0) bad.resize(bad.size() / 2 + random() % (bad.size() / 2));
            const std::shared_ptr<const Font> f = Font::fromMemory(bad);
            if (!f) continue;
            for (const char32_t c : {U'\U0001F34E', U'\U0001F600', U'\u2764'}) {
                const Font::Bitmap b = f->rasterize(f->glyphIndex(c), 32);
                CHECK(b.width <= 300);
                CHECK(b.height <= 300);
            }
            CHECK(layoutText(*f, "\U0001F34E\uFE0F a", {}).cells.size() == 4);
        }
    }
}
