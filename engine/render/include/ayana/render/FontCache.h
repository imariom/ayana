#pragma once

// Glyphs on the GPU (D-101): each font's glyphs are rasterized when first used, per pixel size, into atlas pages
// (white, with the glyph's coverage as alpha, so the sprite pipeline draws text; emoji in pages of their own colors, D-442). FontCache loads the project's
// font assets and keeps their atlases.

#include "ayana/assets/AssetDatabase.h"
#include "ayana/render/Font.h"
#include "ayana/rhi/Device.h"

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::render {

// Where a glyph is in the atlas, and how to place it: its bitmap's top-left is pen + offset (y down).
struct AtlasGlyph {
    u32 page = 0;
    math::vec4 uv{};      // u0, v0, u1, v1 (v down)
    math::vec2 size{};    // pixels
    math::vec2 offset{};  // from the pen at the baseline
    bool visible = false; // false: nothing to draw (a space, or too big for a page)
    bool color = false;   // in its own colors, which the text's don't change
};

// The CPU side: pages of coverage, packed in rows (shelves).
class GlyphAtlas {
public:
    explicit GlyphAtlas(u32 pageSize = 512) : m_pageSize(pageSize) {}
    // Rasterizes and packs it the first time. `px` is rounded to whole pixels, so text is crisp. `shape`: an emoji's shape alone, for its shadow and outline.
    const AtlasGlyph& glyph(const Font& font, u32 glyph, float px, bool shape = false);

    u32 pageSize() const { return m_pageSize; }
    usize pageCount() const { return m_pages.size(); }
    std::span<const u8> coverage(usize page) const { return m_pages[page].pixels; } // one byte a pixel; four (sRGB and alpha) when it's a page of colors
    bool colors(usize page) const { return m_pages[page].color; }
    // Changed since markClean (new glyphs): its texture must be made again.
    bool dirty(usize page) const { return m_pages[page].dirty; }
    void markClean(usize page) { m_pages[page].dirty = false; }
    usize glyphCount() const { return m_glyphs.size(); }

private:
    struct Page {
        std::vector<u8> pixels;
        bool color = false;
        u32 shelfY = 0, shelfHeight = 0, cursorX = 0;
        bool dirty = true;
    };
    bool place(Page& page, u32 w, u32 h, u32& x, u32& y);

    u32 m_pageSize;
    std::vector<Page> m_pages;
    std::unordered_map<u64, AtlasGlyph> m_glyphs; // (glyph << 32) | shape << 31 | px
};

class FontCache {
public:
    // Without a device (headless runs, tests) fonts load and glyphs are placed, but page() gives no texture.
    void init(rhi::Device* device, const assets::AssetDatabase* database);
    void shutdown();

    struct Entry {
        std::shared_ptr<const Font> font;
        GlyphAtlas atlas;
        std::vector<rhi::TextureHandle> pages;
        i64 modified = 0;
        bool failed = false;
    };
    // A font asset, loaded on first use (null if it isn't one or can't be read; the reason is logged once).
    Entry* get(std::string_view path);
    // A font from a file outside the project (tests, the editor's font previews).
    Entry* getFile(const std::filesystem::path& file);
    // The font text uses when it names none: Fonts/Inter-Regular.ttf when the project has it, else its first
    // font asset. Null when the project has no fonts.
    Entry* defaultFont();
    // The fonts `text` needs, `first` before all: characters it lacks come from the project's other fonts, in their paths' order (D-441), so that a translation
    // shows without a font being chosen for every text. What no font has stays the first one's empty box.
    std::vector<Entry*> fontsFor(Entry& first, std::string_view text);
    // layoutText with those; each glyph's `font` counts in them.
    static TextLayout layout(std::span<Entry* const> fonts, std::string_view text, const TextStyle& style, math::vec2 box = {});

    // The texture of an atlas page, with this frame's new glyphs (call after placing the frame's text).
    rhi::TextureHandle page(Entry& entry, u32 index);

    // Reloads changed font files (after AssetDatabase::refresh()).
    void onAssetsChanged(std::span<const assets::AssetChange> changes);

private:
    void releaseTextures(Entry& e);
    void collect(); // destroys retired textures the GPU can no longer be using

    rhi::Device* m_device = nullptr;
    const assets::AssetDatabase* m_database = nullptr;
    std::unordered_map<std::string, std::unique_ptr<Entry>> m_fonts;
    std::unordered_map<char32_t, Entry*> m_having; // which of the project's fonts has a character that some other lacks (+ kAsEmoji: an emoji of it); null: none
    struct Retired {
        rhi::TextureHandle texture;
        u64 frame;
    };
    std::vector<Retired> m_retired;
};

} // namespace ayana::render
