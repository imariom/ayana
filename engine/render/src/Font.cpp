// Fonts and text layout (D-101). See Font.h.

#include "ayana/render/Font.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wsign-conversion"
#pragma clang diagnostic ignored "-Wimplicit-fallthrough"
#pragma clang diagnostic ignored "-Wcast-qual"
#pragma clang diagnostic ignored "-Wcast-align"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wunused-function"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-function"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <stb_truetype.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace ayana::render {

struct Font::Info {
    stbtt_fontinfo font{};
};

namespace {

u16 readU16(const u8* p) { return static_cast<u16>((p[0] << 8) | p[1]); }
u32 readU32(const u8* p) {
    return (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16) | (static_cast<u32>(p[2]) << 8) | p[3];
}

// A table of the face at `faceOffset`: its offset in the file and length, or {0, 0}.
std::pair<u32, u32> findTable(const std::vector<u8>& data, u32 faceOffset, const char* tag) {
    if (data.size() < faceOffset + 12) return {0, 0};
    const u16 count = readU16(&data[faceOffset + 4]);
    for (u32 i = 0; i < count; ++i) {
        const u32 rec = faceOffset + 12 + i * 16;
        if (rec + 16 > data.size()) break;
        if (std::equal(tag, tag + 4, reinterpret_cast<const char*>(&data[rec]))) {
            const u32 off = readU32(&data[rec + 8]), len = readU32(&data[rec + 12]);
            if (static_cast<u64>(off) + len <= data.size()) return {off, len};
        }
    }
    return {0, 0};
}

// A name-table string (UTF-16 BE from Unicode / Windows records, else Mac Roman as ASCII) as UTF-8.
std::string nameString(const std::vector<u8>& data, u32 faceOffset, u16 nameId) {
    const auto [off, len] = findTable(data, faceOffset, "name");
    if (!off || len < 6) return {};
    const u8* t = &data[off];
    const u16 count = readU16(t + 2), strings = readU16(t + 4);
    std::string best;
    int bestRank = -1;
    for (u16 i = 0; i < count; ++i) {
        if (6u + (i + 1u) * 12u > len) break;
        const u8* r = t + 6 + i * 12;
        const u16 platform = readU16(r), encoding = readU16(r + 2), language = readU16(r + 4), id = readU16(r + 6);
        const u16 length = readU16(r + 8), offset = readU16(r + 10);
        if (id != nameId || static_cast<u32>(strings) + offset + length > len) continue;
        const u8* s = t + strings + offset;
        const bool utf16 = platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10));
        const int rank = platform == 3 && language == 0x409 ? 3 : platform == 0 ? 2 : platform == 1 ? 1 : 0;
        if (rank <= bestRank || (!utf16 && platform != 1)) continue;
        std::string out;
        if (utf16) {
            for (u16 k = 0; k + 1 < length; k += 2) {
                const u16 c = readU16(s + k);
                if (c < 0x80) out += static_cast<char>(c);
                else if (c < 0x800) {
                    out += static_cast<char>(0xC0 | (c >> 6));
                    out += static_cast<char>(0x80 | (c & 0x3F));
                } else {
                    out += static_cast<char>(0xE0 | (c >> 12));
                    out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
                    out += static_cast<char>(0x80 | (c & 0x3F));
                }
            }
        } else {
            for (u16 k = 0; k < length; ++k) out += s[k] < 0x80 ? static_cast<char>(s[k]) : '?';
        }
        best = std::move(out);
        bestRank = rank;
    }
    return best;
}

} // namespace

std::shared_ptr<const Font> Font::load(const std::filesystem::path& file, std::string* error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        if (error) *error = "can't read " + file.string();
        return nullptr;
    }
    std::vector<u8> data((std::istreambuf_iterator<char>(in)), {});
    return fromMemory(std::move(data), error);
}

