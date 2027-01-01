#include "ayana/scene/Shadows2D.h"
#include "ayana/scene/Shape2D.h"

#include "ayana/scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ayana::scene {

using math::vec2;
using math::vec3;

namespace {

constexpr int kDirections = static_cast<int>(render::kShadowDirections);
constexpr float kTau = 2.0f * math::kPi;

float cross(vec2 a, vec2 b) { return a.x * b.y - a.y * b.x; }

void finish(ShadowOutline& o) {
    // A point that isn't a finite number (a damaged file, a huge scale) makes no outline: angles of NaN have no
    // direction.
    if (!std::ranges::all_of(o.points, [](vec2 p) { return std::isfinite(p.x) && std::isfinite(p.y); })) o.points.clear();
    if (o.points.empty()) return;
    o.min = o.max = o.points[0];
    for (const vec2 p : o.points) {
        o.min = {std::min(o.min.x, p.x), std::min(o.min.y, p.y)};
        o.max = {std::max(o.max.x, p.x), std::max(o.max.y, p.y)};
    }
}

bool inside(const ShadowOutline& o, vec2 p) { // even-odd rule
    if (p.x < o.min.x || p.x > o.max.x || p.y < o.min.y || p.y > o.max.y) return false;
    bool in = false;
    const usize n = o.points.size();
    for (usize i = 0, j = n - 1; i < n; j = i++) {
        const vec2 a = o.points[i], b = o.points[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
    }
    return in;
}

int directionOf(float angle) { // the direction whose cell holds `angle`
    float u = angle / kTau;
    u -= std::floor(u);
    return std::min(kDirections - 1, static_cast<int>(u * static_cast<float>(kDirections)));
}

float angleOf(int i) { return (static_cast<float>(i) + 0.5f) / static_cast<float>(kDirections) * kTau; }

} // namespace

ShadowOutline shadowOutline(const ShadowCaster2D& caster, const Collider2D* collider, const math::mat4& world) {
    ShadowOutline out;
    // The shape, in the object's space.
    ShadowShape2D shape = caster.shape;
    vec2 size = caster.size, offset = caster.offset;
    float radius = caster.radius;
    const std::vector<vec2>* points = &caster.points;
    if (caster.useCollider && collider) {
        offset = collider->offset;
        size = collider->size;
        radius = collider->radius;
        points = &collider->points;
        shape = collider->shape == ColliderShape2D::Circle    ? ShadowShape2D::Circle
                : collider->shape == ColliderShape2D::Capsule ? ShadowShape2D::Capsule
                : collider->shape == ColliderShape2D::Polygon || collider->shape == ColliderShape2D::Outline ? ShadowShape2D::Polygon
                                                              : ShadowShape2D::Box;
    }
    const vec2 scale{math::length(world.cols[0].xyz()), math::length(world.cols[1].xyz())};
    const float turn = std::atan2(world.cols[0].y, world.cols[0].x);
    const float cs = std::cos(turn), sn = std::sin(turn);
    const vec2 at{world.cols[3].x, world.cols[3].y};
    // Scaled, then turned, then placed: as colliders are (circles scale by the larger axis).
    const auto place = [&](vec2 p) {
        const vec2 q{p.x * scale.x, p.y * scale.y};
        return vec2{at.x + q.x * cs - q.y * sn, at.y + q.x * sn + q.y * cs};
    };
    const auto arc = [&](vec2 c, float r, float from, float to, int steps) { // r in world units, from the center
        const vec2 wc = place(c);
        for (int i = 0; i <= steps; ++i) {
            const float a = from + (to - from) * static_cast<float>(i) / static_cast<float>(steps) + turn;
            out.points.push_back({wc.x + std::cos(a) * r, wc.y + std::sin(a) * r});
        }
    };
    switch (shape) {
    case ShadowShape2D::Box: {
        const vec2 h = size * 0.5f;
        for (const vec2 c : {vec2{-h.x, -h.y}, vec2{h.x, -h.y}, vec2{h.x, h.y}, vec2{-h.x, h.y}})
            out.points.push_back(place(offset + c));
        break;
    }
    case ShadowShape2D::Circle:
        out.points.reserve(24);
        arc(offset, radius * std::max(scale.x, scale.y), 0.0f, kTau * 23.0f / 24.0f, 23);
        break;
    case ShadowShape2D::Capsule: { // vertical: two half circles joined by straight sides
        const float r = size.x * 0.5f * scale.x;
        const float half = std::max(0.0f, size.y * scale.y * 0.5f - r); // from the middle to each circle's center
        const float upY = scale.y > 0.0f ? half / scale.y : 0.0f;
        arc(offset + vec2{0.0f, upY}, r, 0.0f, math::kPi, 8);
        arc(offset - vec2{0.0f, upY}, r, math::kPi, kTau, 8);
        break;
    }
    case ShadowShape2D::Polygon:
        if (points->size() < 3) return out;
        for (const vec2 p : *points) out.points.push_back(place(offset + p));
        break;
    }
    finish(out);
    return out;
}

std::vector<ShadowOutline> shadowOutlines(const ShadowCaster2D& caster, const Collider2D* collider, const math::mat4& world) {
    if (!caster.useCollider || !collider || !collider->region) return {shadowOutline(caster, collider, world)};
    std::vector<ShadowOutline> out;
    Collider2D part = *collider; // with holes (D-461): the line in to each and back isn't seen, as it's inside
    part.region = nullptr;
    for (const std::vector<i32>& outline : collider->region->outlines) {
        part.points.clear();
        for (const i32 i : outline) part.points.push_back(collider->region->points[static_cast<usize>(i)]);
        out.push_back(shadowOutline(caster, &part, world));
    }
    return out;
}

std::vector<ShadowOutline> shadowOutlines(const Scene& scene, EntityId id) {
    const ShadowCaster2D* caster = scene.get<ShadowCaster2D>(id);
    if (!caster) return {};
    const Collider2D* collider = scene.get<Collider2D>(id);
    // Without a collider, a shape casts its own shadow.
    std::optional<Collider2D> made;
    if (collider) made = colliderAsMade(scene, id, *collider);
    else if (caster->useCollider && scene.has<Shape2D>(id)) made = colliderAsMade(scene, id, {.shape = ColliderShape2D::Outline});
    if (made && made->shape == ColliderShape2D::Outline) return {}; // a line has no inside to be dark behind
    return shadowOutlines(*caster, made ? &*made : nullptr, scene.worldMatrix(id));
}

ShadowOutline shadowOutline(const Scene& scene, EntityId id) {
    std::vector<ShadowOutline> all = shadowOutlines(scene, id);
    return all.empty() ? ShadowOutline{} : std::move(all[0]);
}

std::vector<ShadowOutline> gatherShadowCasters(const Scene& scene) {
    std::vector<ShadowOutline> out;
    for (const EntityId id : scene.all()) {
        if (!scene.isActiveInHierarchy(id)) continue;
        if (const ShadowCaster2D* c = scene.get<ShadowCaster2D>(id); c && c->enabled) {
            for (ShadowOutline& o : shadowOutlines(scene, id))
                if (o.points.size() >= 3) out.push_back(std::move(o));
        }
        if (const Tilemap* tm = scene.get<Tilemap>(id); tm && tm->enabled) {
            const math::mat4 w = scene.worldMatrix(id);
            const vec2 origin{w.cols[3].x, w.cols[3].y};
            const vec2 scale{math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz())};
            for (const TileLayer& layer : tm->layers) {
                if (!layer.castsShadows) continue;
                for (const std::vector<vec2>& shape : cellShapes(layer, tm->cells())) {
                    ShadowOutline o;
                    for (const vec2 p : shape) o.points.push_back({origin.x + p.x * scale.x, origin.y + p.y * scale.y});
                    finish(o);
                    if (!o.points.empty()) out.push_back(std::move(o));
                }
            }
        }
    }
    return out;
}

