// Fonts and text layout (D-101). See Font.h.

#include "ayana/render/Font.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <tuple>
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

// Bytes of a font: all in memory, or read from a file on demand (scanning installed fonts reads a few KB each).
struct Source {
    const std::vector<u8>* memory = nullptr;
    std::ifstream* file = nullptr;
    u64 size = 0;
    std::vector<u8> read(u64 offset, u64 length) const {
        if (offset >= size) return {};
        length = std::min(length, size - offset);
        if (memory) return {memory->begin() + static_cast<std::ptrdiff_t>(offset),
                            memory->begin() + static_cast<std::ptrdiff_t>(offset + length)};
        std::vector<u8> out(length);
        file->clear();
        file->seekg(static_cast<std::streamoff>(offset));
        file->read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(length));
        out.resize(static_cast<usize>(std::max<std::streamsize>(0, file->gcount())));
        return out;
    }
};

// A table of the face whose offset table is at `faceOffset`: its offset and length, or {0, 0}.
std::pair<u32, u32> findTable(const Source& src, u32 faceOffset, const char* tag) {
    const std::vector<u8> head = src.read(faceOffset, 12);
    if (head.size() < 12) return {0, 0};
    const u16 count = readU16(&head[4]);
    const std::vector<u8> dir = src.read(faceOffset + 12, u64{count} * 16);
    for (u32 i = 0; i + 1 <= count && (i + 1) * 16 <= dir.size(); ++i) {
        const u8* rec = &dir[i * 16];
        if (std::equal(tag, tag + 4, reinterpret_cast<const char*>(rec))) {
            const u32 off = readU32(rec + 8), len = readU32(rec + 12);
            if (static_cast<u64>(off) + len <= src.size) return {off, len};
        }
    }
    return {0, 0};
}

std::vector<u8> table(const Source& src, u32 faceOffset, const char* tag) {
    const auto [off, len] = findTable(src, faceOffset, tag);
    return off ? src.read(off, len) : std::vector<u8>{};
}

// A name-table string (UTF-16 BE from Unicode / Windows records, else Mac Roman as ASCII) as UTF-8.
std::string nameString(const std::vector<u8>& t, u16 nameId) {
    const usize len = t.size();
    if (len < 6) return {};
    const u16 count = readU16(&t[2]), strings = readU16(&t[4]);
    std::string best;
    int bestRank = -1;
    for (u16 i = 0; i < count; ++i) {
        if (6u + (i + 1u) * 12u > len) break;
        const u8* r = &t[6 + i * 12];
        const u16 platform = readU16(r), encoding = readU16(r + 2), language = readU16(r + 4), id = readU16(r + 6);
        const u16 length = readU16(r + 8), offset = readU16(r + 10);
        if (id != nameId || static_cast<usize>(strings) + offset + length > len) continue;
        const u8* str = &t[strings + offset];
        const bool utf16 = platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10));
        const int rank = platform == 3 && language == 0x409 ? 3 : platform == 0 ? 2 : platform == 1 ? 1 : 0;
        if (rank <= bestRank || (!utf16 && platform != 1)) continue;
        std::string out;
        if (utf16) {
            for (u16 k = 0; k + 1 < length; k += 2) {
                const u16 c = readU16(str + k);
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
            for (u16 k = 0; k < length; ++k) out += str[k] < 0x80 ? static_cast<char>(str[k]) : '?';
        }
        best = std::move(out);
        bestRank = rank;
    }
    return best;
}

// The offset tables of every face: one for a plain font, several for a collection.
std::vector<u32> faceOffsets(const Source& src, FontFormat& format) {
    const std::vector<u8> head = src.read(0, 12);
    format = FontFormat::Unknown;
    if (head.size() < 12) return {};
    if (std::equal(head.begin(), head.begin() + 4, "ttcf")) {
        format = FontFormat::Collection;
        const u32 n = std::min<u32>(readU32(&head[8]), 256);
        const std::vector<u8> offs = src.read(12, u64{n} * 4);
        std::vector<u32> out;
        for (u32 i = 0; i * 4 + 4 <= offs.size(); ++i) out.push_back(readU32(&offs[i * 4]));
        return out;
    }
    const u32 tag = readU32(&head[0]);
    if (tag == 0x00010000 || tag == 0x74727565 /* 'true' */) format = FontFormat::TrueType;
    else if (tag == 0x4F54544F /* 'OTTO' */) format = FontFormat::OpenType;
    else return {};
    return {0};
}

