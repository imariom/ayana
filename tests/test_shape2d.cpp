// Vector shapes and paths (TODO 6.6, D-379): their edges, triangles, going along one, collision, shadows and damaged values.
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scene/Shadows2D.h>
#include <ayana/scene/Shape2D.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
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

// Holes, and lines that change width (TODO 9.13, D-461).
namespace {

using Ring = std::vector<vec2>;

Ring box(float x0, float y0, float x1, float y1) { return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }

float trianglesArea(const ShapeRegion& r) {
    float a = 0.0f;
    for (usize i = 0; i + 2 < r.triangles.size(); i += 3) {
        const float one = areaOf({r.points[static_cast<usize>(r.triangles[i])], r.points[static_cast<usize>(r.triangles[i + 1])], r.points[static_cast<usize>(r.triangles[i + 2])]});
        CHECK(one >= -1e-4f); // counter-clockwise
        a += one;
    }
    return a;
}

float outlinesArea(const ShapeRegion& r) {
    float a = 0.0f;
    for (const std::vector<i32>& o : r.outlines) {
        Ring ring;
        for (const i32 i : o) ring.push_back(r.points[static_cast<usize>(i)]);
        a += areaOf(ring);
    }
    return a;
}

bool within(const Ring& p, vec2 at) {
    bool in = false;
    for (usize i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if ((p[i].y > at.y) != (p[j].y > at.y) && at.x < (p[j].x - p[i].x) * (at.y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
    return in;
}

float toEdge(const Ring& p, vec2 at) {
    float best = 1e9f;
    for (usize i = 0; i < p.size(); ++i) {
        const vec2 a = p[i], way = p[(i + 1) % p.size()] - a;
        const float t = std::clamp(math::dot(at - a, way) / math::dot(way, way), 0.0f, 1.0f);
        best = std::min(best, math::length(a + way * t - at));
    }
    return best;
}

Shape2D square(float size) {
    Shape2D s;
    s.size = {size, size};
    s.rounding = 0.0f;
    return s;
}

EntityId holeIn(Scene& s, EntityId whole, float size, math::vec3 at = {}) {
    const EntityId e = s.create("Hole", whole);
    Shape2D shape = square(size);
    shape.hole = true;
    s.set(e, shape);
    s.transform(e).position = at;
    return e;
}

} // namespace

TEST_CASE("shape holes: what's left has the right size, wherever the holes are") {
    const Ring whole = box(0, 0, 10, 10);
    struct Case {
        const char* name;
        std::vector<Ring> holes;
        float area;
        usize parts;
    };
    const std::vector<Case> cases{
        {"inside", {box(4, 4, 6, 6)}, 96, 1},
        {"three inside", {box(1, 1, 2, 2), box(4, 4, 6, 6), box(7, 1, 9, 2)}, 93, 1},
        {"side by side on one height", {box(1, 4, 3, 6), box(4, 4, 6, 6), box(7, 4, 9, 6)}, 88, 1},
        {"over the edge", {box(8, 4, 12, 6)}, 96, 1},
        {"over a corner", {box(8, 8, 12, 12)}, 96, 1},
        {"with a side on the edge", {box(4, 0, 6, 3)}, 94, 1},
        {"two that overlap", {box(2, 2, 5, 5), box(4, 4, 7, 7)}, 83, 1},
        {"two that share a side", {box(2, 2, 4, 4), box(4, 2, 6, 4)}, 92, 1},
        {"the same twice", {box(2, 2, 4, 4), box(2, 2, 4, 4)}, 96, 1},
        {"one in another", {box(2, 2, 8, 8), box(4, 4, 5, 5)}, 64, 1},
        {"in two", {box(4, -1, 6, 11)}, 80, 2},
        {"in four", {box(4, -1, 6, 11), box(-1, 4, 11, 6)}, 64, 4},
        {"a frame with a piece inside", {box(2, 2, 8, 3), box(2, 7, 8, 8), box(2, 2, 3, 8), box(7, 2, 8, 8)}, 80, 2},
        {"all of it", {box(-1, -1, 11, 11)}, 0, 0},
        {"exactly all of it", {box(0, 0, 10, 10)}, 0, 0},
        {"beside it", {box(12, 0, 14, 10)}, 100, 1},
        {"none", {}, 100, 1},
    };
    for (const Case& c : cases) {
        CAPTURE(c.name);
        for (const bool turned : {false, true}) { // drawn the other way round
            std::vector<Ring> holes = c.holes;
            if (turned)
                for (Ring& h : holes) std::ranges::reverse(h);
            const ShapeRegion r = cutOut(whole, holes);
            CHECK(trianglesArea(r) == Approx(c.area).epsilon(0.002));
            CHECK(outlinesArea(r) == Approx(c.area).epsilon(0.002));
            CHECK(r.outlines.size() == c.parts);
        }
    }
}

TEST_CASE("shape holes: any holes in any shape, checked point by point") {
    u32 seed = 12345;
    const auto next = [&](float low, float high) {
        seed = seed * 1664525u + 1013904223u;
        return low + (high - low) * static_cast<float>(seed >> 8) / 16777216.0f;
    };
    const auto blob = [&](vec2 at, float size) { // it never crosses itself
        Ring r;
        const int n = 3 + static_cast<int>(next(0, 12));
        for (int i = 0; i < n; ++i) {
            const float turn = 6.2831853f * static_cast<float>(i) / static_cast<float>(n), far = size * next(0.4f, 1.0f);
            r.push_back(at + vec2{std::cos(turn) * far, std::sin(turn) * far});
        }
        return r;
    };
    int wrong = 0, asked = 0, sizes = 0;
    for (int round = 0; round < 400; ++round) {
        const Ring whole = blob({0, 0}, 5);
        std::vector<Ring> holes;
        for (int i = 0, n = 1 + static_cast<int>(next(0, 6)); i < n; ++i) holes.push_back(blob({next(-4, 4), next(-4, 4)}, next(0.3f, 2.5f)));
        const ShapeRegion r = cutOut(whole, holes);
        float rings = 0.0f;
        for (const Ring& ring : r.rings) rings += areaOf(ring);
        sizes += std::abs(trianglesArea(r) - rings) > 0.02f;
        for (int k = 0; k < 60; ++k) {
            const vec2 p{next(-5, 5), next(-5, 5)};
            float edge = toEdge(whole, p);
            bool in = within(whole, p);
            for (const Ring& h : holes) edge = std::min(edge, toEdge(h, p)), in = in && !within(h, p);
            if (edge < 0.01f) continue; // a hole may be a hair larger
            ++asked;
            wrong += inRegion(r, p) != in;
        }
    }
    CHECK(asked > 20000);
    CHECK(wrong == 0);
    CHECK(sizes == 0);
}

TEST_CASE("shape holes: a shape right under another is cut out of it, where it is") {
    Scene s;
    const EntityId whole = put(s, square(4));
    CHECK_FALSE(shapeRegion(s, whole, 0.01f, false));
    const EntityId hole = holeIn(s, whole, 1, {1, 0, 0});
    std::shared_ptr<const ShapeRegion> r = shapeRegion(s, whole, 0.01f, false);
    REQUIRE(r);
    CHECK(trianglesArea(*r) == Approx(15.0f));
    CHECK_FALSE(inRegion(*r, {1, 0}));
    CHECK(inRegion(*r, {-1, 0}));
    CHECK(shapeRegion(s, whole, 0.01f, false) == r); // kept while nothing changes
    s.transform(hole).position.x = -1.0f;
    s.transform(hole).scale = {2, 2, 1};
    r = shapeRegion(s, whole, 0.01f, false);
    CHECK(trianglesArea(*r) == Approx(12.0f).epsilon(0.001));
    CHECK_FALSE(inRegion(*r, {-1, 0}));
    s.get<Shape2D>(hole)->enabled = false;
    CHECK_FALSE(shapeRegion(s, whole, 0.01f, false));
    s.get<Shape2D>(hole)->enabled = true;
    s.get<EntityInfo>(hole)->active = false;
    CHECK_FALSE(shapeRegion(s, whole, 0.01f, false));
    s.get<EntityInfo>(hole)->active = true;
    s.get<Shape2D>(whole)->filled = false; // only a line: nothing to cut
    CHECK_FALSE(shapeRegion(s, whole, 0.01f, false));
    s.get<Shape2D>(whole)->filled = true;
    s.transform(hole).scale = {0, 0, 0};
    CHECK_FALSE(shapeRegion(s, whole, 0.01f, false));
    s.transform(hole).scale = {std::numeric_limits<float>::quiet_NaN(), 1, 1};
    (void)shapeRegion(s, whole, 0.01f, false);
}

TEST_CASE("shape holes: what falls goes through, and a ball stays inside a ring") {
    for (const bool moves : {false, true}) {
        CAPTURE(moves);
        Scene s;
        const EntityId whole = put(s, square(6));
        if (moves) s.set<RigidBody2D>(whole, {.gravityScale = 0.0f, .fixedRotation = true});
        const EntityId hole = holeIn(s, whole, 3);
        const EntityId ball = s.create("Ball");
        s.transform(ball).position = {0, 0.5f, 0};
        s.set<Collider2D>(ball, {.shape = ColliderShape2D::Circle, .radius = 0.25f});
        s.set<RigidBody2D>(ball);
        PhysicsSystem2D physics;
        physics.start(s, PhysicsSettings2D{});
        for (int i = 0; i < 60; ++i) physics.step(s, 1.0f / 60.0f);
        CHECK(s.transform(ball).position.y - s.transform(whole).position.y == Approx(-1.25f).epsilon(0.03)); // on the hole's floor
        if (moves) continue;
        // Open at the bottom, during Play: it falls out.
        s.transform(hole).position.y = -2.0f;
        physics.syncActive(s);
        for (int i = 0; i < 90; ++i) physics.step(s, 1.0f / 60.0f);
        CHECK(s.transform(ball).position.y < -4.0f);
    }
}

TEST_CASE("shape holes: the shadow has them too") {
    Scene s;
    const EntityId whole = put(s, square(4));
    s.set<ShadowCaster2D>(whole, {.useCollider = true});
    const auto area = [&] {
        float a = 0.0f;
        for (const ShadowOutline& o : shadowOutlines(s, whole)) a += std::abs(areaOf(o.points));
        return a;
    };
    CHECK(area() == Approx(16.0f));
    const EntityId hole = holeIn(s, whole, 2);
    CHECK(area() == Approx(12.0f));
    s.get<Shape2D>(hole)->size = {1, 6}; // cut in two
    CHECK(shadowOutlines(s, whole).size() == 2);
    CHECK(area() == Approx(12.0f).epsilon(0.001));
}

TEST_CASE("shape widths: a line's width goes from one point to the next") {
    std::vector<PathPoint> points{{{0, 0}}, {{4, 0}}, {{8, 0}}};
    points[1].width = 3.0f;
    points[2].width = 0.0f;
    std::vector<float> widths;
    const Ring line = pathLine(points, false, 0.01f, &widths);
    REQUIRE(widths.size() == line.size());
    CHECK(widths.front() == Approx(1.0f));
    CHECK(widths.back() == Approx(0.0f));
    CHECK(*std::ranges::max_element(widths) == Approx(3.0f));
    // A point put in between is as wide as the line was there.
    const int at = addPathPoint(points, false, {2, 0});
    REQUIRE(at == 1);
    CHECK(points[1].width == Approx(2.0f).epsilon(0.02));
    // As solid as it looks.
    Scene s;
    Shape2D shape = path({{{-4, 0}}, {{4, 0}}}, false);
    shape.outline = 1.0f;
    shape.points[1].width = 0.0f;
    const EntityId e = put(s, shape);
    const Collider2D made = colliderAsMade(s, e, *s.get<Collider2D>(e));
    REQUIRE(made.radii.size() == made.points.size());
    PhysicsSystem2D physics;
    physics.start(s, PhysicsSettings2D{});
    const auto thick = physics.raycast({-3.9f, 4}, {-3.9f, -4}), thin = physics.raycast({3.5f, 4}, {3.5f, -4});
    REQUIRE((thick && thin));
    CHECK(thick->point.y > 0.4f);
    CHECK(thin->point.y < 0.15f);
    std::optional<Scene> back = readScene(writeScene(s));
    REQUIRE(back);
    CHECK((back->get<Shape2D>(back->find(s.guid(e)))->points == shape.points));
}

TEST_CASE("shape holes: what 200 that overlap cost" * doctest::skip()) {
    std::vector<Ring> holes;
    for (int i = 0; i < 200; ++i) {
        Ring r;
        for (int k = 0; k < 24; ++k) {
            const float turn = 6.2831853f * static_cast<float>(k) / 24.0f;
            r.push_back({static_cast<float>(i % 40) * 0.35f - 7.0f + std::cos(turn) * 0.65f, static_cast<float>(i / 40) * 0.8f - 3.0f + std::sin(turn + static_cast<float>(i)) * 0.65f});
        }
        holes.push_back(std::move(r));
    }
    const auto start = std::chrono::steady_clock::now();
    usize parts = 0;
    for (int i = 0; i < 20; ++i) parts += cutOut(box(-8, -3.5f, 8, 1), holes).outlines.size();
    MESSAGE((parts / 20) << " parts in " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 20 << " ms");
}
