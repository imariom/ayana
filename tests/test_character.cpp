// The 2D character controller (TODO 1.5, D-215), on the physics world alone.
#include <ayana/physics/Character.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

using namespace ayana;
using namespace ayana::physics;
using math::vec2;

namespace {

constexpr float kDt = World2D::kFixedStep;
constexpr float kHalfHeight = 0.7f;

struct Stage {
    World2D world{{0.0f, -20.0f}};
    CharacterDef def;
    CharacterState state;

    explicit Stage(RoundShape shape = roundCapsule({0, -0.4f}, {0, 0.4f}, 0.3f)) { def.shape = shape; }

    BodyId box(vec2 center, vec2 half, float degrees = 0.0f, ShapeDef shape = {}, BodyType type = BodyType::Static) {
        const BodyId b = world.createBody({.type = type, .position = center, .angle = degrees * 3.14159265f / 180.0f});
        world.addBox(b, half, {}, 0.0f, shape);
        return b;
    }
    void floor() { box({0, -0.5f}, {200, 0.5f}); } // its top is y = 0
    void step(float speed) {
        state.velocity.x = speed;
        moveCharacter(world, def, state, kDt);
        world.stepOnce();
    }
    void walk(float speed, int steps) {
        for (int i = 0; i < steps; ++i) step(speed);
    }
    float feet() const { return state.position.y - kHalfHeight; }
};

const std::vector<RoundShape> kShapes{roundCapsule({0, -0.4f}, {0, 0.4f}, 0.3f), roundBox({0.3f, kHalfHeight}, {}),
                                      roundCircle(kHalfHeight, {})};

} // namespace

TEST_CASE("character: falls, lands and stands still") {
    for (const RoundShape& shape : kShapes) {
        Stage s(shape);
        s.floor();
        s.state.position = {0, 3};
        s.step(0);
        CHECK_FALSE(s.state.onGround);
        s.walk(0, 90);
        CHECK(s.state.onGround);
        CHECK(s.state.velocity.y == 0.0f);
        CHECK(s.feet() == doctest::Approx(0.01f).epsilon(0.01));
        const vec2 rest = s.state.position;
        s.walk(0, 120);
        CHECK(std::abs(s.state.position.x - rest.x) < 1e-4f);
        CHECK(std::abs(s.state.position.y - rest.y) < 1e-3f);
    }
}

TEST_CASE("character: walks at its speed, jumps and comes down") {
    Stage s;
    s.floor();
    s.state.position = {0, kHalfHeight + 0.01f};
    s.walk(0, 2);
    s.walk(6, 60);
    CHECK(s.state.position.x == doctest::Approx(6.0f).epsilon(0.001));
    s.state.velocity.y = 10.0f;
    s.step(6);
    CHECK_FALSE(s.state.onGround);
    float top = 0.0f;
    for (int i = 0; i < 70; ++i) {
        s.step(6);
        top = std::max(top, s.feet());
    }
    CHECK(top == doctest::Approx(2.5f).epsilon(0.05)); // v^2 / 2g
    CHECK(s.state.onGround);
}

TEST_CASE("character: tile seams don't catch it, at any speed") {
    for (const RoundShape& shape : kShapes)
        for (const float speed : {2.0f, 9.0f, 30.0f, 120.0f}) {
            Stage s(shape);
            for (int x = -2; x < 260; ++x) s.box({static_cast<float>(x) + 0.5f, -0.5f}, {0.5f, 0.5f});
            s.state.position = {0, kHalfHeight + 0.01f};
            s.walk(0, 2);
            const float from = s.state.position.x;
            for (int i = 0; i < 120; ++i) {
                s.step(speed);
                CHECK(s.state.onGround);
                CHECK(s.state.velocity.x == speed);
                CHECK(std::abs(s.feet() - 0.01f) < 0.004f);
            }
            CHECK(s.state.position.x - from == doctest::Approx(speed * 2.0f).epsilon(0.001));
        }
}

TEST_CASE("character: a wall of tiles stops it, and it falls along it without catching") {
    for (const RoundShape& shape : kShapes) {
        Stage s(shape);
        s.floor();
        for (int y = 0; y < 30; ++y) s.box({5.5f, static_cast<float>(y) + 0.5f}, {0.5f, 0.5f});
        s.state.position = {4, 25};
        int onWall = 0;
        float last = s.state.position.y;
        for (int i = 0; i < 200 && !s.state.onGround; ++i) {
            s.step(60);
            CHECK(s.state.position.y < last);
            last = s.state.position.y;
            onWall += s.state.onWall == 1;
        }
        CHECK(s.state.onGround);
        CHECK(onWall > 60);
        CHECK(s.state.position.x < 5.0f);
    }
}