std::shared_ptr<const Font> Font::fromMemory(std::vector<u8> data, std::string* error) {
    std::shared_ptr<Font> font(new Font());
    font->m_data = std::move(data);
    font->m_info = std::make_unique<Info>();
    const int offset = font->m_data.size() >= 12 ? stbtt_GetFontOffsetForIndex(font->m_data.data(), 0) : -1;
    if (offset < 0 || !stbtt_InitFont(&font->m_info->font, font->m_data.data(), offset)) {
        if (error) *error = "not a font file stb_truetype can read (TrueType or OpenType)";
        return nullptr;
    }
    const u32 face = static_cast<u32>(offset);
    if (const auto [off, len] = findTable(font->m_data, face, "OS/2"); off && len >= 10)
        font->m_fsType = readU16(&font->m_data[off + 8]);
    font->m_family = nameString(font->m_data, face, 16); // typographic family
    if (font->m_family.empty()) font->m_family = nameString(font->m_data, face, 1);
    font->m_style = nameString(font->m_data, face, 17);
    if (font->m_style.empty()) font->m_style = nameString(font->m_data, face, 2);
    return font;
}

Font::~Font() = default;

Font::VMetrics Font::vmetrics(float px) const {
    int ascent = 0, descent = 0, gap = 0;
    stbtt_GetFontVMetrics(&m_info->font, &ascent, &descent, &gap);
    const float scale = stbtt_ScaleForMappingEmToPixels(&m_info->font, px);
    return {static_cast<float>(ascent) * scale, static_cast<float>(descent) * scale, static_cast<float>(gap) * scale};
}

u32 Font::glyphIndex(char32_t codepoint) const {
    return static_cast<u32>(stbtt_FindGlyphIndex(&m_info->font, static_cast<int>(codepoint)));
}

float Font::advance(u32 glyph, float px) const {
    int adv = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(&m_info->font, static_cast<int>(glyph), &adv, &lsb);
    return static_cast<float>(adv) * stbtt_ScaleForMappingEmToPixels(&m_info->font, px);
}

float Font::kerning(u32 left, u32 right, float px) const {
    const int k = stbtt_GetGlyphKernAdvance(&m_info->font, static_cast<int>(left), static_cast<int>(right));
    return static_cast<float>(k) * stbtt_ScaleForMappingEmToPixels(&m_info->font, px);
}

Font::Bitmap Font::rasterize(u32 glyph, float px) const {
    Bitmap b;
    const float scale = stbtt_ScaleForMappingEmToPixels(&m_info->font, px);
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphBitmapBox(&m_info->font, static_cast<int>(glyph), scale, scale, &x0, &y0, &x1, &y1);
    b.width = std::max(0, x1 - x0);
    b.height = std::max(0, y1 - y0);
    b.left = x0;
    b.top = y0;
    if (b.width == 0 || b.height == 0) return b;
    b.coverage.resize(static_cast<usize>(b.width) * static_cast<usize>(b.height));
    stbtt_MakeGlyphBitmap(&m_info->font, b.coverage.data(), b.width, b.height, b.width, scale, scale,
                          static_cast<int>(glyph));
    return b;
}

Embedding embeddingOf(u16 fsType) {
    if (fsType & 0x0002) return Embedding::Restricted;
    if (fsType & 0x0004) return Embedding::PreviewAndPrint;
    if (fsType & 0x0008) return Embedding::Editable;
    return Embedding::Installable;
}

const char* toString(Embedding e) {
    switch (e) {
    case Embedding::Installable: return "Installable";
    case Embedding::Editable: return "Editable";
    case Embedding::PreviewAndPrint: return "Preview & Print";
    case Embedding::Restricted: return "Restricted";
    }
    return "Installable";
}