FontFace describeFace(const Source& src, u32 offset, i32 index) {
    FontFace f;
    f.index = index;
    const std::vector<u8> name = table(src, offset, "name");
    f.family = nameString(name, 16);
    if (f.family.empty()) f.family = nameString(name, 1);
    f.style = nameString(name, 17);
    if (f.style.empty()) f.style = nameString(name, 2);
    const std::vector<u8> os2 = table(src, offset, "OS/2");
    if (os2.size() >= 10) f.fsType = readU16(&os2[8]);
    if (os2.size() >= 32) f.familyClass = os2[30];
    const std::vector<u8> post = table(src, offset, "post");
    if (post.size() >= 16) f.monospace = readU32(&post[12]) != 0;
    return f;
}

FontFileInfo describe(const Source& src) {
    FontFileInfo info;
    const std::vector<u32> offsets = faceOffsets(src, info.format);
    for (usize i = 0; i < offsets.size(); ++i) {
        FontFace f = describeFace(src, offsets[i], static_cast<i32>(i));
        if (!f.family.empty()) info.faces.push_back(std::move(f));
    }
    if (info.faces.empty()) info.format = FontFormat::Unknown;
    return info;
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
    const Source src{&font->m_data, nullptr, font->m_data.size()};
    const FontFace face = describeFace(src, static_cast<u32>(offset), 0);
    font->m_fsType = face.fsType;
    font->m_family = face.family;
    font->m_style = face.style;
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

const char* toString(FontFormat f) {
    switch (f) {
    case FontFormat::TrueType: return "TTF";
    case FontFormat::OpenType: return "OTF";
    case FontFormat::Collection: return "TTC";
    case FontFormat::Unknown: break;
    }
    return "?";
}

FontFileInfo describeFont(const std::vector<u8>& data) { return describe({&data, nullptr, data.size()}); }

FontFileInfo describeFontFile(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const auto size = static_cast<u64>(std::max<std::streamoff>(0, in.tellg()));
    return describe({nullptr, &in, size});
}

std::vector<u8> extractFontFace(const std::vector<u8>& data, i32 index) {
    const Source src{&data, nullptr, data.size()};
    FontFormat format = FontFormat::Unknown;
    const std::vector<u32> offsets = faceOffsets(src, format);
    if (index < 0 || static_cast<usize>(index) >= offsets.size()) return {};
    if (format != FontFormat::Collection) return data;
    // The face's offset table and table records, then each table, 4-byte aligned, with the records' offsets made
    // relative to the new file.
    const u32 at = offsets[static_cast<usize>(index)];
    if (at + 12 > data.size()) return {};
    const u16 count = readU16(&data[at + 4]);
    const usize headerSize = 12 + usize{count} * 16;
    if (at + headerSize > data.size()) return {};
    std::vector<u8> out(data.begin() + at, data.begin() + static_cast<std::ptrdiff_t>(at + headerSize));
    for (u16 i = 0; i < count; ++i) {
        // An index, not a pointer: `out` grows below, which moves its bytes.
        const usize rec = 12 + usize{i} * 16;
        const u32 off = readU32(&out[rec + 8]), len = readU32(&out[rec + 12]);
        if (static_cast<u64>(off) + len > data.size()) return {};
        while (out.size() % 4) out.push_back(0);
        const u32 now = static_cast<u32>(out.size());
        out[rec + 8] = static_cast<u8>(now >> 24);
        out[rec + 9] = static_cast<u8>(now >> 16);
        out[rec + 10] = static_cast<u8>(now >> 8);
        out[rec + 11] = static_cast<u8>(now);
        out.insert(out.end(), data.begin() + off, data.begin() + static_cast<std::ptrdiff_t>(u64{off} + len));
    }
    while (out.size() % 4) out.push_back(0);
    return out;
}

std::vector<std::filesystem::path> systemFontFolders() {
    namespace fs = std::filesystem;
    std::vector<fs::path> out;
#if defined(_WIN32)
    if (const char* windir = std::getenv("WINDIR")) out.push_back(fs::path(windir) / "Fonts");
    else out.emplace_back("C:/Windows/Fonts");
    if (const char* local = std::getenv("LOCALAPPDATA")) out.push_back(fs::path(local) / "Microsoft/Windows/Fonts");
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    out = {"/System/Library/Fonts", "/Library/Fonts"};
    if (home) out.push_back(fs::path(home) / "Library/Fonts");
#else
    const char* home = std::getenv("HOME");
    out = {"/usr/share/fonts", "/usr/local/share/fonts"};
    if (home) {
        out.push_back(fs::path(home) / ".local/share/fonts");
        out.push_back(fs::path(home) / ".fonts");
    }
#endif
    return out;
}

std::vector<InstalledFont> findInstalledFonts(const std::vector<std::filesystem::path>& folders) {
    namespace fs = std::filesystem;
    std::vector<InstalledFont> out;
    for (const fs::path& folder : folders) {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            std::string ext = it->path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext != ".ttf" && ext != ".otf" && ext != ".ttc") continue;
            const FontFileInfo info = describeFontFile(it->path());
            for (const FontFace& face : info.faces) out.push_back({it->path(), info.format, face});
        }
    }
    std::sort(out.begin(), out.end(), [](const InstalledFont& a, const InstalledFont& b) {
        return std::tie(a.face.family, a.face.style, a.file) < std::tie(b.face.family, b.face.style, b.file);
    });
    return out;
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