TEST_CASE("character: pressed against a corner or a steep slope in the air, it falls") {
    for (const RoundShape& shape : kShapes) {
        for (const float speed : {0.5f, 1.5f, 4.0f, 9.0f}) {
            for (const float side : {-1.0f, 1.0f}) {
                for (int i = 0; i <= 30; ++i) { // however it meets the corner: it slides down the side or gets on top
                    Stage s(shape);
                    s.floor();
                    s.box({side * 5, 0.6f}, {4, 0.6f});
                    s.state.position = {side * 0.65f, 0.75f + 0.02f * static_cast<float>(i) + kHalfHeight};
                    s.state.velocity.y = 0.5f;
                    s.walk(side * speed, 120);
                    CAPTURE(speed);
                    CAPTURE(i);
                    CHECK(s.state.onGround);
                }
            }
            Stage s(shape);
            s.floor();
            s.box({5, 0}, {6, 1}, 70.0f);
            s.state.position = {-1, 3};
            s.walk(speed, 240);
            CAPTURE(speed);
            CHECK(s.state.onGround);
            CHECK(s.feet() < 0.1f);
        }
    }
}

TEST_CASE("character: climbs a slope up to the maximum, stays on it going down, and doesn't slide") {
    for (const RoundShape& shape : kShapes)
        for (const float angle : {20.0f, 45.0f}) {
            Stage s(shape);
            s.floor();
            s.box({20, 0}, {20, 1}, angle); // a ramp
            s.state.position = {-12, kHalfHeight + 0.01f};
            s.walk(0, 2);
            s.walk(6, 480);
            CHECK(s.state.onGround);
            CHECK(s.feet() > 5.0f);
            const vec2 rest = s.state.position;
            s.walk(0, 120);
            CHECK(std::abs(s.state.position.x - rest.x) < 1e-3f);
            CHECK(std::abs(s.state.position.y - rest.y) < 1e-2f);
            for (int i = 0; i < 60; ++i) { // down again, in contact all the way
                s.step(-6);
                CHECK(s.state.onGround);
            }
        }
    for (const RoundShape& shape : kShapes) { // too steep
        Stage s(shape);
        s.floor();
        s.box({20, 0}, {20, 1}, 60.0f);
        s.state.position = {0, kHalfHeight + 0.01f};
        s.walk(0, 2);
        s.walk(6, 600);
        CHECK(s.feet() < 0.5f);
        // Put on it, it slides down.
        s.state = {};
        s.state.position = {20, 14};
        s.walk(0, 240);
        CHECK(s.feet() < 0.5f);
    }
}

TEST_CASE("character: steps up to its step height, and down them without falling") {
    for (const RoundShape& shape : kShapes) {
        for (const float speed : {1.0f, 6.0f}) {
            CAPTURE(shape.count);
            CAPTURE(speed);
            Stage s(shape);
            s.def.stepHeight = 0.3f;
            s.floor();
            for (int i = 0; i < 5; ++i) // stairs: 0.25 high, 1 deep
                s.box({static_cast<float>(i) + 7.0f, 0.0f}, {5.0f, 0.25f * static_cast<float>(i + 1)});
            s.state.position = {0, kHalfHeight + 0.01f};
            s.walk(0, 2);
            s.walk(speed, static_cast<int>(9.0f / speed * 60.0f));
            CHECK(s.state.onGround);
            CHECK(s.feet() == doctest::Approx(1.26f).epsilon(0.01));
            for (int i = 0; i < static_cast<int>(6.0f / speed * 60.0f); ++i) {
                s.step(-speed);
                CHECK(s.state.onGround);
            }
        }
        Stage s(shape); // higher than it can step
        s.def.stepHeight = 0.3f;
        s.floor();
        s.box({7, 0}, {3, 0.6f});
        s.state.position = {0, kHalfHeight + 0.01f};
        s.walk(0, 2);
        s.walk(6, 120);
        CHECK(s.feet() < 0.05f);
        CHECK(s.state.position.x < 4.0f);
    }
}

