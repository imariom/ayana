#include "ColliderEdit.h"

#include <limits>

#include <algorithm>
#include <array>
#include <cmath>

namespace ayana::editor {

using math::vec2;

ColliderFrame ColliderFrame::of(const scene::Scene& scene, scene::EntityId e) {
    const math::mat4 w = scene.worldMatrix(e);
    return {{w.cols[3].x, w.cols[3].y},
            {math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz())},
            std::atan2(w.cols[0].y, w.cols[0].x)};
}

vec2 ColliderFrame::toWorld(vec2 u) const {
    const vec2 p{u.x * scale.x, u.y * scale.y};
    const float cs = std::cos(angle), sn = std::sin(angle);
    return {position.x + p.x * cs - p.y * sn, position.y + p.x * sn + p.y * cs};
}

vec2 ColliderFrame::toCollider(vec2 w) const {
    const vec2 d = w - position;
    const float cs = std::cos(angle), sn = std::sin(angle);
    const vec2 p{d.x * cs + d.y * sn, -d.x * sn + d.y * cs};
    return {scale.x != 0.0f ? p.x / scale.x : 0.0f, scale.y != 0.0f ? p.y / scale.y : 0.0f};
}

vec2 colliderHandleDirection(int part) {
    static constexpr std::array<vec2, 8> kDirs = {vec2{-1, -1}, vec2{1, -1}, vec2{1, 1}, vec2{-1, 1},
                                                  vec2{1, 0},   vec2{-1, 0}, vec2{0, 1}, vec2{0, -1}};
    return part >= 0 && part < 8 ? kDirs[static_cast<std::size_t>(part)] : vec2{};
}

namespace {
float snapTo(float v, float step) { return step > 0.0f ? std::round(v / step) * step : v; }
} // namespace

void dragColliderHandle(scene::Collider2D& col, const ColliderDrag& drag, const ColliderFrame& f, vec2 mouseWorld,
                        bool centered, float snap) {
    constexpr float kMinSize = 0.01f;
    const vec2 u = f.toCollider(mouseWorld);
    if (drag.part == kColliderMiddle) { // move the collider within its object
        const vec2 offset = drag.offset + (u - drag.grab);
        col.offset = {snapTo(offset.x, snap), snapTo(offset.y, snap)};
        return;
    }
    if (drag.part >= kColliderRadius) { // physics scales a circle by the larger scale
        const vec2 d = mouseWorld - f.toWorld(drag.offset);
        const float r = std::sqrt(d.x * d.x + d.y * d.y) / std::max(1e-6f, std::max(f.scale.x, f.scale.y));
        col.radius = std::max(kMinSize, snapTo(r, snap * 0.5f));
        return;
    }
    const vec2 dir = colliderHandleDirection(drag.part);
    const vec2 half0{std::abs(drag.size.x) * 0.5f, std::abs(drag.size.y) * 0.5f};
    for (int axis = 0; axis < 2; ++axis) {
        const float sign = axis == 0 ? dir.x : dir.y;
        if (sign == 0.0f) continue;
        const float o0 = axis == 0 ? drag.offset.x : drag.offset.y;
        const float h0 = axis == 0 ? half0.x : half0.y;
        const float edge = snapTo(axis == 0 ? u.x : u.y, snap);
        float s, o;
        if (centered) {
            s = std::max(kMinSize, 2.0f * std::abs(edge - o0));
            o = o0;
        } else {
            const float opposite = o0 - sign * h0;
            s = std::max(kMinSize, sign * (edge - opposite));
            o = opposite + sign * s * 0.5f;
        }
        (axis == 0 ? col.size.x : col.size.y) = s;
        (axis == 0 ? col.offset.x : col.offset.y) = o;
    }
}

scene::Collider2D casterAsCollider(const scene::ShadowCaster2D& caster) {
    scene::Collider2D c;
    c.shape = caster.shape == scene::ShadowShape2D::Circle    ? scene::ColliderShape2D::Circle
              : caster.shape == scene::ShadowShape2D::Capsule ? scene::ColliderShape2D::Capsule
                                                              : scene::ColliderShape2D::Box;
    c.size = caster.size;
    c.radius = caster.radius;
    c.offset = caster.offset;
    return c;
}

void setCasterFromCollider(scene::ShadowCaster2D& caster, const scene::Collider2D& shape) {
    caster.size = shape.size;
    caster.radius = shape.radius;
    caster.offset = shape.offset;
}

int nearestPolygonEdge(std::span<const math::vec2> points, math::vec2 p, float& distance) {
    distance = std::numeric_limits<float>::max();
    if (points.size() < 2) return -1;
    int best = -1;
    for (usize i = 0; i < points.size(); ++i) {
        const math::vec2 a = points[i], b = points[(i + 1) % points.size()];
        const math::vec2 ab = b - a;
        const float len2 = math::dot(ab, ab);
        const float t = len2 > 0.0f ? std::clamp(math::dot(p - a, ab) / len2, 0.0f, 1.0f) : 0.0f;
        const float d = math::length(p - (a + ab * t));
        if (d < distance) {
            distance = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

int insertPolygonPoint(std::vector<math::vec2>& points, int edge, math::vec2 p) {
    const int at = std::clamp(edge + 1, 0, static_cast<int>(points.size()));
    points.insert(points.begin() + at, p);
    return at;
}

bool insidePolygon(std::span<const math::vec2> points, math::vec2 p) {
    bool in = false;
    for (usize i = 0, j = points.size() - 1; i < points.size(); j = i++) {
        const math::vec2 a = points[i], b = points[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
    }
    return in;
}

bool removePolygonPoint(std::vector<math::vec2>& points, int index) {
    if (points.size() <= 3 || index < 0 || index >= static_cast<int>(points.size())) return false;
    points.erase(points.begin() + index);
    return true;
}

} // namespace ayana::editor
