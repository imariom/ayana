#pragma once

// Fonts and text layout for game UI (polish phase 3, D-101). CPU only: no GPU types here, so layout is tested
// without a device. GlyphAtlas (FontCache.h) puts the glyphs on the GPU.

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/reflect/Annotations.h"

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct hb_font_t;

namespace ayana::render {

// A .ttf / .otf font, or the first face of a .ttc, read with stb_truetype. Sizes are em sizes in pixels, as in
// CSS: "16 px" text has a 16-pixel em. Glyphs are found by glyph index (0 is the font's "missing" glyph).
class Font {
public:
    static std::shared_ptr<const Font> load(const std::filesystem::path& file, std::string* error = nullptr);
    static std::shared_ptr<const Font> fromMemory(std::vector<u8> data, std::string* error = nullptr);
    ~Font();
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;

    struct VMetrics {
        float ascent = 0;  // above the baseline (positive)
        float descent = 0; // below it (negative)
        float lineGap = 0;
        float lineHeight() const { return ascent - descent + lineGap; }
    };
    VMetrics vmetrics(float px) const;
    u32 glyphIndex(char32_t codepoint) const; // 0: the font doesn't have it
    float advance(u32 glyph, float px) const;
    float kerning(u32 left, u32 right, float px) const;
    hb_font_t* shaper() const; // HarfBuzz's view of it, for text that needs shaping (D-441)

    struct Bitmap {
        i32 width = 0, height = 0;
        i32 left = 0, top = 0;   // offset of the bitmap's top-left from the pen at the baseline (y down)
        std::vector<u8> coverage; // width * height, 0..255
        std::vector<u8> rgba;     // instead, for a glyph in its own colors: four times that, sRGB, alpha not multiplied in
    };
    Bitmap rasterize(u32 glyph, float px) const;
    bool colored() const; // has emoji, or other glyphs in their own colors (D-442)

    // The OS/2 table's fsType: 0 = installable (may be embedded), bit 1 = restricted (may not be embedded),
    // bit 2 = preview & print, bit 3 = editable; bit 9 = bitmap embedding only. Absent: 0.
    u16 embeddingFlags() const { return m_fsType; }
    // "Inter", "Regular" (from the name table; empty if it has none in English or Unicode).
    const std::string& family() const { return m_family; }
    const std::string& style() const { return m_style; }

private:
    Font() = default;
    std::vector<u8> m_data;
    struct Info;
    std::unique_ptr<Info> m_info;
    u16 m_fsType = 0;
    std::string m_family, m_style;
};

// One face of a font file, described without loading it (the font picker, D-103).
struct FontFace {
    i32 index = 0;              // in a .ttc; 0 otherwise
    std::string family, style;  // "Avenir Next", "Demi Bold"
    u16 fsType = 0;             // the OS/2 embedding setting (embeddingOf)
    bool monospace = false;     // post.isFixedPitch
    u8 familyClass = 0;         // OS/2 sFamilyClass's class: 1-5 and 7 serif, 8 sans, 10 script, 9 and 12 display
};
enum class FontFormat : u8 { Unknown, TrueType, OpenType, Collection };
const char* toString(FontFormat f); // "TTF", "OTF", "TTC"
struct FontFileInfo {
    FontFormat format = FontFormat::Unknown;
    std::vector<FontFace> faces;
};
// Reads only the headers and the name, OS/2 and post tables, so scanning hundreds of files is quick.
FontFileInfo describeFontFile(const std::filesystem::path& file);
FontFileInfo describeFont(const std::vector<u8>& data);
// One face as a file of its own: a .ttc's face `index` with its tables, or the data unchanged for other files.
// Empty if it can't be read. (stb_truetype reads a collection's first face only, so other faces are copied out.)
std::vector<u8> extractFontFace(const std::vector<u8>& data, i32 index);
// The fonts installed on this computer (the system's and the user's font folders), sorted by family and style.
struct InstalledFont {
    std::filesystem::path file;
    FontFormat format = FontFormat::Unknown;
    FontFace face;
};
std::vector<std::filesystem::path> systemFontFolders();
std::vector<InstalledFont> findInstalledFonts(const std::vector<std::filesystem::path>& folders = systemFontFolders());

// What an embeddingFlags() value means for shipping the font inside a game.
enum class Embedding : u8 { Installable, Editable, PreviewAndPrint, Restricted };
Embedding embeddingOf(u16 fsType);
const char* toString(Embedding e);

// Whether character `i` belongs to the one before it: an accent, a vowel sign, the rest of an emoji. Carets pass both at once.
bool joinsPrevious(std::span<const char32_t> text, usize i);

// The next code point of UTF-8 text (advancing `i`); invalid bytes become U+FFFD.
char32_t nextCodepoint(std::string_view text, usize& i);

AYANA_ENUM()
enum class TextAlign : u8 { Left, Center, Right };
AYANA_ENUM()
enum class TextVAlign : u8 { Top, Middle, Bottom };
AYANA_ENUM()
enum class TextDirection : u8 {
    Auto, // as the first letter of each paragraph is read
    LeftToRight,
    RightToLeft, // Arabic, Hebrew
};

struct TextStyle {
    float size = 16.0f;       // em, pixels
    float lineSpacing = 1.0f; // times the font's line height
    TextAlign align = TextAlign::Left; // of text read from right to left: Left is where reading begins, on the right
    TextVAlign valign = TextVAlign::Top;
    bool wrap = true; // break lines to fit the box's width (words, else characters)
    float letterSpacing = 0.0f; // pixels added after each character (polish 3.15); not in scripts whose letters join
    TextDirection direction = TextDirection::Auto;
};

// Text placed in a box: each glyph's pen position (at the baseline), relative to the box's top-left, y down.
struct TextLayout {
    struct Glyph {
        u32 glyph = 0;
        char32_t codepoint = 0;
        math::vec2 pen{};
        u32 font = 0; // which of the fonts given
    };
    struct Line {
        usize first = 0, count = 0; // in `glyphs`
        float width = 0;
        float baseline = 0;
        bool rtl = false; // read from right to left
    };
    std::vector<Glyph> glyphs; // spaces and line breaks aren't included
    std::vector<Line> lines;
    // Where a caret goes before each character (by code point) and after the last (polish 3.24, multi-line text
    // inputs): x from the box's left and the line it's on.
    struct Caret {
        float x = 0;
        u32 line = 0;
    };
    std::vector<Caret> carets;
    // The room each character (by code point) takes: what a selection marks.
    struct Cell {
        float left = 0, right = 0;
        u32 line = 0;
        bool rtl = false;
        bool joined = false; // part of the character before it, such as an accent: no caret goes between them
        float before() const { return rtl ? right : left; } // where a caret before it goes
        float after() const { return rtl ? left : right; }
    };
    std::vector<Cell> cells;
    math::vec2 size{};         // the text's own width and height
};

// `box`: the width wrapping and alignment use (0 = no limit, and alignment is to the widest line) and the
// height vertical alignment uses.
TextLayout layoutText(const Font& font, std::string_view utf8, const TextStyle& style, math::vec2 box = {});
// The same, with a character that the first font lacks taken from the next one that has it (FontCache::fontsFor).
TextLayout layoutText(std::span<const Font* const> fonts, std::string_view utf8, const TextStyle& style, math::vec2 box = {});

} // namespace ayana::render
