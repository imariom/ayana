#include "ayana/scene/Parallax.h"

#include "ayana/scene/Components.h"
#include "ayana/scene/Sprites.h"
#include "ayana/scene/Tilemap.h"

#include <algorithm>
#include <cmath>

namespace ayana::scene {

using math::vec2;

namespace {

// The rectangle of the object's own sprite or tiles, as drawn without parallax. False with neither.
bool ownRect(const Scene& scene, EntityId id, render::TextureCache* textures, vec2& center, vec2& size) {
    const math::mat4 w = scene.worldMatrix(id);
    if (const SpriteRenderer* s = scene.get<SpriteRenderer>(id); s && textures)
        if (const render::CachedTexture* tex = textures->get(s->texture); tex && !tex->failed) {
            const SpritePlacement at = placeSprite(*s, *tex, w);
            center = at.center;
            size = at.size;
            return true;
        }
    const Tilemap* map = scene.get<Tilemap>(id);
    CellRect cells;
    if (!map || !tileBounds(*map, cells)) return false;
    const vec2 scale{math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz())};
    const vec2 lo{static_cast<float>(cells.x0), static_cast<float>(cells.y0)};
    const vec2 hi{static_cast<float>(cells.x1) + 1.0f, static_cast<float>(cells.y1) + 1.0f};
    size = {(hi.x - lo.x) * scale.x, (hi.y - lo.y) * scale.y};
    center = {w.cols[3].x + (lo.x + hi.x) * 0.5f * scale.x, w.cols[3].y + (lo.y + hi.y) * 0.5f * scale.y};
    return true;
}

float finite(float v) { return std::isfinite(v) ? v : 0.0f; }

} // namespace

ParallaxView ParallaxView::of(const render::Camera2D& camera, float framebufferScale) {
    return {camera.renderPosition(framebufferScale), camera.pixelPerfect ? camera.screenPixelsPerUnit(framebufferScale) : 0.0f};
}

EntityId parallaxOf(const Scene& scene, EntityId id) {
    for (; id != kNoEntity; id = scene.parent(id))
        if (const Parallax2D* p = scene.get<Parallax2D>(id); p && p->enabled) return id;
    return kNoEntity;
}

ParallaxRepeat parallaxRepeat(const Scene& scene, EntityId anchor, render::TextureCache* textures) {
    const math::mat4 w = scene.worldMatrix(anchor);
    ParallaxRepeat r{{w.cols[3].x, w.cols[3].y}, {}};
    const Parallax2D* p = scene.get<Parallax2D>(anchor);
    if (!p || (!p->repeatX && !p->repeatY)) return r;
    vec2 size{};
    ownRect(scene, anchor, textures, r.center, size);
    if (p->repeatX) r.period.x = std::max(0.0f, finite(p->repeatSize.x > 0.0f ? p->repeatSize.x : size.x));
    if (p->repeatY) r.period.y = std::max(0.0f, finite(p->repeatSize.y > 0.0f ? p->repeatSize.y : size.y));
    return r;
}

ParallaxDraw parallaxDraw(const Scene& scene, EntityId anchor, const ParallaxView& view, render::TextureCache* textures) {
    const Parallax2D& p = *scene.get<Parallax2D>(anchor);
    const math::mat4 w = scene.worldMatrix(anchor);
    // Where it was placed is where it's drawn when the camera looks straight at it.
    const auto pixels = [&](float v) { return view.pixels > 0.0f ? std::round(v * view.pixels) / view.pixels : v; };
    ParallaxDraw d;
    d.shift = {pixels(finite((view.camera.x - w.cols[3].x) * (1.0f - p.scroll.x))),
               pixels(finite((view.camera.y - w.cols[3].y) * (1.0f - p.scroll.y)))};
    d.period = parallaxRepeat(scene, anchor, textures).period;
    d.period = {pixels(d.period.x), pixels(d.period.y)}; // less than half a pixel: 0, not repeated
    return d;
}

} // namespace ayana::scene