char32_t nextCodepoint(std::string_view text, usize& i) {
    const auto byte = [&](usize k) { return static_cast<u8>(text[k]); };
    const u8 c = byte(i++);
    if (c < 0x80) return c;
    int more = c >= 0xF0 && c < 0xF8 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 && c < 0xE0 ? 1 : -1;
    if (more < 0) return 0xFFFD;
    char32_t cp = c & (0x3F >> more);
    for (; more > 0; --more) {
        if (i >= text.size() || (byte(i) & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | (byte(i++) & 0x3F);
    }
    return cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF) ? 0xFFFD : cp;
}

TextLayout layoutText(const Font& font, std::string_view utf8, const TextStyle& style, math::vec2 box) {
    TextLayout out;
    const float px = std::max(1.0f, style.size);
    const Font::VMetrics vm = font.vmetrics(px);
    const float lineHeight = vm.lineHeight() * std::max(0.1f, style.lineSpacing);
    const float limit = style.wrap && box.x > 0.0f ? box.x : 0.0f;

    // Characters of the current line: positions relative to the line's start.
    struct Item {
        u32 glyph;
        char32_t cp;
        float x;   // pen
        float end; // x + advance
    };
    std::vector<Item> line;
    float pen = 0.0f;
    u32 previous = 0;
    std::vector<std::vector<Item>> lines;

    const auto newLine = [&] {
        lines.push_back(std::move(line));
        line.clear();
        pen = 0.0f;
        previous = 0;
    };
    // Breaks the line before the last word that doesn't fit (or before the character, for a word longer than
    // the line), carrying it to the next line.
    const auto wrapIfNeeded = [&] {
        if (limit <= 0.0f || line.empty() || line.back().end <= limit + 0.01f) return;
        usize cut = line.size();
        for (usize k = line.size(); k-- > 1;)
            if (line[k - 1].cp == U' ') {
                cut = k;
                break;
            }
        if (cut == line.size()) cut = line.size() - 1; // no space: break inside the word
        if (cut == 0) return;                           // one character wider than the line: leave it
        std::vector<Item> rest(line.begin() + static_cast<std::ptrdiff_t>(cut), line.end());
        line.resize(cut);
        newLine();
        const float shift = rest.front().x;
        for (Item& it : rest) {
            it.x -= shift;
            it.end -= shift;
        }
        pen = rest.back().end;
        previous = rest.back().glyph;
        line = std::move(rest);
    };

    for (usize i = 0; i < utf8.size();) {
        const char32_t cp = nextCodepoint(utf8, i);
        if (cp == U'\r') continue;
        if (cp == U'\n') {
            newLine();
            continue;
        }
        const char32_t shown = cp == U'\t' ? U' ' : cp;
        const u32 glyph = font.glyphIndex(shown);
        if (previous && glyph) pen += font.kerning(previous, glyph, px);
        const float adv = font.advance(glyph, px) * (cp == U'\t' ? 4.0f : 1.0f);
        line.push_back({glyph, shown, pen, pen + adv});
        pen += adv;
        previous = glyph;
        if (shown != U' ') wrapIfNeeded();
    }
    lines.push_back(std::move(line));

    // Widths without trailing spaces; then placement.
    std::vector<float> widths;
    float widest = 0.0f;
    for (const std::vector<Item>& l : lines) {
        float w = 0.0f;
        for (const Item& it : l)
            if (it.cp != U' ') w = it.end;
        widths.push_back(w);
        widest = std::max(widest, w);
    }
    const float alignWidth = box.x > 0.0f ? box.x : widest;
    out.size = {widest, lineHeight * static_cast<float>(lines.size())};
    float top = 0.0f;
    if (box.y > 0.0f && style.valign == TextVAlign::Middle) top = (box.y - out.size.y) * 0.5f;
    if (box.y > 0.0f && style.valign == TextVAlign::Bottom) top = box.y - out.size.y;
    // The line's own gap is split above and below, so one line of text is centered in its line box.
    const float firstBaseline = top + (lineHeight - (vm.ascent - vm.descent)) * 0.5f + vm.ascent;
    for (usize n = 0; n < lines.size(); ++n) {
        TextLayout::Line l;
        l.first = out.glyphs.size();
        l.width = widths[n];
        l.baseline = firstBaseline + lineHeight * static_cast<float>(n);
        const float x0 = style.align == TextAlign::Center ? (alignWidth - l.width) * 0.5f
                         : style.align == TextAlign::Right ? alignWidth - l.width
                                                            : 0.0f;
        for (const Item& it : lines[n])
            if (it.cp != U' ') out.glyphs.push_back({it.glyph, it.cp, {x0 + it.x, l.baseline}});
        l.count = out.glyphs.size() - l.first;
        out.lines.push_back(l);
    }
    return out;
}

} // namespace ayana::render
