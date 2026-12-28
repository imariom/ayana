// Vector shapes and paths (TODO 6.6, D-379): their edges, triangles, going along one, collision, shadows and damaged values.
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scene/Shadows2D.h>
#include <ayana/scene/Shape2D.h>
#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <vector>

using namespace ayana;
using namespace ayana::scene;
using doctest::Approx;
using math::vec2;

namespace {

float areaOf(const std::vector<vec2>& p) { // above 0 counter-clockwise
    float a = 0.0f;
    for (usize i = 0; i < p.size(); ++i) {
        const vec2 u = p[i], v = p[(i + 1) % p.size()];
        a += (u.x * v.y - v.x * u.y) * 0.5f;
    }
    return a;
}

Shape2D path(std::vector<PathPoint> points, bool closed = true) {
    Shape2D s;
    s.kind = ShapeKind::Path;
    s.points = std::move(points);
    s.closed = closed;
    return s;
}

const std::vector<PathPoint> kHill{{{-6, -2}}, {{6, -2}}, {{6, 0}}, {{2, 1}, PathJoint::Smooth}, {{-2, 0}, PathJoint::Smooth}, {{-6, 0}}};

EntityId put(Scene& s, const Shape2D& shape, ColliderShape2D collider = ColliderShape2D::Outline) {
    const EntityId e = s.create("Ground");
    s.set(e, shape);
    s.set<Collider2D>(e, {.shape = collider});
    return e;
}

} // namespace

TEST_CASE("shapes: the edge of each kind, counter-clockwise and as large as it should be") {
    Shape2D s;
    s.size = {4, 2};
    s.rounding = 0.0f;
    std::vector<vec2> edge = shapeEdge(s, 0.001f);
    CHECK(edge.size() == 4);
    CHECK(areaOf(edge) == Approx(8.0f));
    s.rounding = 0.5f; // four corners each lose r² - πr²/4
    CHECK(areaOf(shapeEdge(s, 0.001f)) == Approx(8.0f - (4.0f - math::kPi) * 0.25f).epsilon(0.002));
    s.rounding = 50.0f; // no more than half its height
    CHECK(areaOf(shapeEdge(s, 0.001f)) == Approx(8.0f - (4.0f - math::kPi)).epsilon(0.002));
    s.kind = ShapeKind::Ellipse;
    CHECK(areaOf(shapeEdge(s, 0.0005f)) == Approx(math::kPi * 2.0f).epsilon(0.002));
    CHECK(shapeEdge(s, 0.1f).size() < shapeEdge(s, 0.001f).size());
    s.kind = ShapeKind::Star;
    s.rounding = 0.0f;
    s.tips = 5;
    s.inner = 0.5f;
    s.size = {2, 2};
    edge = shapeEdge(s, 0.001f);
    CHECK(edge.size() == 10);
    CHECK(areaOf(edge) == Approx(5.0f * 0.5f * std::cos(math::kPi / 5.0f) * std::sin(math::kPi / 5.0f)).epsilon(0.001));
    CHECK(areaOf(shapeEdge(path({{{0, 0}}, {{0, 2}}, {{2, 2}}, {{2, 0}}}), 0.01f)) == Approx(4.0f)); // drawn clockwise
}

TEST_CASE("paths: a curve is within what it may be off, and Free handles are used") {
    // A quarter of a circle, as four-point curves come within 0.03% of.
    const float k = 0.5522847f;
    const std::vector<PathPoint> arc{{{1, 0}, PathJoint::Free, {0, -k}, {0, k}}, {{0, 1}, PathJoint::Free, {k, 0}, {-k, 0}}};
    const std::vector<vec2> line = pathLine(arc, false, 0.002f);
    CHECK(line.size() > 4);
    for (const vec2 p : line) CHECK(math::length(p) == Approx(1.0f).epsilon(0.001));
    for (usize i = 0; i + 1 < line.size(); ++i) CHECK(math::length((line[i] + line[i + 1]) * 0.5f) > 0.997f);
    CHECK(pathLength(line, false) == Approx(math::kPi / 2.0f).epsilon(0.002));
    CHECK(pathLine(arc, false, 1e-12f).size() <= 2048);
}

TEST_CASE("paths: the triangles cover the outline, also one that turns inwards") {
    const std::vector<vec2> c{{0, 0}, {4, 0}, {4, 1}, {1, 1}, {1, 3}, {4, 3}, {4, 4}, {0, 4}};
    const std::vector<i32> t = triangulate(c);
    REQUIRE(t.size() == (c.size() - 2) * 3);
    float sum = 0.0f;
    for (usize i = 0; i < t.size(); i += 3) {
        const float a = areaOf({c[static_cast<usize>(t[i])], c[static_cast<usize>(t[i + 1])], c[static_cast<usize>(t[i + 2])]});
        CHECK(a >= 0.0f);
        sum += a;
    }
    CHECK(sum == Approx(areaOf(c)));
    const std::vector<vec2> crossed{{0, 0}, {2, 2}, {2, 0}, {0, 2}};
    for (const i32 i : triangulate(crossed)) CHECK((i >= 0 && i < 4)); // and it ends
}

