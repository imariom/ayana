// Game UI layout and drawing (D-102). See Ui.h.

#include "ayana/scene/Ui.h"

#include "ayana/scene/Scene.h"

#include "ayana/render/FontCache.h"
#include "ayana/render/RenderWorld.h"
#include "ayana/render/TextureCache.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace ayana::scene {

using math::vec2;
using math::vec4;

namespace {

float srgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

// UI colors are what's shown (sRGB, as in a color picker); the renderer works in linear.
vec4 toLinear(vec4 c) { return {srgbToLinear(c.x), srgbToLinear(c.y), srgbToLinear(c.z), c.w}; }

vec4 scaled(vec4 r, float s) { return {r.x * s, r.y * s, r.z * s, r.w * s}; }

struct Drawer {
    render::RenderWorld& out;
    render::TextureCache* textures;
    render::FontCache* fonts;

    void quad(rhi::TextureHandle texture, vec4 rect, vec4 uv, vec4 color, render::SpriteFilter filter) {
        if (rect.z <= 0.0f || rect.w <= 0.0f || color.w <= 0.0f) return;
        out.ui.push_back({texture, rect, uv, color, {0, 0, -1, -1}, filter});
    }

    void image(const UiImage& img, vec4 px, float scale) {
        const render::CachedTexture* tex = !img.texture.empty() && textures ? textures->get(img.texture) : nullptr;
        if (tex && tex->failed) tex = nullptr;
        const render::CachedTexture* plain = textures ? textures->white() : nullptr;
        const rhi::TextureHandle handle = tex ? tex->texture : plain ? plain->texture : rhi::TextureHandle{};
        const vec4 color = toLinear(img.color);
        const render::SpriteFilter filter = img.smooth ? render::SpriteFilter::Linear : render::SpriteFilter::Nearest;
        // The sheet cell.
        const i32 cols = std::max(1, img.columns), rows = std::max(1, img.rows);
        const i32 frame = std::clamp(img.frame, 0, cols * rows - 1);
        const float cw = 1.0f / static_cast<float>(cols), ch = 1.0f / static_cast<float>(rows);
        const vec4 cell{static_cast<float>(frame % cols) * cw, static_cast<float>(frame / cols) * ch,
                        static_cast<float>(frame % cols + 1) * cw, static_cast<float>(frame / cols + 1) * ch};
        const vec2 cellPx = tex ? vec2{static_cast<float>(tex->width) * cw, static_cast<float>(tex->height) * ch}
                                : vec2{1.0f, 1.0f};
        const float unit = scale / std::max(0.01f, img.pixelScale); // screen pixels per image pixel

        switch (tex ? img.mode : (img.mode == UiImageMode::Filled ? UiImageMode::Filled : UiImageMode::Simple)) {
        case UiImageMode::Simple: quad(handle, px, cell, color, filter); return;
        case UiImageMode::Filled: {
            const float f = std::clamp(img.fill, 0.0f, 1.0f);
            vec4 r = px, uv = cell;
            switch (img.fillDirection) {
            case UiFillDirection::LeftToRight:
                r.z *= f;
                uv.z = uv.x + (uv.z - uv.x) * f;
                break;
            case UiFillDirection::RightToLeft:
                r.x += r.z * (1.0f - f);
                r.z *= f;
                uv.x = uv.z - (uv.z - uv.x) * f;
                break;
            case UiFillDirection::TopToBottom:
                r.w *= f;
                uv.w = uv.y + (uv.w - uv.y) * f;
                break;
            case UiFillDirection::BottomToTop:
                r.y += r.w * (1.0f - f);
                r.w *= f;
                uv.y = uv.w - (uv.w - uv.y) * f;
                break;
            }
            quad(handle, r, uv, color, filter);
            return;
        }
        case UiImageMode::Sliced: {
            // Border widths on screen, shrunk to fit a rectangle smaller than its borders.
            float l = img.border.x * unit, t = img.border.y * unit, r = img.border.z * unit, b = img.border.w * unit;
            if (l + r > px.z && l + r > 0.0f) {
                const float k = px.z / (l + r);
                l *= k;
                r *= k;
            }
            if (t + b > px.w && t + b > 0.0f) {
                const float k = px.w / (t + b);
                t *= k;
                b *= k;
            }
            const float xs[4] = {px.x, px.x + l, px.x + px.z - r, px.x + px.z};
            const float ys[4] = {px.y, px.y + t, px.y + px.w - b, px.y + px.w};
            const float du = cell.z - cell.x, dv = cell.w - cell.y;
            const float us[4] = {cell.x, cell.x + du * img.border.x / cellPx.x, cell.z - du * img.border.z / cellPx.x,
                                 cell.z};
            const float vs[4] = {cell.y, cell.y + dv * img.border.y / cellPx.y, cell.w - dv * img.border.w / cellPx.y,
                                 cell.w};
            for (int j = 0; j < 3; ++j)
                for (int i = 0; i < 3; ++i)
                    quad(handle, {xs[i], ys[j], xs[i + 1] - xs[i], ys[j + 1] - ys[j]}, {us[i], vs[j], us[i + 1], vs[j + 1]},
                         color, filter);
            return;
        }
        case UiImageMode::Tiled: {
            const float tw = cellPx.x * unit, th = cellPx.y * unit;
            if (tw < 0.5f || th < 0.5f) return;
            const int nx = static_cast<int>(std::ceil(px.z / tw)), ny = static_cast<int>(std::ceil(px.w / th));
            if (static_cast<i64>(nx) * ny > 16384) { // a tile too small for its area: just stretch it
                quad(handle, px, cell, color, filter);
                return;
            }
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const float x = px.x + static_cast<float>(i) * tw, y = px.y + static_cast<float>(j) * th;
                    const float w = std::min(tw, px.x + px.z - x), h = std::min(th, px.y + px.w - y);
                    quad(handle, {x, y, w, h},
                         {cell.x, cell.y, cell.x + (cell.z - cell.x) * w / tw, cell.y + (cell.w - cell.y) * h / th},
                         color, filter);
                }
            return;
        }
        }
    }