TEST_CASE("character: one-way platforms: up through, down onto, and through when asked") {
    for (const RoundShape& shape : kShapes) {
        Stage s(shape);
        s.floor();
        s.box({0, 2}, {3, 0.1f}, 0.0f, {.oneWay = true});
        s.state.position = {0, kHalfHeight + 0.01f};
        s.walk(0, 2);
        s.state.velocity.y = 11.0f; // rises 3
        s.step(0);
        CHECK_FALSE(s.state.onCeiling);
        s.walk(0, 90);
        CHECK(s.state.onGround);
        CHECK(s.feet() == doctest::Approx(2.11f).epsilon(0.01));
        s.walk(2, 30); // walks on it
        CHECK(s.state.onGround);
        CHECK(s.feet() == doctest::Approx(2.11f).epsilon(0.01));
        s.def.fallThrough = true;
        s.walk(0, 10);
        s.def.fallThrough = false;
        s.walk(0, 60);
        CHECK(s.feet() == doctest::Approx(0.01f).epsilon(0.01));
        // A jump that doesn't clear it comes back down through it.
        s.state.velocity.y = 9.0f; // feet to 2.0: half in the platform
        bool stood = false;
        for (int i = 0; i < 80; ++i) {
            s.step(0);
            stood |= s.state.onGround && s.feet() > 1.0f;
        }
        CHECK_FALSE(stood);
        CHECK(s.feet() == doctest::Approx(0.01f).epsilon(0.01));
    }
}

TEST_CASE("character: rides platforms sideways, up and down, and takes their speed along when it jumps") {
    for (const RoundShape& shape : kShapes)
        for (const vec2 speed : {vec2{3, 0}, vec2{-3, 0}, vec2{0, 2}, vec2{0, -2}, vec2{2, 1}}) {
            Stage s(shape);
            const BodyId platform = s.box({0, 5}, {2, 0.25f}, 0.0f, {}, BodyType::Kinematic);
            s.state.position = {0, 5.25f + kHalfHeight + 0.01f};
            s.walk(0, 2);
            REQUIRE(s.state.onGround);
            s.world.setVelocity(platform, speed);
            const vec2 offset = s.state.position - s.world.position(platform);
            for (int i = 0; i < 90; ++i) {
                s.step(0);
                CHECK(s.state.onGround);
                const vec2 now = s.state.position - s.world.position(platform);
                CHECK(std::abs(now.x - offset.x) < 0.01f);
                CHECK(std::abs(now.y - offset.y) < 0.01f);
            }
            s.state.velocity.y = 5.0f;
            s.step(0);
            CHECK_FALSE(s.state.onGround);
            CHECK(s.state.velocity.x == doctest::Approx(speed.x).epsilon(0.01));
            CHECK(s.state.velocity.y > 4.0f + speed.y);
        }
}

TEST_CASE("character: a platform moving into it pushes it along, and a wall keeps it from being carried through") {
    for (const RoundShape& shape : kShapes) {
        Stage s(shape);
        s.floor();
        const BodyId pusher = s.box({-3, 0.5f}, {1, 0.45f}, 0.0f, {}, BodyType::Kinematic);
        s.world.setVelocity(pusher, {4, 0});
        s.def.stepHeight = 0.1f;
        s.state.position = {0, kHalfHeight + 0.01f};
        s.walk(0, 120);
        CHECK(s.state.position.x - s.world.position(pusher).x > 1.1f);
        CHECK(s.state.onGround);

        Stage r(shape);
        const BodyId platform = r.box({0, 0}, {3, 0.25f}, 0.0f, {}, BodyType::Kinematic);
        r.box({4, 2}, {0.5f, 1.5f});
        r.state.position = {0, 0.25f + kHalfHeight + 0.01f};
        r.walk(0, 2);
        r.world.setVelocity(platform, {2, 0});
        r.walk(0, 150);
        CHECK(r.state.position.x < 3.5f);
        CHECK(r.state.onGround);
    }
}

TEST_CASE("character: a ceiling stops a jump; low tunnels stop it, not trap it") {
    Stage s;
    s.floor();
    s.box({0, 2.5f}, {3, 0.5f}); // its underside is y = 2
    s.state.position = {0, kHalfHeight + 0.01f};
    s.walk(0, 2);
    s.state.velocity.y = 12.0f;
    bool hit = false;
    for (int i = 0; i < 60; ++i) {
        s.step(0);
        hit |= s.state.onCeiling;
        CHECK(s.state.position.y + kHalfHeight < 2.0f);
    }
    CHECK(hit);
    CHECK(s.state.onGround);
    s.box({8, 1.6f}, {2, 0.4f}); // 1.2 high inside: it's 1.4
    s.walk(6, 120);
    CHECK(s.state.position.x < 6.0f);
    s.walk(-6, 30);
    CHECK(s.state.position.x < 3.5f);
}

