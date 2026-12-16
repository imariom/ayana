#pragma once

#include "ayana/math/Math.h"
#include "ayana/scene/Scene.h"

#include <ayana/render/Camera2D.h>
#include <ayana/render/TextureCache.h>

#include <algorithm>
#include <cmath>

// Parallax 2D (TODO 1.8, D-219): where things with one are drawn. Their Transforms stay as they are.

namespace ayana::scene {

// The game camera that parallax is relative to, for Scene::buildRenderWorld.
struct ParallaxView {
    math::vec2 camera{};  // the middle of the view
    float pixels = 0.0f;  // screen pixels in a world unit, to move by whole ones; 0 = any distance
    static ParallaxView of(const render::Camera2D& camera, float framebufferScale);
};

// What a Parallax 2D does to its object and the objects under it: moves them, and draws their sprites and tiles again
// every `period` world units (0 = not repeated that way).
struct ParallaxDraw {
    math::vec2 shift{};
    math::vec2 period{};
};

// The object itself or its nearest ancestor with an enabled Parallax 2D; kNoEntity if there is none.
EntityId parallaxOf(const Scene& scene, EntityId id);

ParallaxDraw parallaxDraw(const Scene& scene, EntityId anchor, const ParallaxView& view, render::TextureCache* textures);

// What an object with a Parallax 2D repeats, where it was placed: the middle of it, and how far apart the copies are.
struct ParallaxRepeat {
    math::vec2 center{};
    math::vec2 period{}; // 0 = not repeated that way
};
ParallaxRepeat parallaxRepeat(const Scene& scene, EntityId anchor, render::TextureCache* textures);

// The most copies in a row or column.
inline constexpr i32 kMaxParallaxCopies = 128;

// Calls fn(move) for each copy of `box` (min x, min y, max x, max y; already shifted) that can touch `view`.
template <typename F>
void eachParallaxCopy(math::vec2 period, const math::vec4& box, const math::vec4* view, F&& fn) {
    struct Range { i32 from = 0, to = 0; };
    const auto range = [](float step, float lo, float hi, float viewLo, float viewHi) -> Range {
        if (!(step > 0.0f)) return {};
        const double from = std::ceil((double{viewLo} - hi) / step), to = std::floor((double{viewHi} - lo) / step);
        if (!(std::abs(from) < 1.0e9 && std::abs(to) < 1.0e9)) return {};
        Range r{static_cast<i32>(from), static_cast<i32>(to)};
        if (const i32 extra = r.to - r.from + 1 - kMaxParallaxCopies; extra > 0) { // around the middle
            r.from += extra / 2;
            r.to = r.from + kMaxParallaxCopies - 1;
        }
        return r;
    };
    const Range x = view ? range(period.x, box.x, box.z, view->x, view->z) : Range{};
    const Range y = view ? range(period.y, box.y, box.w, view->y, view->w) : Range{};
    for (i32 j = y.from; j <= y.to; ++j)
        for (i32 i = x.from; i <= x.to; ++i) fn(math::vec2{static_cast<float>(i) * period.x, static_cast<float>(j) * period.y});
}

} // namespace ayana::scene