    void text(const UiText& t, vec4 px, float scale) {
        if (!fonts || t.text.empty()) return;
        render::FontCache::Entry* entry = !t.font.empty() ? fonts->get(t.font) : nullptr;
        if (!entry) entry = fonts->defaultFont();
        if (!entry) return;
        render::TextStyle style;
        style.size = std::round(std::max(1.0f, t.size * scale));
        style.align = t.align;
        style.valign = t.verticalAlign;
        style.lineSpacing = t.lineSpacing;
        style.wrap = t.wrap;
        const render::TextLayout layout = render::layoutText(*entry->font, t.text, style, {px.z, px.w});
        // Every glyph in the atlas first, so each page's texture is made once this frame.
        std::vector<const render::AtlasGlyph*> glyphs;
        glyphs.reserve(layout.glyphs.size());
        for (const render::TextLayout::Glyph& g : layout.glyphs)
            glyphs.push_back(&entry->atlas.glyph(*entry->font, g.glyph, style.size));
        const render::SpriteFilter filter = t.smooth ? render::SpriteFilter::Linear : render::SpriteFilter::Nearest;
        const auto pass = [&](vec2 offset, vec4 color) {
            for (usize i = 0; i < glyphs.size(); ++i) {
                const render::AtlasGlyph& a = *glyphs[i];
                if (!a.visible) continue;
                const vec2 pen = layout.glyphs[i].pen;
                // Whole pixels: the atlas glyph is rasterized at a whole-pixel origin.
                const vec4 r{std::round(px.x + pen.x + offset.x) + a.offset.x,
                             std::round(px.y + pen.y + offset.y) + a.offset.y, a.size.x, a.size.y};
                quad(fonts->page(*entry, a.page), r, a.uv, color, filter);
            }
        };
        if (t.shadowColor.w > 0.0f) pass(t.shadowOffset * scale, toLinear(t.shadowColor));
        pass({}, toLinear(t.color));
    }
};

} // namespace

float canvasScale(const UiCanvas& c, vec2 screen) {
    const vec2 res{std::max(1.0f, c.resolution.x), std::max(1.0f, c.resolution.y)};
    switch (c.scaleMode) {
    case UiScaleMode::ConstantPixels: return 1.0f;
    case UiScaleMode::ScaleWithScreen:
    case UiScaleMode::WholeSteps: {
        // Between the width's and the height's scale, evenly in log space (so 2x one way and 0.5x the other meet
        // at 1x).
        const float m = std::clamp(c.match, 0.0f, 1.0f);
        const float s = std::exp(std::log(screen.x / res.x) * (1.0f - m) + std::log(screen.y / res.y) * m);
        if (c.scaleMode == UiScaleMode::WholeSteps) return std::max(1.0f, std::floor(s + 1e-4f));
        return std::max(1e-3f, s);
    }
    }
    return 1.0f;
}

