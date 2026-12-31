// Glyph atlases and font assets (D-101). See FontCache.h.

#include "ayana/render/FontCache.h"

#include "ayana/core/Log.h"

#include <algorithm>
#include <cmath>

namespace ayana::render {

// --- GlyphAtlas ----------------------------------------------------------------------------------------------

bool GlyphAtlas::place(Page& page, u32 w, u32 h, u32& x, u32& y) {
    constexpr u32 kPad = 1; // keeps linear filtering from bleeding between glyphs
    if (page.cursorX + w + kPad > m_pageSize) { // next shelf
        page.shelfY += page.shelfHeight;
        page.shelfHeight = 0;
        page.cursorX = 0;
    }
    if (page.shelfY + h + kPad > m_pageSize || w + kPad > m_pageSize) return false;
    x = page.cursorX + kPad;
    y = page.shelfY + kPad;
    page.cursorX += w + kPad;
    page.shelfHeight = std::max(page.shelfHeight, h + kPad);
    return true;
}

const AtlasGlyph& GlyphAtlas::glyph(const Font& font, u32 glyph, float px) {
    const u32 size = static_cast<u32>(std::clamp(std::lround(px), 1l, 4096l));
    const u64 key = (u64{glyph} << 32) | size;
    if (const auto it = m_glyphs.find(key); it != m_glyphs.end()) return it->second;
    AtlasGlyph out;
    const Font::Bitmap bitmap = font.rasterize(glyph, static_cast<float>(size));
    if (bitmap.width > 0 && bitmap.height > 0) {
        const u32 w = static_cast<u32>(bitmap.width), h = static_cast<u32>(bitmap.height);
        u32 x = 0, y = 0;
        usize index = m_pages.size();
        if (!m_pages.empty() && place(m_pages.back(), w, h, x, y)) {
            index = m_pages.size() - 1;
        } else {
            Page fresh;
            fresh.coverage.assign(usize{m_pageSize} * m_pageSize, 0);
            if (place(fresh, w, h, x, y)) m_pages.push_back(std::move(fresh));
            else index = usize(-1); // bigger than a page: not drawn
        }
        if (index != usize(-1)) {
            Page& page = m_pages[index];
            for (u32 row = 0; row < h; ++row)
                std::copy_n(&bitmap.coverage[usize{row} * w], w, &page.coverage[usize{y + row} * m_pageSize + x]);
            page.dirty = true;
            const float inv = 1.0f / static_cast<float>(m_pageSize);
            out.page = static_cast<u32>(index);
            out.uv = {static_cast<float>(x) * inv, static_cast<float>(y) * inv, static_cast<float>(x + w) * inv,
                      static_cast<float>(y + h) * inv};
            out.size = {static_cast<float>(w), static_cast<float>(h)};
            out.offset = {static_cast<float>(bitmap.left), static_cast<float>(bitmap.top)};
            out.visible = true;
        }
    }
    return m_glyphs.emplace(key, out).first->second;
}

// --- FontCache -----------------------------------------------------------------------------------------------

void FontCache::init(rhi::Device* device, const assets::AssetDatabase* database) {
    m_device = device;
    m_database = database;
}

void FontCache::releaseTextures(Entry& e) {
    const u64 frame = m_device ? m_device->frameNumber() : 0;
    for (rhi::TextureHandle t : e.pages)
        if (t) m_retired.push_back({t, frame});
    e.pages.clear();
}

void FontCache::shutdown() {
    if (!m_device) {
        m_fonts.clear();
        m_having.clear();
        return;
    }
    for (auto& [path, e] : m_fonts)
        for (rhi::TextureHandle t : e->pages)
            if (t) m_device->destroy(t);
    for (const Retired& r : m_retired) m_device->destroy(r.texture);
    m_retired.clear();
    m_fonts.clear();
    m_having.clear();
    m_device = nullptr;
}

void FontCache::collect() {
    const u64 now = m_device->frameNumber();
    std::erase_if(m_retired, [&](const Retired& r) {
        if (now < r.frame + 4) return false; // more than the frames that can be in flight
        m_device->destroy(r.texture);
        return true;
    });
}

FontCache::Entry* FontCache::get(std::string_view path) {
    if (path.empty() || !m_database) return nullptr;
    const assets::AssetInfo* asset = m_database->find(path);
    if (!asset || asset->type != assets::AssetType::Font) return nullptr;
    std::unique_ptr<Entry>& slot = m_fonts[std::string(path)];
    if (!slot) slot = std::make_unique<Entry>();
    Entry& e = *slot;
    if (!e.font && !e.failed) {
        std::string error;
        e.font = Font::load(m_database->absolutePath(path), &error);
        e.modified = asset->modified;
        e.failed = !e.font;
        if (e.failed) log::error("Font {}: {}", path, error);
    }
    return e.font ? &e : nullptr;
}

FontCache::Entry* FontCache::getFile(const std::filesystem::path& file) {
    std::unique_ptr<Entry>& slot = m_fonts["file:" + file.string()];
    if (!slot) {
        slot = std::make_unique<Entry>();
        std::string error;
        slot->font = Font::load(file, &error);
        slot->failed = !slot->font;
        if (slot->failed) log::error("Font {}: {}", file.string(), error);
    }
    return slot->font ? slot.get() : nullptr;
}

FontCache::Entry* FontCache::defaultFont() {
    if (!m_database) return nullptr;
    if (Entry* e = get("Fonts/Inter-Regular.ttf")) return e;
    for (const assets::AssetInfo* a : m_database->all()) // sorted by path
        if (a->type == assets::AssetType::Font)
            if (Entry* e = get(a->path)) return e;
    return nullptr;
}

std::vector<FontCache::Entry*> FontCache::fontsFor(Entry& first, std::string_view text) {
    std::vector<Entry*> out{&first};
    if (!m_database) return out;
    for (usize i = 0; i < text.size();) {
        const char32_t c = nextCodepoint(text, i);
        if (c < 0x20 || (c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || (c >= 0xFE00 && c <= 0xFE0F)) continue; // not seen
        if (std::any_of(out.begin(), out.end(), [&](const Entry* e) { return e->font->glyphIndex(c) != 0; })) continue;
        const auto [it, fresh] = m_having.try_emplace(c, nullptr);
        if (fresh)
            for (const assets::AssetInfo* a : m_database->all())
                if (a->type == assets::AssetType::Font)
                    if (Entry* e = get(a->path); e && e->font->glyphIndex(c) != 0) {
                        it->second = e;
                        break;
                    }
        if (it->second) out.push_back(it->second);
    }
    return out;
}

TextLayout FontCache::layout(std::span<Entry* const> fonts, std::string_view text, const TextStyle& style, math::vec2 box) {
    std::vector<const Font*> all;
    all.reserve(fonts.size());
    for (const Entry* e : fonts) all.push_back(e->font.get());
    return layoutText(all, text, style, box);
}

rhi::TextureHandle FontCache::page(Entry& e, u32 index) {
    if (!m_device || index >= e.atlas.pageCount()) return {};
    collect();
    if (e.pages.size() < e.atlas.pageCount()) e.pages.resize(e.atlas.pageCount());
    if (!e.pages[index] || e.atlas.dirty(index)) {
        if (e.pages[index]) m_retired.push_back({e.pages[index], m_device->frameNumber()});
        const u32 size = e.atlas.pageSize();
        const std::span<const u8> coverage = e.atlas.coverage(index);
        std::vector<u8> rgba(coverage.size() * 4, 255);
        for (usize i = 0; i < coverage.size(); ++i) rgba[i * 4 + 3] = coverage[i];
        e.pages[index] = m_device->createTexture({.width = size,
                                                  .height = size,
                                                  .format = rhi::Format::RGBA8Unorm,
                                                  .usage = rhi::TextureUsage::Sampled,
                                                  .initialData = rgba.data(),
                                                  .debugName = "GlyphAtlas"});
        e.atlas.markClean(index);
    }
    return e.pages[index];
}

void FontCache::onAssetsChanged(std::span<const assets::AssetChange> changes) {
    if (!changes.empty()) m_having.clear(); // a new font may have what none had
    for (const assets::AssetChange& c : changes) {
        for (const std::string& path : {c.path, c.from}) {
            const auto it = m_fonts.find(path);
            if (it == m_fonts.end()) continue;
            releaseTextures(*it->second);
            m_fonts.erase(it); // loaded again on next use
        }
    }
}

} // namespace ayana::render
