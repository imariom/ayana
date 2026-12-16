#include "ayana/scene/DebugDraw.h"

#include "ayana/render/Font.h"
#include "ayana/render/FontCache.h"
#include "ayana/render/RenderWorld.h"
#include "ayana/render/TextureCache.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ayana::scene {

using math::vec2;
using math::vec4;

namespace {
constexpr float kLinePixels = 2.0f;  // a line's width on screen, in points
constexpr float kTextPixels = 14.0f; // text size, in points
constexpr int kCircleSegments = 32;
} // namespace

void DebugDraw::addShape(double until, usize lines) {
    m_shapeLines.emplace_back(until, lines);
    ++m_shapes;
}

void DebugDraw::line(vec2 a, vec2 b, vec4 color, double until) {
    m_lines.push_back({a, b, color, until});
    addShape(until, 1);
}

void DebugDraw::box(vec2 center, vec2 size, float degrees, vec4 color, double until) {
    const float r = math::radians(degrees), c = std::cos(r), s = std::sin(r);
    const vec2 h{size.x * 0.5f, size.y * 0.5f};
    const auto corner = [&](float x, float y) { return vec2{center.x + x * c - y * s, center.y + x * s + y * c}; };
    const vec2 p[4] = {corner(-h.x, -h.y), corner(h.x, -h.y), corner(h.x, h.y), corner(-h.x, h.y)};
    for (int i = 0; i < 4; ++i) m_lines.push_back({p[i], p[(i + 1) % 4], color, until});
    addShape(until, 4);
}

void DebugDraw::circle(vec2 center, float radius, vec4 color, double until) {
    constexpr float kTau = 6.2831853f;
    vec2 last{center.x + radius, center.y};
    for (int i = 1; i <= kCircleSegments; ++i) {
        const float t = kTau * static_cast<float>(i) / kCircleSegments;
        const vec2 p{center.x + radius * std::cos(t), center.y + radius * std::sin(t)};
        m_lines.push_back({last, p, color, until});
        last = p;
    }
    addShape(until, kCircleSegments);
}

void DebugDraw::text(vec2 at, std::string text, vec4 color, double until) {
    m_texts.push_back({at, std::move(text), color, until});
    addShape(until, 0);
}

void DebugDraw::expire(double now) {
    std::erase_if(m_lines, [now](const Line& l) { return l.until < now; });
    std::erase_if(m_texts, [now](const Text& t) { return t.until < now; });
    std::erase_if(m_shapeLines, [now](const auto& s) { return s.first < now; });
    m_shapes = m_shapeLines.size();
    // Too many (a loop drawing without end): the oldest go.
    if (m_lines.size() > kMaxShapes) m_lines.erase(m_lines.begin(), m_lines.end() - static_cast<std::ptrdiff_t>(kMaxShapes));
    if (m_texts.size() > kMaxShapes) m_texts.erase(m_texts.begin(), m_texts.end() - static_cast<std::ptrdiff_t>(kMaxShapes));
}

void DebugDraw::clear() {
    m_lines.clear();
    m_texts.clear();
    m_shapeLines.clear();
    m_shapes = 0;
}

void DebugDraw::emit(render::RenderWorld& world, const render::Camera2D& camera, vec2 viewportPixels, float density,
                     render::TextureCache* textures, render::FontCache* fonts) const {
    const render::CachedTexture* white = textures ? textures->white() : nullptr;
    if (!white) return;
    const float ppu = camera.screenPixelsPerUnit(density);
    const float width = kLinePixels * density / std::max(ppu, 1e-4f); // world units
    for (const Line& l : m_lines) {
        const vec2 d{l.b.x - l.a.x, l.b.y - l.a.y};
        const float length = std::sqrt(d.x * d.x + d.y * d.y);
        render::SpriteDraw s;
        s.texture = white->texture;
        s.center = {(l.a.x + l.b.x) * 0.5f, (l.a.y + l.b.y) * 0.5f};
        s.size = {length + width, width}; // overlapping a half width at each end closes a shape's corners
        s.rotation = std::atan2(d.y, d.x);
        s.color = l.color;
        s.order = std::numeric_limits<i64>::max(); // over the scene's sprites
        s.emissive = 1.0f;                          // not lit
        s.filter = render::SpriteFilter::Linear;
        world.sprites.push_back(s);
    }
    if (!fonts || m_texts.empty()) return;
    render::FontCache::Entry* entry = fonts->defaultFont();
    if (!entry || !entry->font) return;
    render::TextStyle style;
    style.size = std::round(kTextPixels * density);
    style.wrap = false;
    const vec2 viewPoints{viewportPixels.x / density, viewportPixels.y / density};
    for (const Text& t : m_texts) {
        const vec2 at = camera.worldToScreen(t.at, viewPoints, density); // points
        const render::TextLayout layout = render::layoutText(*entry->font, t.text, style);
        std::vector<const render::AtlasGlyph*> glyphs;
        for (const render::TextLayout::Glyph& g : layout.glyphs) glyphs.push_back(&entry->atlas.glyph(*entry->font, g.glyph, style.size));
        for (usize i = 0; i < glyphs.size(); ++i) {
            const render::AtlasGlyph& a = *glyphs[i];
            if (!a.visible) continue;
            const vec2 pen = layout.glyphs[i].pen;
            render::UiQuad q;
            q.texture = fonts->page(*entry, a.page);
            q.rect = {std::round(at.x * density + pen.x) + a.offset.x, std::round(at.y * density + pen.y) + a.offset.y,
                      a.size.x, a.size.y};
            q.uv = a.uv;
            q.color = t.color;
            q.filter = render::SpriteFilter::Linear;
            world.ui.push_back(q);
        }
    }
}

} // namespace ayana::scene