void buildShadowRow(vec2 center, float radius, std::span<const ShadowOutline> casters, std::span<float> row) {
    std::fill(row.begin(), row.end(), 1.0f);
    if (!(radius > 0.0f) || !std::isfinite(center.x) || !std::isfinite(center.y) ||
        row.size() < static_cast<usize>(kDirections))
        return;
    constexpr float kNone = std::numeric_limits<float>::infinity();
    // Each caster's nearest and farthest crossing in each direction it covers (world units).
    std::vector<float> nearest(kDirections, kNone), farthest(kDirections, -kNone);
    std::vector<int> touched;
    touched.reserve(kDirections);
    for (const ShadowOutline& caster : casters) {
        if (caster.max.x < center.x - radius || caster.min.x > center.x + radius || caster.max.y < center.y - radius ||
            caster.min.y > center.y + radius)
            continue; // out of reach
        if (inside(caster, center)) continue;
        touched.clear();
        const usize n = caster.points.size();
        for (usize e = 0; e < n; ++e) {
            const vec2 a = caster.points[e] - center, b = caster.points[(e + 1) % n] - center;
            const vec2 edge = b - a;
            const float facing = cross(a, edge); // 0: the edge points at the light
            if (std::abs(facing) < 1e-9f) continue;
            // The directions between the edge's ends, the short way round.
            int i0 = directionOf(std::atan2(a.y, a.x)), i1 = directionOf(std::atan2(b.y, b.x));
            int span = i1 - i0;
            if (span > kDirections / 2) span -= kDirections;
            if (span < -kDirections / 2) span += kDirections;
            if (span < 0) {
                std::swap(i0, i1);
                span = -span;
            }
            for (int k = 0; k <= span; ++k) {
                const int i = (i0 + k) % kDirections;
                const float ang = angleOf(i);
                const vec2 d{std::cos(ang), std::sin(ang)};
                const float denom = cross(d, edge);
                if (std::abs(denom) < 1e-9f) continue;
                const float t = facing / denom;              // along the ray
                const float s = cross(a, d) / denom;         // along the edge
                if (t <= 0.0f || s < -1e-4f || s > 1.0f + 1e-4f) continue;
                if (nearest[static_cast<usize>(i)] == kNone) touched.push_back(i);
                nearest[static_cast<usize>(i)] = std::min(nearest[static_cast<usize>(i)], t);
                farthest[static_cast<usize>(i)] = std::max(farthest[static_cast<usize>(i)], t);
            }
        }
        for (const int i : touched) {
            const auto u = static_cast<usize>(i);
            // A ray that only grazes a corner crosses once: the shadow starts there.
            const float stop = farthest[u] > nearest[u] ? 0.5f * (nearest[u] + farthest[u]) : nearest[u];
            row[u] = std::min(row[u], stop / radius);
            nearest[u] = kNone;
            farthest[u] = -kNone;
        }
    }
}