TEST_CASE("paths: along one, round a closed one, and the nearest place") {
    const std::vector<vec2> square{{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    CHECK(pathLength(square, true) == Approx(8.0f));
    CHECK(pathLength(square, false) == Approx(6.0f));
    const PathPlace p = pathPlace(square, true, 3.0f);
    CHECK(p.at.x == Approx(2.0f));
    CHECK(p.at.y == Approx(1.0f));
    CHECK(p.along.y == Approx(1.0f));
    CHECK(pathPlace(square, true, 11.0f).at.y == Approx(1.0f)); // once round
    CHECK(pathPlace(square, true, -1.0f).at.y == Approx(1.0f)); // backwards: up the left side
    CHECK(pathPlace(square, true, -1.0f).at.x == Approx(0.0f));
    CHECK(pathPlace(square, false, 11.0f).at.x == Approx(0.0f)); // the end
    CHECK(pathPlace(square, false, 11.0f).at.y == Approx(2.0f));
    CHECK(pathNearest(square, true, {2.5f, 1.5f}) == Approx(3.5f));
    CHECK(pathNearest(square, false, {-1.0f, 1.0f}) != Approx(7.0f)); // no left side when it's open
}

TEST_CASE("paths: a point added on the line doesn't change its form") {
    for (const bool closed : {true, false}) {
        CAPTURE(closed);
        std::vector<PathPoint> points = kHill;
        const std::vector<vec2> before = pathLine(points, closed, 0.001f);
        const int at = addPathPoint(points, closed, {0.0f, 0.6f});
        CHECK(at == 4); // between the two smooth ones
        CHECK(addPathPoint(points, closed, {0.0f, -2.2f}) == 1); // on the straight bottom: a corner
        CHECK((points[1].joint == PathJoint::Corner));
        const std::vector<vec2> after = pathLine(points, closed, 0.001f);
        for (const vec2 p : after) CHECK(math::length(pathPlace(before, closed, pathNearest(before, closed, p)).at - p) < 0.01f);
        CHECK(pathLength(after, closed) == Approx(pathLength(before, closed)).epsilon(0.001));
    }
}

TEST_CASE("shapes: what a click hits, and the box around it") {
    Shape2D s;
    s.kind = ShapeKind::Ellipse;
    s.size = {4, 2};
    s.outline = 0.0f;
    CHECK(shapeHit(s, {1.5f, 0.0f}, 0.0f));
    CHECK_FALSE(shapeHit(s, {1.9f, 0.9f}, 0.0f)); // in its box's corner
    CHECK(shapeHit(s, {2.05f, 0.0f}, 0.1f));
    const auto box = shapeBounds(s);
    REQUIRE(box);
    CHECK(box->z == Approx(2.0f));
    const Shape2D line = path({{{0, 0}}, {{4, 0}}, {{4, 4}}}, false);
    CHECK(shapeHit(line, {2.0f, 0.02f}, 0.1f));
    CHECK_FALSE(shapeHit(line, {3.0f, 1.0f}, 0.1f)); // no inside
    CHECK_FALSE(shapeBounds(path({})));
}

TEST_CASE("shapes: things land on the outline, roll down it, and queries see its inside") {
    Scene s;
    const EntityId ground = put(s, path(kHill));
    const EntityId ball = s.create("Ball");
    s.transform(ball).position = {-4, 2, 0};
    s.set<Collider2D>(ball, {.shape = ColliderShape2D::Circle, .radius = 0.25f});
    s.set<RigidBody2D>(ball);
    PhysicsSystem2D physics;
    physics.start(s, PhysicsSettings2D{});
    for (int i = 0; i < 90; ++i) physics.step(s, 1.0f / 60.0f);
    CHECK(s.transform(ball).position.y > 0.0f);
    CHECK(s.transform(ball).position.y < 0.6f);
    const auto down = physics.raycast({2.0f, 4.0f}, {2.0f, -10.0f}, 0xFFFF, false, ball);
    REQUIRE(down);
    CHECK(down->entity == ground);
    CHECK(down->point.y == Approx(1.0f).epsilon(0.006));
    // The path changes during Play, and what's solid with it.
    s.get<Shape2D>(ground)->points[3].at.y = 2.0f;
    physics.syncActive(s); // as each frame does
    const auto higher = physics.raycast({2.0f, 4.0f}, {2.0f, -10.0f}, 0xFFFF, false, ball);
    REQUIRE(higher);
    CHECK(higher->point.y == Approx(2.0f).epsilon(0.006));
}

TEST_CASE("shapes: a round one rolls down a slope") {
    Scene s;
    put(s, path({{{-5, -1}}, {{5, -1}}, {{-5, 1}}}));
    Shape2D wheel;
    wheel.kind = ShapeKind::Ellipse;
    wheel.size = {1, 1};
    const EntityId e = put(s, wheel);
    s.transform(e).position = {-2, 1.5f, 0};
    s.set<RigidBody2D>(e, {.fixedRotation = false});
    CHECK((colliderAsMade(s, e, *s.get<Collider2D>(e)).shape == ColliderShape2D::Circle));
    PhysicsSystem2D physics;
    physics.start(s, PhysicsSettings2D{});
    for (int i = 0; i < 90; ++i) physics.step(s, 1.0f / 60.0f);
    CHECK(s.transform(e).position.x > -1.0f);
    s.transform(e).scale = {2, 1, 1}; // no longer round
    CHECK((colliderAsMade(s, e, *s.get<Collider2D>(e)).shape == ColliderShape2D::Polygon));
}

TEST_CASE("shapes: a falling star, and an open line that's solid from both sides") {
    Scene s;
    put(s, path({{{-5, 0}}, {{5, 0}}}, false));
    Shape2D star;
    star.kind = ShapeKind::Star;
    star.size = {1, 1};
    const EntityId e = put(s, star);
    s.transform(e).position = {0, 3, 0};
    s.set<RigidBody2D>(e);
    const EntityId up = s.create("Up");
    s.transform(up).position = {3, -2, 0};
    s.set<Collider2D>(up, {.shape = ColliderShape2D::Circle, .radius = 0.25f});
    s.set<RigidBody2D>(up);
    PhysicsSystem2D physics;
    physics.start(s, PhysicsSettings2D{});
    physics.setVelocity(s, up, {0, 12});
    for (int i = 0; i < 120; ++i) physics.step(s, 1.0f / 60.0f);
    CHECK(s.transform(e).position.y > 0.2f);
    CHECK(s.transform(e).position.y < 0.7f);
    CHECK(s.transform(up).position.y < 0.0f); // it stopped under the line
}

TEST_CASE("shapes: a square from an outline casts the same shadow as a box") {
    Scene s;
    const EntityId e = s.create("Shape");
    Shape2D shape;
    shape.size = {2, 2};
    shape.rounding = 0.0f;
    s.set(e, shape);
    s.set<ShadowCaster2D>(e, {.useCollider = true});
    ShadowOutline outline = shadowOutline(s, e);
    CHECK(outline.points.size() == 4);
    CHECK(outline.max.x == Approx(1.0f));
    s.set<Shape2D>(e, path({{{0, 0}}, {{4, 0}}}, false));
    CHECK(shadowOutline(s, e).points.empty()); // no inside
}

TEST_CASE("shapes: saved and read back, with its points and strips") {
    Scene a;
    Shape2D shape = path(kHill);
    shape.points[3].joint = PathJoint::Free;
    shape.points[3].handleIn = {1, 0.25f};
    shape.edges.push_back({.texture = "Textures/grass.png", .height = 0.5f});
    const EntityId e = put(a, shape);
    const Guid id = a.guid(e);
    std::optional<Scene> b = readScene(writeScene(a));
    REQUIRE(b);
    const Shape2D* read = b->get<Shape2D>(b->find(id));
    REQUIRE(read);
    CHECK((read->points == shape.points));
    CHECK((read->edges == shape.edges));
    CHECK((b->get<Collider2D>(b->find(id))->shape == ColliderShape2D::Outline));
}

TEST_CASE("shapes: values that aren't numbers, or make no sense, do no harm") {
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (const ShapeKind kind : {ShapeKind::Rectangle, ShapeKind::Ellipse, ShapeKind::Star, ShapeKind::Path})
        for (const float bad : {nan, inf, -1.0f, 0.0f, 1e30f}) {
            Shape2D s;
            s.kind = kind;
            s.size = {bad, 1};
            s.rounding = s.inner = s.outline = s.glow = bad;
            s.tips = -4;
            s.points = {{{bad, 0}}, {{1, bad}, PathJoint::Smooth}, {{0, 1}, PathJoint::Free, {bad, 0}, {0, bad}}, {{0, 1}}};
            for (const float tolerance : {0.01f, 0.0f, nan}) {
                for (const vec2 p : shapeEdge(s, tolerance)) CHECK((std::isfinite(p.x) && std::isfinite(p.y)));
                (void)shapeMesh(s, tolerance, {});
            }
            (void)shapeBounds(s);
            (void)shapeHit(s, {bad, 0}, 0.1f);
            Scene scn;
            put(scn, s);
            PhysicsSystem2D physics;
            physics.start(scn, PhysicsSettings2D{});
            physics.step(scn, 1.0f / 60.0f);
        }
}
