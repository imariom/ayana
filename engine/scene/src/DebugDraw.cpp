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
using math::vec3;
using math::vec4;

namespace {
constexpr float kLinePixels = 2.0f;  // a line's width on screen, in points
constexpr float kTextPixels = 14.0f; // text size, in points
constexpr int kCircleSegments = 32;

// Text over the finished picture, from a point of it (in pixels).
void emitText(render::RenderWorld& world, const std::string& text, vec4 color, vec2 at, float density, render::FontCache* fonts) {
    render::FontCache::Entry* entry = fonts ? fonts->defaultFont() : nullptr;
    if (!entry || !entry->font) return;
    render::TextStyle style;
    style.size = std::round(kTextPixels * density);
    style.wrap = false;
    const std::vector<render::FontCache::Entry*> used = fonts->fontsFor(*entry, text);
    const render::TextLayout layout = render::FontCache::layout(used, text, style);
    std::vector<const render::AtlasGlyph*> glyphs;
    for (const render::TextLayout::Glyph& g : layout.glyphs) glyphs.push_back(&used[g.font]->atlas.glyph(*used[g.font]->font, g.glyph, style.size));
    for (usize i = 0; i < glyphs.size(); ++i) {
        const render::AtlasGlyph& a = *glyphs[i];
        if (!a.visible) continue;
        const vec2 pen = layout.glyphs[i].pen;
        render::UiQuad q;
        q.texture = fonts->page(*used[layout.glyphs[i].font], a.page);
        q.rect = {std::round(at.x + pen.x) + a.offset.x, std::round(at.y + pen.y) + a.offset.y, a.size.x, a.size.y};
        q.uv = a.uv;
        q.color = a.color ? vec4{1.0f, 1.0f, 1.0f, color.w} : color;
        q.filter = render::SpriteFilter::Linear;
        world.ui.push_back(q);
    }
}
} // namespace

void DebugDraw::addShape(double until, usize lines) {
    m_shapeLines.emplace_back(until, lines);
    ++m_shapes;
}

void DebugDraw::line(vec3 a, vec3 b, vec4 color, double until, bool onTop) {
    m_lines.push_back({a, b, color, until, onTop});
    addShape(until, 1);
}

void DebugDraw::box(vec3 center, vec2 size, float degrees, vec4 color, double until) {
    const float r = math::radians(degrees), c = std::cos(r), s = std::sin(r);
    const vec2 h{size.x * 0.5f, size.y * 0.5f};
    const auto corner = [&](float x, float y) { return vec3{center.x + x * c - y * s, center.y + x * s + y * c, center.z}; };
    const vec3 p[4] = {corner(-h.x, -h.y), corner(h.x, -h.y), corner(h.x, h.y), corner(-h.x, h.y)};
    for (int i = 0; i < 4; ++i) m_lines.push_back({p[i], p[(i + 1) % 4], color, until});
    addShape(until, 4);
}

// A circle in the plane of `x` and `y`, which are as long as its radius.
void DebugDraw::ring(vec3 center, vec3 x, vec3 y, vec4 color, double until, bool onTop) {
    constexpr float kTau = 6.2831853f;
    vec3 last = center + x;
    for (int i = 1; i <= kCircleSegments; ++i) {
        const float t = kTau * static_cast<float>(i) / kCircleSegments;
        const vec3 p = center + x * std::cos(t) + y * std::sin(t);
        m_lines.push_back({last, p, color, until, onTop});
        last = p;
    }
}

void DebugDraw::circle(vec3 center, float radius, vec4 color, double until) {
    ring(center, {radius, 0, 0}, {0, radius, 0}, color, until, false);
    addShape(until, kCircleSegments);
}

void DebugDraw::sphere(vec3 center, float radius, vec4 color, double until, bool onTop) {
    ring(center, {radius, 0, 0}, {0, radius, 0}, color, until, onTop);
    ring(center, {radius, 0, 0}, {0, 0, radius}, color, until, onTop);
    ring(center, {0, radius, 0}, {0, 0, radius}, color, until, onTop);
    addShape(until, usize{kCircleSegments} * 3);
}

void DebugDraw::cube(vec3 center, vec3 size, math::quat rotation, vec4 color, double until, bool onTop) {
    const auto corner = [&](int i) {
        const vec3 at{(i & 1 ? 0.5f : -0.5f) * size.x, (i & 2 ? 0.5f : -0.5f) * size.y, (i & 4 ? 0.5f : -0.5f) * size.z};
        return center + math::rotate(rotation, at);
    };
    for (int i = 0; i < 8; ++i)
        for (const int axis : {1, 2, 4}) // an edge to each corner that differs in one axis, once
            if (!(i & axis)) m_lines.push_back({corner(i), corner(i | axis), color, until, onTop});
    addShape(until, 12);
}

void DebugDraw::text(vec3 at, std::string text, vec4 color, double until) {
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
    const vec2 viewPoints{viewportPixels.x / density, viewportPixels.y / density};
    for (const Text& t : m_texts) {
        const vec2 at = camera.worldToScreen({t.at.x, t.at.y}, viewPoints, density); // points
        emitText(world, t.text, t.color, {at.x * density, at.y * density}, density, fonts);
    }
}

void DebugDraw::emit(render::RenderWorld& world, const render::Camera& camera, vec2 viewportPixels, float density, render::FontCache* fonts) const {
    for (const Line& l : m_lines) world.lines.push_back({l.a, l.b, l.color, kLinePixels * density, l.onTop});
    const math::mat4 view = camera.projection(viewportPixels.x / std::max(viewportPixels.y, 1.0f)) * camera.view();
    for (const Text& t : m_texts) {
        const vec4 clip = view * vec4(t.at, 1.0f);
        if (clip.w <= 1e-4f || clip.z < 0.0f || clip.z > clip.w) continue; // behind the camera, or too far
        emitText(world, t.text, t.color,
                 {(clip.x / clip.w * 0.5f + 0.5f) * viewportPixels.x, (0.5f - clip.y / clip.w * 0.5f) * viewportPixels.y}, density, fonts);
    }
}

} // namespace ayana::scene