float shadowStart(vec2 center, vec2 way, std::span<const ShadowOutline> casters) {
    constexpr float kNone = std::numeric_limits<float>::infinity();
    float first = kNone;
    for (const ShadowOutline& caster : casters) {
        // Whether the ray can meet the box around it at all, before its edges.
        const vec2 half = (caster.max - caster.min) * 0.5f, to = (caster.min + caster.max) * 0.5f - center;
        if (std::abs(cross(way, to)) > half.x * std::abs(way.y) + half.y * std::abs(way.x) + 1e-4f) continue;
        if (inside(caster, center)) continue;
        float nearest = kNone, farthest = -kNone;
        const usize n = caster.points.size();
        for (usize e = 0; e < n; ++e) {
            const vec2 a = caster.points[e] - center, edge = caster.points[(e + 1) % n] - caster.points[e];
            const float denom = cross(way, edge);
            if (std::abs(denom) < 1e-9f) continue;
            const float t = cross(a, edge) / denom, s = cross(a, way) / denom;
            if (t <= 0.0f || s < -1e-4f || s > 1.0f + 1e-4f) continue;
            nearest = std::min(nearest, t);
            farthest = std::max(farthest, t);
        }
        if (nearest < kNone) first = std::min(first, 0.5f * (nearest + farthest)); // halfway through it (D-137)
    }
    return first;
}

float shadowLight(std::span<const float> row, float angle, float distance, float softness) {
    if (row.size() < static_cast<usize>(kDirections)) return 1.0f;
    // As light2d.slang: five taps across nearby directions, over a width that grows with the distance past the
    // caster in the middle direction.
    const int center = directionOf(angle);
    const float blocker = row[static_cast<usize>(center)];
    const float width = std::clamp(softness, 0.0f, 1.0f) * 24.0f * std::max(distance - blocker, 0.0f) *
                        static_cast<float>(kDirections) / 360.0f;
    float lit = 0.0f;
    float turn = angle / kTau;
    turn -= std::floor(turn);
    for (int k = -2; k <= 2; ++k) {
        const float at = turn * static_cast<float>(kDirections) - 0.5f + static_cast<float>(k) * width * 0.5f, whole = std::floor(at);
        const int first = static_cast<int>(whole) + kDirections * 4;
        const auto open = [&](int i) { return distance <= row[static_cast<usize>(i % kDirections)] + 0.002f ? 1.0f : 0.0f; };
        lit += open(first) + (open(first + 1) - open(first)) * (at - whole); // some of both directions beside it (D-351)
    }
    return lit / 5.0f;
}

} // namespace ayana::scene
