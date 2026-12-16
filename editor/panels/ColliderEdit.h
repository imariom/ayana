#pragma once

#include <ayana/scene/Components.h>
#include <ayana/scene/Scene.h>

#include <span>
#include <vector>

namespace ayana::editor {

// A Collider 2D's frame in the world: where its object is, turned and scaled (polish 4.6, D-135).
struct ColliderFrame {
    math::vec2 position{};
    math::vec2 scale{1.0f, 1.0f};
    float angle = 0.0f;
    static ColliderFrame of(const scene::Scene& scene, scene::EntityId e);
    // Collider units (the component's size and offset) -> world, and back.
    math::vec2 toWorld(math::vec2 colliderUnits) const;
    math::vec2 toCollider(math::vec2 world) const;
};

// The Edit Collider tool's handles: 0..3 corners and 4..7 edges (+x, -x, +y, -y) of a box or capsule, 8 the
// middle, 9..12 a circle's radius.
enum ColliderHandle : int { kColliderMiddle = 8, kColliderRadius = 9 };
math::vec2 colliderHandleDirection(int part); // for 0..7

// A handle drag: the collider as it was when the drag started, and where (in collider units) it was grabbed.
struct ColliderDrag {
    int part = -1;
    math::vec2 size{}, offset{}, grab{};
    float radius = 0.0f;
};

// Applies a drag of `drag`'s handle to the mouse at `mouseWorld`. Edges and corners keep the opposite side in place
// (with `centered`, the middle); the middle moves the offset; a radius handle sets the radius. `snap` > 0 rounds
// the dragged edge (or offset, or radius) to that step. Sizes stay at least 0.01.
void dragColliderHandle(scene::Collider2D& collider, const ColliderDrag& drag, const ColliderFrame& frame,
                        math::vec2 mouseWorld, bool centered, float snap);

// A Shadow Caster 2D's own Box, Circle or Capsule as a collider of the same shape, so the same handles edit it
// (D-142), and back.
scene::Collider2D casterAsCollider(const scene::ShadowCaster2D& caster);
void setCasterFromCollider(scene::ShadowCaster2D& caster, const scene::Collider2D& shape);

// Polygon points (Shadow Caster 2D, D-142; Collider 2D, D-212). The edge nearest `p` (edge i runs from point i to point i + 1, the
// last back to the first) and its distance; -1 with fewer than two points.
int nearestPolygonEdge(std::span<const math::vec2> points, math::vec2 p, float& distance);
// Inserts `p` into edge `edge` (after point `edge`). Returns the new point's index.
int insertPolygonPoint(std::vector<math::vec2>& points, int edge, math::vec2 p);
// Whether `p` is inside (also a concave one).
bool insidePolygon(std::span<const math::vec2> points, math::vec2 p);
// Removes point `index` while more than three remain. Returns whether it did.
bool removePolygonPoint(std::vector<math::vec2>& points, int index);

} // namespace ayana::editor
