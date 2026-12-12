// The Edit Collider tool's math (polish 4.6, D-135): handle drags in collider units, on turned and scaled objects.

#include "../../editor/panels/ColliderEdit.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace ayana;
using namespace ayana::editor;
using math::vec2;

namespace {
bool near(vec2 a, vec2 b, float eps = 1e-4f) { return std::abs(a.x - b.x) < eps && std::abs(a.y - b.y) < eps; }

ColliderDrag start(const scene::Collider2D& c, int part, vec2 grab = {}) {
    return {part, c.size, c.offset, grab, c.radius};
}
} // namespace

TEST_CASE("collider frame: world and collider units both ways") {
    const ColliderFrame f{{3.0f, 1.0f}, {2.0f, 0.5f}, math::kPi * 0.5f};
    const vec2 w = f.toWorld({1.0f, 2.0f}); // scaled to (2, 1), turned a quarter: (-1, 2)
    CHECK(near(w, {2.0f, 3.0f}));
    CHECK(near(f.toCollider(w), {1.0f, 2.0f}));
}

TEST_CASE("collider drag: an edge moves, the opposite side stays") {
    scene::Collider2D c; // 1 x 1 box at the middle
    const ColliderFrame f{{10.0f, 0.0f}, {1.0f, 1.0f}, 0.0f};
    dragColliderHandle(c, start(c, 4), f, {11.0f, 0.3f}, false, 0.0f); // +x edge to x = 1 (collider units)
    CHECK(near(c.size, {1.5f, 1.0f}));
    CHECK(near(c.offset, {0.25f, 0.0f}));

    scene::Collider2D d;
    dragColliderHandle(d, start(d, 2), f, {11.0f, 1.5f}, false, 0.0f); // top-right corner
    CHECK(near(d.size, {1.5f, 2.0f}));
    CHECK(near(d.offset, {0.25f, 0.5f}));

    scene::Collider2D e;
    dragColliderHandle(e, start(e, 4), f, {11.0f, 0.0f}, true, 0.0f); // Alt: around the middle
    CHECK(near(e.size, {2.0f, 1.0f}));
    CHECK(near(e.offset, {0.0f, 0.0f}));
}

TEST_CASE("collider drag: scaled and turned objects work in collider units") {
    scene::Collider2D c;
    const ColliderFrame f{{0.0f, 0.0f}, {2.0f, 2.0f}, math::kPi * 0.5f}; // turned so the +x edge points up
    dragColliderHandle(c, start(c, 4), f, {0.0f, 2.0f}, false, 0.0f);   // world (0, 2) = collider (1, 0)
    CHECK(near(c.size, {1.5f, 1.0f}));
    CHECK(near(c.offset, {0.25f, 0.0f}));
}

TEST_CASE("collider drag: snapping, the smallest size, the middle and the radius") {
    const ColliderFrame f{};
    scene::Collider2D c;
    dragColliderHandle(c, start(c, 4), f, {0.93f, 0.0f}, false, 0.5f); // snaps the edge to 1.0
    CHECK(near(c.size, {1.5f, 1.0f}));

    scene::Collider2D d;
    dragColliderHandle(d, start(d, 4), f, {-5.0f, 0.0f}, false, 0.0f); // past the other side
    CHECK(d.size.x == doctest::Approx(0.01f));
    CHECK(d.offset.x == doctest::Approx(-0.5f + 0.005f));

    scene::Collider2D m;
    dragColliderHandle(m, start(m, kColliderMiddle, {0.1f, 0.1f}), f, {0.6f, -0.4f}, false, 0.0f);
    CHECK(near(m.offset, {0.5f, -0.5f}));
    CHECK(near(m.size, {1.0f, 1.0f}));

    scene::Collider2D r;
    r.shape = scene::ColliderShape2D::Circle;
    const ColliderFrame big{{0.0f, 0.0f}, {1.0f, 3.0f}, 0.0f}; // a circle scales by the larger scale
    dragColliderHandle(r, start(r, kColliderRadius), big, {0.0f, 3.0f}, false, 0.0f);
    CHECK(r.radius == doctest::Approx(1.0f));
}

// Polish 5.5 (D-142): polygon points for Shadow Caster 2D, and casters edited with the collider handles.
TEST_CASE("edit shape: polygon points are added on the nearest edge and removed down to three") {
    std::vector<math::vec2> pts{{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    float d = 0.0f;
    CHECK(nearestPolygonEdge(pts, {1.0f, -0.1f}, d) == 0); // the bottom edge
    CHECK(d == doctest::Approx(0.1f));
    CHECK(nearestPolygonEdge(pts, {-0.2f, 1.0f}, d) == 3); // the closing edge, back to the first point
    CHECK(insertPolygonPoint(pts, 0, {1.0f, 0.0f}) == 1);
    REQUIRE(pts.size() == 5);
    CHECK(pts[1].x == doctest::Approx(1.0f));
    CHECK(insertPolygonPoint(pts, 4, {0.0f, 1.0f}) == 5); // on the closing edge: appended
    CHECK(removePolygonPoint(pts, 5));
    CHECK(removePolygonPoint(pts, 1));
    CHECK(removePolygonPoint(pts, 0));
    CHECK(pts.size() == 3);
    CHECK_FALSE(removePolygonPoint(pts, 0)); // a polygon keeps three
    CHECK_FALSE(removePolygonPoint(pts, 7));
    std::vector<math::vec2> one{{0, 0}};
    CHECK(nearestPolygonEdge(one, {0, 0}, d) == -1);
}

TEST_CASE("edit shape: a caster's own box goes through the collider handles and back") {
    scene::ShadowCaster2D caster;
    caster.shape = scene::ShadowShape2D::Capsule;
    caster.size = {1.0f, 3.0f};
    caster.offset = {0.5f, 0.0f};
    scene::Collider2D shape = casterAsCollider(caster);
    CHECK((shape.shape == scene::ColliderShape2D::Capsule));
    ColliderFrame f;
    ColliderDrag drag{4, shape.size, shape.offset, {1.0f, 0.0f}, shape.radius}; // the +x edge
    dragColliderHandle(shape, drag, f, {2.0f, 0.0f}, false, 0.0f);
    setCasterFromCollider(caster, shape);
    CHECK(caster.size.x == doctest::Approx(2.0f)); // the -x side (at 0) stays
    CHECK(caster.offset.x == doctest::Approx(1.0f));
    CHECK((caster.shape == scene::ShadowShape2D::Capsule));
}