TEST_CASE("character: pushes crates up to its force") {
    Stage s;
    s.floor();
    const BodyId crate = s.box({2, 0.51f}, {0.5f, 0.5f}, 0.0f, {.density = 1.0f, .friction = 0.3f}, BodyType::Dynamic);
    s.state.position = {0, kHalfHeight + 0.01f};
    s.def.pushForce = 40.0f;
    s.walk(0, 5);
    s.walk(3, 120);
    CHECK(s.world.position(crate).x > 4.0f);
    CHECK(s.state.position.x < s.world.position(crate).x - 0.75f);
    s.def.pushForce = 0.0f;
    const float at = s.world.position(crate).x;
    s.walk(0, 60);
    s.walk(3, 120);
    CHECK(s.world.position(crate).x < at + 1.0f);
}

TEST_CASE("character: without gravity it slides along walls in every direction") {
    for (const RoundShape& shape : kShapes) {
        Stage s(shape);
        s.def.gravityScale = 0.0f;
        s.box({0, -2}, {20, 0.5f});
        s.box({5, 0}, {0.5f, 20});
        s.state.position = {0, 0};
        for (int i = 0; i < 180; ++i) {
            s.state.velocity = {3, -3};
            moveCharacter(s.world, s.def, s.state, kDt);
        }
        CHECK_FALSE(s.state.onGround);
        CHECK(s.state.position.x > 3.7f); // in the corner, not through it
        CHECK(s.state.position.x < 4.5f);
        CHECK(s.state.position.y > -1.5f);
        CHECK(s.state.position.y < -0.7f);
    }
}

TEST_CASE("character: values that aren't numbers do nothing") {
    Stage s;
    s.floor();
    s.state.position = {0, 2};
    s.state.velocity = {std::nanf(""), 1};
    moveCharacter(s.world, s.def, s.state, kDt);
    CHECK(std::isfinite(s.state.position.x));
    s.def.shape = {};
    moveCharacter(s.world, s.def, s.state, kDt);
    CHECK(std::isfinite(s.state.position.y));
}

TEST_CASE("character: wherever it goes, it never ends up inside anything") {
    std::mt19937 random(7);
    const auto between = [&](float lo, float hi) { return lo + (hi - lo) * static_cast<float>(random() % 10001) / 10000.0f; };
    for (int round = 0; round < 60; ++round) {
        CAPTURE(round);
        Stage s(kShapes[static_cast<usize>(round) % kShapes.size()]);
        for (int x = -12; x <= 12; ++x) // a room of tiles, with more of them, ramps and turned boxes inside
            for (int y = 0; y <= 14; ++y) {
                const bool edge = x == -12 || x == 12 || y == 0 || y == 14;
                const bool clear = std::abs(x) <= 2 && y >= 5 && y <= 9; // where it starts
                if (edge || (!clear && random() % 100 < 14)) s.box({static_cast<float>(x), static_cast<float>(y)}, {0.5f, 0.5f});
            }
        for (int i = 0; i < 6; ++i) {
            const vec2 at{between(-10, 10), between(1, 4)};
            s.box(at, {between(0.3f, 2.0f), between(0.1f, 0.5f)}, between(-80, 80));
        }
        s.state.position = {0, 7};
        s.def.gravityScale = round % 4 == 3 ? 0.0f : 1.0f;
        s.def.stepHeight = between(0.0f, 0.6f);
        float speed = 0.0f;
        for (int i = 0; i < 600; ++i) {
            if (i % 20 == 0) speed = between(-25, 25);
            if (s.def.gravityScale == 0.0f) s.state.velocity.y = between(-25, 25);
            else if (s.state.onGround && random() % 15 == 0) s.state.velocity.y = between(4, 25);
            s.step(speed);
            for (const Separation& inside : s.world.separations(s.state.position, s.def.shape, -0.006f, s.def.filter)) {
                CAPTURE(i);
                CHECK(inside.distance > -0.006f);
            }
            REQUIRE(std::abs(s.state.position.x) < 12.0f);
            REQUIRE(s.state.position.y > 0.0f);
            REQUIRE(s.state.position.y < 14.0f);
        }
    }
}