std::vector<float> caretStops(const Font& font, std::string_view utf8, float px, float letterSpacing) {
    std::vector<float> out{0.0f};
    float pen = 0.0f;
    u32 previous = 0;
    for (usize i = 0; i < utf8.size();) {
        const char32_t cp = nextCodepoint(utf8, i);
        const char32_t shown = cp == U'\t' ? U' ' : cp;
        const u32 glyph = font.glyphIndex(shown);
        if (previous && glyph) pen += font.kerning(previous, glyph, px);
        pen += font.advance(glyph, px) * (cp == U'\t' ? 4.0f : 1.0f) + letterSpacing;
        previous = glyph;
        out.push_back(pen);
    }
    return out;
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
        u32 index; // which code point of the text
    };
    std::vector<std::pair<u32, usize>> breaks; // line breaks: the code point, the line it ends
    std::vector<u32> returns;                  // '\r' code points: their caret is the next character's
    u32 index = 0;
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

    for (usize i = 0; i < utf8.size(); ++index) {
        const char32_t cp = nextCodepoint(utf8, i);
        if (cp == U'\r') {
            returns.push_back(index);
            continue;
        }
        if (cp == U'\n') {
            breaks.emplace_back(index, lines.size());
            newLine();
            continue;
        }
        const char32_t shown = cp == U'\t' ? U' ' : cp;
        const u32 glyph = font.glyphIndex(shown);
        if (previous && glyph) pen += font.kerning(previous, glyph, px);
        const float adv = font.advance(glyph, px) * (cp == U'\t' ? 4.0f : 1.0f) + style.letterSpacing;
        line.push_back({glyph, shown, pen, pen + adv, index});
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
    // Carets: before each character on its line; a line break's at the end of the line it ends; the last after
    // the last character.
    out.carets.assign(static_cast<usize>(index) + 1, {});
    std::vector<float> lineStart(lines.size()), lineEnd(lines.size());
    for (usize n = 0; n < lines.size(); ++n) {
        const float x0 = style.align == TextAlign::Center ? (alignWidth - widths[n]) * 0.5f
                         : style.align == TextAlign::Right ? alignWidth - widths[n]
                                                            : 0.0f;
        lineStart[n] = x0;
        lineEnd[n] = x0 + (lines[n].empty() ? 0.0f : lines[n].back().end);
        for (const Item& it : lines[n]) out.carets[it.index] = {x0 + it.x, static_cast<u32>(n)};
    }
    for (const auto& [at, n] : breaks) out.carets[at] = {lineEnd[n], static_cast<u32>(n)};
    out.carets[index] = {lineEnd.back(), static_cast<u32>(lines.size() - 1)};
    for (auto it = returns.rbegin(); it != returns.rend(); ++it) out.carets[*it] = out.carets[*it + 1];
    return out;
}

} // namespace ayana::render
