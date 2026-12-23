#include "ayana/scene/Sprites.h"

#include <algorithm>

#include <cmath>

namespace ayana::scene {

using namespace math;

namespace {

render::FrameView frameOf(const SpriteRenderer& s, const render::CachedTexture& texture) {
    return render::frameView(texture, s.columns, s.rows, s.currentFrame(render::frameCount(texture, s.columns, s.rows)));
}

SpriteRect rectOf(const SpriteRenderer& s, const render::FrameView& frame) {
    const float ppu = s.pixelsPerUnit > 0.0f ? s.pixelsPerUnit : 1.0f;
    SpriteRect r;
    r.size = {frame.size.x / ppu, frame.size.y / ppu};
    r.offset = {(0.5f - frame.pivot.x) * r.size.x * (s.flipX ? -1.0f : 1.0f), (0.5f - frame.pivot.y) * r.size.y};
    return r;
}

} // namespace

SpriteRect spriteRect(const SpriteRenderer& sprite, const render::CachedTexture& texture) {
    return rectOf(sprite, frameOf(sprite, texture));
}

std::vector<vec2> spriteShape(const SpriteRenderer& sprite, const render::CachedTexture& texture) {
    std::vector<vec2> out;
    const render::FrameView view = frameOf(sprite, texture);
    if (!view.frame) return out;
    const float ppu = sprite.pixelsPerUnit > 0.0f ? sprite.pixelsPerUnit : 1.0f;
    for (const vec2 p : view.frame->shape) {
        const float x = (p.x - view.pivot.x * view.size.x) / ppu, y = (view.size.y - p.y - view.pivot.y * view.size.y) / ppu;
        out.push_back({sprite.flipX ? -x : x, y});
    }
    return out;
}

SpritePlacement placeSprite(const SpriteRenderer& sprite, const render::CachedTexture& texture, const mat4& world) {
    const render::FrameView frame = frameOf(sprite, texture);
    const SpriteRect r = rectOf(sprite, frame);
    const vec2 scale{length(world.cols[0].xyz()), length(world.cols[1].xyz())};
    SpritePlacement p;
    p.size = {r.size.x * scale.x, r.size.y * scale.y};
    p.rotation = std::atan2(world.cols[0].y, world.cols[0].x);
    p.uv = frame.uv;
    p.center = {world.cols[3].x, world.cols[3].y};
    if (r.offset.x != 0.0f || r.offset.y != 0.0f) {
        const vec2 o{r.offset.x * scale.x, r.offset.y * scale.y};
        const float c = std::cos(p.rotation), s = std::sin(p.rotation);
        p.center = {p.center.x + o.x * c - o.y * s, p.center.y + o.x * s + o.y * c};
    }
    return p;
}

std::vector<RewindGhost> rewindGhosts(const Rewind& rewind, vec3 now) {
    std::vector<RewindGhost> out;
    if (rewind.ghosts <= 0 || rewind.samples.empty() || !(rewind.ghostEvery > 0.0f)) return out;
    const double newest = rewind.samples.back().time;
    usize at = rewind.samples.size() - 1;
    for (i32 k = 1; k <= rewind.ghosts; ++k) {
        const double when = newest - static_cast<double>(rewind.ghostEvery) * k;
        while (at > 0 && rewind.samples[at].time > when) --at; // the last sample at or before then
        if (rewind.samples[at].time > when) break;             // not kept that far back
        const RewindSample& s = rewind.samples[at];
        const vec3 x = math::rotate(s.rotation, {1.0f, 0.0f, 0.0f});
        const float fade = 1.0f - static_cast<float>(k - 1) / static_cast<float>(rewind.ghosts);
        out.push_back({s.position - now, std::atan2(x.y, x.x), std::clamp(rewind.ghostAlpha, 0.0f, 1.0f) * fade});
    }
    return out;
}

mat4 spriteModel3D(const SpriteRenderer& sprite, const render::CachedTexture& texture, const mat4& world, bool upright) {
    const SpriteRect r = rectOf(sprite, frameOf(sprite, texture));
    const mat4 local = math::translation({r.offset.x, r.offset.y, 0.0f}) * math::scaling({r.size.x * (sprite.flipX ? -1.0f : 1.0f), r.size.y, 1.0f});
    if (!upright) return world * local;
    const vec3 scale{length(world.cols[0].xyz()), length(world.cols[1].xyz()), length(world.cols[2].xyz())};
    return math::translation(world.cols[3].xyz()) * math::scaling(scale) * local;
}

DrawOrder drawOrder(std::span<const assets::SortingLayer> layers, std::string_view layer, i32 order, float y) {
    if (layer.empty()) layer = "Default";
    i64 at = 0, base = 0;
    bool byY = false, found = false;
    for (usize i = 0; i < layers.size(); ++i) {
        const bool isDefault = layers[i].name == "Default";
        if (isDefault) base = static_cast<i64>(i);
        if (layers[i].name == layer || (isDefault && !found)) {
            at = static_cast<i64>(i);
            byY = layers[i].byY;
            found |= layers[i].name == layer;
        }
    }
    // A layer is 2^32 wide, so every order fits in it.
    return {(at - base) * (i64{1} << 32) + order, byY && std::isfinite(y) ? -y : 0.0f};
}

bool rectInView(vec2 center, vec2 size, float rotation, const vec4& view) {
    const float c = std::abs(std::cos(rotation)), s = std::abs(std::sin(rotation));
    const float w = std::abs(size.x) * 0.5f, h = std::abs(size.y) * 0.5f;
    const float hx = w * c + h * s + 1.0f, hy = w * s + h * c + 1.0f;
    return !(center.x + hx < view.x || center.x - hx > view.z || center.y + hy < view.y || center.y - hy > view.w);
}

} // namespace ayana::scene
