#include <ayana/physics/Polygon.h>
#include <ayana/physics/World2D.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace ayana;
using namespace ayana::physics;

namespace {
// A static ground box whose top surface is at y = 0.
BodyId makeGround(World2D& w) {
    const BodyId g = w.createBody({.type = BodyType::Static, .position = {0.0f, -0.5f}});
    w.addBox(g, {50.0f, 0.5f}, {}, 0.0f, {});
    return g;
}
} // namespace

TEST_CASE("a dynamic box falls and comes to rest on the ground") {
    World2D w({0.0f, -10.0f});
    makeGround(w);
    const BodyId box = w.createBody({.position = {0.0f, 5.0f}, .userData = 42});
    w.addBox(box, {0.5f, 0.5f}, {}, 0.0f, {});
    CHECK(w.userData(box) == 42);
    CHECK(w.bodyCount() == 2);
    for (int i = 0; i < 240; ++i) w.stepOnce(); // 4 seconds
    CHECK(w.position(box).y == doctest::Approx(0.5f).epsilon(0.02)); // half extent above the ground
    CHECK(w.position(box).x == doctest::Approx(0.0f).epsilon(0.01));
    CHECK(std::abs(w.velocity(box).y) < 0.05f);
}

TEST_CASE("collision layers: shapes on layers that don't collide pass through") {
    World2D w({0.0f, -10.0f});
    const BodyId ground = w.createBody({.type = BodyType::Static, .position = {0.0f, -0.5f}});
    w.addBox(ground, {50.0f, 0.5f}, {}, 0.0f, {.category = 1u << 0, .mask = 0xFFFF & ~(1u << 2)}); // not layer 2
    const BodyId lands = w.createBody({.position = {-2.0f, 3.0f}});
    w.addBox(lands, {0.5f, 0.5f}, {}, 0.0f, {.category = 1u << 1});
    const BodyId falls = w.createBody({.position = {2.0f, 3.0f}});
    w.addBox(falls, {0.5f, 0.5f}, {}, 0.0f, {.category = 1u << 2, .mask = 0xFFFF & ~(1u << 0)});
    for (int i = 0; i < 180; ++i) w.stepOnce();
    CHECK(w.position(lands).y == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(w.position(falls).y < -5.0f);
}

TEST_CASE("step() uses fixed 60 Hz steps and keeps the remainder") {
    World2D w;
    CHECK(w.step(1.0f / 60.0f + 0.001f) == 1);
    CHECK(w.step(1.0f / 60.0f - 0.001f) == 1); // the carried 0.001 s completes a step
    CHECK(w.step(0.0f) == 0);
    CHECK(w.step(10.0f) == 15); // clamped to 0.25 s
}

TEST_CASE("gravity scale, fixed rotation and impulses") {
    World2D w({0.0f, -10.0f});
    const BodyId floating = w.createBody({.position = {0, 10}, .gravityScale = 0.0f});
    w.addCircle(floating, 0.5f, {}, {});
    for (int i = 0; i < 60; ++i) w.stepOnce();
    CHECK(w.position(floating).y == doctest::Approx(10.0f));

    w.applyImpulse(floating, {w.velocity(floating).x + 2.0f, 0.0f});
    for (int i = 0; i < 30; ++i) w.stepOnce();
    CHECK(w.position(floating).x > 0.5f);

    const BodyId spinner = w.createBody({.position = {5, 10}, .fixedRotation = true});
    w.addBox(spinner, {1.0f, 0.2f}, {0.8f, 0.0f}, 0.0f, {}); // off-center mass
    makeGround(w);
    for (int i = 0; i < 120; ++i) w.stepOnce();
    CHECK(w.angle(spinner) == doctest::Approx(0.0f));
}

TEST_CASE("restitution makes a ball bounce") {
    World2D w({0.0f, -10.0f});
    makeGround(w);
    const BodyId ball = w.createBody({.position = {0, 3}});
    w.addCircle(ball, 0.25f, {}, {.restitution = 0.8f});
    bool wentUp = false;
    for (int i = 0; i < 120; ++i) {
        w.stepOnce();
        if (w.velocity(ball).y > 1.0f) wentUp = true;
    }
    CHECK(wentUp);
}

TEST_CASE("sensors report begin and end overlaps") {
    World2D w({0.0f, -10.0f});
    const BodyId sensor = w.createBody({.type = BodyType::Static, .position = {0, 2}});
    w.addBox(sensor, {1.0f, 0.25f}, {}, 0.0f, {.sensor = true});
    const BodyId ball = w.createBody({.position = {0, 4}});
    w.addCircle(ball, 0.2f, {}, {});
    int begins = 0, ends = 0;
    for (int i = 0; i < 90; ++i) {
        w.step(World2D::kFixedStep);
        for (const SensorEvent& e : w.sensorEvents()) {
            CHECK(e.sensor == sensor);
            CHECK(e.visitor == ball);
            (e.begin ? begins : ends)++;
        }
    }
    CHECK(begins == 1);
    CHECK(ends == 1); // fell through it (sensors don't collide)
}

TEST_CASE("raycast finds the closest body") {
    World2D w;
    const BodyId ground = makeGround(w);
    const auto hit = w.raycast({0.0f, 10.0f}, {0.0f, -10.0f});
    REQUIRE(hit.has_value());
    CHECK(hit->body == ground);
    CHECK(hit->point.y == doctest::Approx(0.0f).epsilon(1e-4));
    CHECK(hit->normal.y == doctest::Approx(1.0f));
    CHECK_FALSE(w.raycast({0.0f, 10.0f}, {0.0f, 5.0f}).has_value());
}

TEST_CASE("destroyed bodies are no longer valid") {
    World2D w;
    const BodyId b = w.createBody({});
    CHECK(w.isValid(b));
    w.destroyBody(b);
    CHECK_FALSE(w.isValid(b));
    CHECK_FALSE(w.isValid(BodyId{}));
}

TEST_CASE("queries skip triggers unless asked, and can skip one body (D-129)") {
    World2D w({0.0f, 0.0f});
    const BodyId trigger = w.createBody({.type = BodyType::Static, .position = {2.0f, 0.0f}, .userData = 1});
    w.addBox(trigger, {0.5f, 2.0f}, {}, 0.0f, {.sensor = true});
    const BodyId wall = w.createBody({.type = BodyType::Static, .position = {4.0f, 0.0f}, .userData = 2});
    w.addBox(wall, {0.5f, 2.0f}, {}, 0.0f, {});

    const auto hit = w.raycast({0.0f, 0.0f}, {10.0f, 0.0f});
    REQUIRE(hit);
    CHECK(hit->body == wall); // through the trigger
    CHECK(hit->point.x == doctest::Approx(3.5f));
    const auto withTriggers = w.raycast({0.0f, 0.0f}, {10.0f, 0.0f}, {.triggers = true});
    REQUIRE(withTriggers);
    CHECK(withTriggers->body == trigger);
    CHECK_FALSE(w.raycast({0.0f, 0.0f}, {10.0f, 0.0f}, {.ignore = 2}));

    CHECK(w.overlapCircle({3.0f, 0.0f}, 1.2f) == std::vector<BodyId>{wall});
    CHECK(w.overlapCircle({3.0f, 0.0f}, 1.2f, {.triggers = true}).size() == 2);
    CHECK(w.overlapCircle({3.0f, 0.0f}, 0.4f).empty()); // between the two: touches neither
}

TEST_CASE("queries look at the layers asked for, whatever those layers collide with") {
    World2D w({0.0f, 0.0f});
    const BodyId lonely = w.createBody({.type = BodyType::Static, .position = {2.0f, 0.0f}});
    w.addBox(lonely, {0.5f, 2.0f}, {}, 0.0f, {.category = 1u << 3, .mask = 0}); // collides with nothing
    const BodyId ground = w.createBody({.type = BodyType::Static, .position = {4.0f, 0.0f}});
    w.addBox(ground, {0.5f, 2.0f}, {}, 0.0f, {.category = 1u << 1, .mask = 0xFFFF});

    const auto any = w.raycast({0.0f, 0.0f}, {10.0f, 0.0f});
    REQUIRE(any);
    CHECK(any->body == lonely);
    const auto onlyGround = w.raycast({0.0f, 0.0f}, {10.0f, 0.0f}, {.layers = 1u << 1});
    REQUIRE(onlyGround);
    CHECK(onlyGround->body == ground);
    CHECK_FALSE(w.raycast({0.0f, 0.0f}, {10.0f, 0.0f}, {.layers = 1u << 5}));
    CHECK(w.overlapBox({3.0f, 0.0f}, {1.5f, 0.5f}, 0.0f, {.layers = 1u << 3}) == std::vector<BodyId>{lonely});
}

TEST_CASE("overlapBox uses the box's real shape, turned") {
    World2D w({0.0f, 0.0f});
    const BodyId ball = w.createBody({.type = BodyType::Static, .position = {1.2f, 1.2f}});
    w.addCircle(ball, 0.2f, {}, {});
    CHECK(w.overlapBox({0.0f, 0.0f}, {1.0f, 1.0f}, 0.0f).empty());          // the corner is at (1, 1)
    CHECK(w.overlapBox({0.0f, 0.0f}, {2.0f, 0.1f}, 0.785398f).size() == 1); // a long thin box at 45 degrees
    CHECK(w.overlapBox({0.0f, 0.0f}, {0.0f, 1.0f}, 0.0f).empty());          // no size: nothing, no crash
    CHECK(w.overlapCircle({0.0f, 0.0f}, -1.0f).empty());
}

TEST_CASE("a ray skips the shape it starts in") {
    World2D w({0.0f, 0.0f});
    const BodyId ground = w.createBody({.type = BodyType::Static, .position = {0.0f, -0.5f}});
    w.addBox(ground, {10.0f, 0.5f}, {}, 0.0f, {});
    const BodyId player = w.createBody({.position = {0.0f, 0.5f}});
    w.addCapsule(player, {0.0f, -0.1f}, {0.0f, 0.1f}, 0.4f, {});
    const auto hit = w.raycast({0.0f, 0.15f}, {0.0f, -0.1f}); // from inside the player to under its feet
    REQUIRE(hit);
    CHECK(hit->body == ground);
}

namespace {

float areaOf(const std::vector<math::vec2>& p) {
    float a = 0.0f;
    for (usize i = 0; i < p.size(); ++i) a += p[i].x * p[(i + 1) % p.size()].y - p[i].y * p[(i + 1) % p.size()].x;
    return a * 0.5f;
}

} // namespace

TEST_CASE("outlines are cut into convex pieces that cover them (D-212)") {
    const std::vector<math::vec2> square{{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    const std::vector<math::vec2> l{{0, 0}, {3, 0}, {3, 1}, {1, 1}, {1, 3}, {0, 3}};
    std::vector<math::vec2> star, round;
    for (int i = 0; i < 10; ++i) {
        const float a = static_cast<float>(i) * 0.6283185f, r = i % 2 ? 0.4f : 1.0f;
        star.push_back({std::cos(a) * r, std::sin(a) * r});
    }
    for (int i = 0; i < 40; ++i) {
        const float a = static_cast<float>(i) * 0.1570796f;
        round.push_back({std::cos(a), std::sin(a)});
    }
    CHECK(convexPieces(square).size() == 1);
    CHECK(convexPieces(l).size() == 2);
    for (std::vector<math::vec2> outline : {square, l, star, round}) {
        const float area = std::abs(areaOf(outline));
        for (int turn = 0; turn < 2; ++turn) { // either way round
            float sum = 0.0f;
            for (const auto& piece : convexPieces(outline)) {
                CHECK(piece.size() >= 3);
                CHECK(piece.size() <= 8);
                for (usize i = 0; i < piece.size(); ++i) {
                    const math::vec2 a = piece[i], b = piece[(i + 1) % piece.size()], c = piece[(i + 2) % piece.size()];
                    CHECK((b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x) >= -1e-5f);
                }
                sum += areaOf(piece);
            }
            CHECK(sum == doctest::Approx(area).epsilon(0.001));
            std::reverse(outline.begin(), outline.end());
        }
    }
    // Repeated corners and ones along an edge don't matter.
    const std::vector<math::vec2> extra{{0, 0}, {0, 0}, {0.5f, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0.25f}};
    REQUIRE(convexPieces(extra).size() == 1);
    CHECK(convexPieces(extra)[0].size() == 4);
    // Nothing usable.
    const std::vector<math::vec2> bow{{0, 0}, {1, 1}, {1, 0}, {0, 1}}, flat{{0, 0}, {1, 0}, {2, 0}}, two{{0, 0}, {1, 0}},
        broken{{0, 0}, {1, 0}, {std::nanf(""), 1}};
    for (const auto& bad : {bow, flat, two, broken, std::vector<math::vec2>{}}) CHECK(convexPieces(bad).empty());
}

TEST_CASE("a concave polygon collides with its real shape, and tells once (D-212)") {
    World2D world({0.0f, -20.0f});
    const BodyId cup = world.createBody({.type = BodyType::Static});
    const std::vector<math::vec2> u{{-2, 0}, {2, 0}, {2, 3}, {1, 3}, {1, 1}, {-1, 1}, {-1, 3}, {-2, 3}};
    REQUIRE(world.addPolygon(cup, u, {}));
    const BodyId ball = world.createBody({.type = BodyType::Dynamic, .position = {0.0f, 4.0f}});
    world.addCircle(ball, 0.4f, {}, {});
    usize begins = 0, ends = 0;
    for (int i = 0; i < 180; ++i) {
        world.step(World2D::kFixedStep);
        for (const ContactEvent& e : world.contactEvents()) (e.begin ? begins : ends) += 1;
    }
    CHECK(world.position(ball).y == doctest::Approx(1.4f).epsilon(0.02)); // in the cup, not on a lid across it
    CHECK(begins == 1);
    CHECK(ends == 0);

    // A trigger in several pieces: crossing from one to the next is one visit.
    World2D still({0.0f, 0.0f});
    const BodyId zone = still.createBody({.type = BodyType::Static});
    REQUIRE(still.addPolygon(zone, std::vector<math::vec2>{{0, 0}, {6, 0}, {6, 4}, {4, 4}, {4, 2}, {0, 2}}, {.sensor = true}));
    const BodyId visitor = still.createBody({.type = BodyType::Dynamic, .position = {-2.0f, 1.0f}});
    still.addCircle(visitor, 0.2f, {}, {});
    still.setVelocity(visitor, {10.0f, 0.0f});
    usize in = 0, out = 0;
    for (int i = 0; i < 90; ++i) {
        still.step(World2D::kFixedStep);
        for (const SensorEvent& e : still.sensorEvents()) (e.begin ? in : out) += 1;
    }
    CHECK(still.position(visitor).x > 7.0f);
    CHECK(in == 1);
    CHECK(out == 1);
    CHECK_FALSE(still.addPolygon(zone, std::vector<math::vec2>{{0, 0}, {1, 1}, {1, 0}, {0, 1}}, {}));
}