vec4 layoutRect(const UiRect& r, vec4 parent) {
    vec4 out;
    for (int axis = 0; axis < 2; ++axis) {
        const float origin = axis == 0 ? parent.x : parent.y;
        const float extent = axis == 0 ? parent.z : parent.w;
        const float a0 = origin + extent * r.anchorMin[axis];
        const float a1 = origin + extent * r.anchorMax[axis];
        const bool stretched = std::abs(r.anchorMax[axis] - r.anchorMin[axis]) > 1e-6f;
        const float size = stretched ? (a1 - a0) + r.size[axis] : r.size[axis];
        const float pivotAt = stretched ? a0 + (a1 - a0) * r.pivot[axis] + r.position[axis] : a0 + r.position[axis];
        const float start = pivotAt - size * r.pivot[axis];
        if (axis == 0) {
            out.x = start;
            out.z = size;
        } else {
            out.y = start;
            out.w = size;
        }
    }
    return out;
}

void makeUiRoot(Scene& scene, EntityId root) {
    if (!scene.has<UiCanvas>(root)) scene.set<UiCanvas>(root);
    if (!scene.has<UiRect>(root)) {
        UiRect r;
        r.anchorMin = {0.0f, 0.0f};
        r.anchorMax = {1.0f, 1.0f};
        r.size = {0.0f, 0.0f};
        scene.set(root, r);
    }
}

Scene makeUiDocument(std::string_view name) {
    Scene s{std::string(name)};
    makeUiRoot(s, s.create(std::string(name)));
    return s;
}

void updateUi(Scene& scene, vec2 screen, render::RenderWorld* out, render::TextureCache* textures,
              render::FontCache* fonts) {
    if (screen.x <= 0.0f || screen.y <= 0.0f) return;
    // Each element's canvas: its rectangle in canvas units and the canvas's scale, parents first.
    struct Placed {
        vec4 rect;
        float scale;
        EntityId canvas;
    };
    std::unordered_map<u64, Placed> placed;
    std::vector<std::pair<i32, std::vector<EntityId>>> canvases; // order, its elements in Hierarchy order
    std::unordered_map<u64, usize> canvasIndex;
    for (const EntityId e : scene.all()) {
        const EntityId parent = scene.parent(e);
        const auto up = parent != kNoEntity ? placed.find(parent.bits()) : placed.end();
        UiCanvas* canvas = scene.get<UiCanvas>(e);
        if (canvas && up == placed.end()) { // a root canvas (one inside a UI is just its parent's area)
            canvas->scale = canvasScale(*canvas, screen);
            const vec4 rect{0.0f, 0.0f, screen.x / canvas->scale, screen.y / canvas->scale};
            placed[e.bits()] = {rect, canvas->scale, e};
            if (UiRect* r = scene.get<UiRect>(e)) {
                r->rect = rect;
                r->screenRect = scaled(rect, canvas->scale);
            }
            canvasIndex[e.bits()] = canvases.size();
            canvases.push_back({canvas->order, {}});
            if (!canvas->enabled) canvases.back().first = INT32_MIN; // marked: drawn nowhere
            continue;
        }
        UiRect* r = scene.get<UiRect>(e);
        if (!r || up == placed.end()) continue;
        const Placed& p = up->second;
        r->rect = layoutRect(*r, p.rect);
        r->screenRect = scaled(r->rect, p.scale);
        placed[e.bits()] = {r->rect, p.scale, p.canvas};
        canvases[canvasIndex.at(p.canvas.bits())].second.push_back(e);
    }
    if (!out) return;

    // Canvases by order; equal orders keep the Hierarchy's.
    std::vector<usize> order(canvases.size());
    for (usize i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](usize a, usize b) { return canvases[a].first < canvases[b].first; });
    Drawer draw{*out, textures, fonts};
    for (const usize i : order) {
        if (canvases[i].first == INT32_MIN) continue;
        for (const EntityId e : canvases[i].second) {
            if (!scene.isActiveInHierarchy(e)) continue;
            const Placed& p = placed.at(e.bits());
            const vec4 px = scaled(p.rect, p.scale);
            if (const UiImage* img = scene.get<UiImage>(e); img && img->enabled) draw.image(*img, px, p.scale);
            if (const UiText* t = scene.get<UiText>(e); t && t->enabled) draw.text(*t, px, p.scale);
        }
    }
}

} // namespace ayana::scene
