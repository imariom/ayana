// Camera Follow 2D (TODO 1.8, D-218).
#include <ayana/render/Camera2D.h>
#include <ayana/scene/CameraFollow.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <set>

using namespace ayana;
using namespace ayana::scene;

namespace {

constexpr math::vec2 kScreen{1280.0f, 720.0f}; // the view is 20 x 11.25 units (64 pixels a unit)

struct Follow {
    Scene s;
    EntityId camera = s.create("Camera"), player = s.create("Player");
    Follow() {
        CameraComponent c;
        c.mode = CameraComponent::Mode::Orthographic2D;
        c.viewHeight = 11.25f;
        c.pixelPerfect = false;
        s.set(camera, c);
        CameraFollow2D f;
        f.target = player;
        f.smoothing = {};
        s.set(camera, f);
    }
    CameraFollow2D& follow() { return *s.get<CameraFollow2D>(camera); }
    math::vec3& target() { return s.transform(player).position; }
    math::vec3 at() { return s.transform(camera).position; }
    void run(float seconds, float dt = 1.0f / 60.0f) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds / dt)); ++i) updateCameraFollow(s, dt, kScreen, 1.0f);
    }
};

} // namespace

TEST_CASE("camera follow: goes straight to its target at first, then after it, at the same pace at any frame rate") {
    float after[2];
    for (const int i : {0, 1}) {
        Follow t;
        t.follow().smoothing = {0.2f, 0.4f};
        t.follow().offset = {0.0f, 1.5f};
        t.s.transform(t.camera).position.z = -3.0f;
        t.target() = {5.0f, 2.0f, 0.0f};
        t.run(1.0f / 60.0f);
        CHECK(t.at().x == doctest::Approx(5.0f));
        CHECK(t.at().y == doctest::Approx(3.5f));
        CHECK(t.at().z == -3.0f);
        t.target() = {15.0f, 2.0f, 0.0f};
        t.run(0.2f, i ? 1.0f / 30.0f : 1.0f / 240.0f);
        after[i] = t.at().x;
        CHECK(t.at().x == doctest::Approx(5.0f + 10.0f * (1.0f - std::exp(-1.0f))).epsilon(0.001));
        t.run(5.0f);
        CHECK(t.at().x == doctest::Approx(15.0f));
    }
    CHECK(after[0] == doctest::Approx(after[1]).epsilon(0.001));
}

TEST_CASE("camera follow: the dead zone, the bounds, and a level smaller than the view") {
    Follow t;
    t.follow().deadZone = {4.0f, 2.0f};
    t.run(0.1f);
    t.target() = {1.9f, -0.9f, 0.0f};
    t.run(0.1f);
    CHECK(t.at().x == 0.0f);
    CHECK(t.at().y == 0.0f);
    t.target() = {3.0f, -0.9f, 0.0f};
    t.run(0.1f);
    CHECK(t.at().x == doctest::Approx(1.0f)); // the target is at its edge
    CHECK(t.at().y == 0.0f);

    t.follow().deadZone = {};
    t.follow().useBounds = true;
    t.follow().boundsMin = {-30.0f, -3.0f};
    t.follow().boundsMax = {50.0f, 4.0f}; // lower than the view
    t.target() = {100.0f, 20.0f, 0.0f};
    t.run(0.1f);
    CHECK(t.at().x == doctest::Approx(40.0f)); // half of 20 from the edge
    CHECK(t.at().y == doctest::Approx(0.5f));
    t.target() = {-100.0f, 0.0f, 0.0f};
    t.run(0.1f);
    CHECK(t.at().x == doctest::Approx(-20.0f));
}

TEST_CASE("camera follow: moved by a script it goes on from there; under a parent, without a camera, off") {
    Follow t;
    t.follow().smoothing = {10.0f, 10.0f};
    t.run(0.1f);
    t.s.transform(t.camera).position = {50.0f, 0.0f, 0.0f};
    t.run(1.0f / 60.0f);
    CHECK(t.at().x > 49.0f);

    Follow under;
    const EntityId rig = under.s.create("Rig");
    under.s.transform(rig).position = {10.0f, 10.0f, 0.0f};
    under.s.transform(rig).scale = {2.0f, 2.0f, 1.0f};
    under.s.setParent(under.camera, rig);
    under.target() = {4.0f, 6.0f, 0.0f};
    under.run(0.1f);
    CHECK(under.s.worldMatrix(under.camera).cols[3].x == doctest::Approx(4.0f));
    CHECK(under.s.worldMatrix(under.camera).cols[3].y == doctest::Approx(6.0f));

    Follow off;
    off.target() = {5.0f, 0.0f, 0.0f};
    off.follow().enabled = false;
    off.run(0.1f);
    CHECK(off.at().x == 0.0f);
    off.follow().enabled = true;
    off.s.remove<CameraComponent>(off.camera); // a warning, no move
    off.run(0.1f);
    CHECK(off.at().x == 0.0f);
    off.s.destroy(off.player); // nor with the target gone
    off.run(0.1f);
}

TEST_CASE("camera follow: pixel-perfect, the target doesn't shiver and the world doesn't go back") {
    for (const float smoothing : {0.0f, 0.1f, 0.35f})
        for (const float speed : {0.7f, 3.0f, 6.1f, 13.37f}) {
            CAPTURE(smoothing);
            CAPTURE(speed);
            Follow t;
            t.s.get<CameraComponent>(t.camera)->pixelPerfect = true;
            t.follow().smoothing = {smoothing, smoothing};
            t.follow().offset = {1.27f, 0.0f};
            std::set<long> places;
            long last = 0, steps = 0;
            for (int i = 0; i < 600; ++i) {
                t.target().x += speed / 60.0f;
                t.run(1.0f / 60.0f);
                render::Camera2D cam;
                REQUIRE(t.s.mainCamera2D(cam, kScreen.y));
                const float scale = cam.screenPixelsPerUnit(1.0f);
                const long view = std::lround(cam.renderPosition(1.0f).x * scale);
                if (i > 300) { // it has settled at its distance behind
                    places.insert(std::lround(t.target().x * scale - static_cast<float>(view)));
                    CHECK(view >= last);
                    ++steps;
                }
                last = view;
            }
            CHECK(steps > 200);
            CHECK(places.size() == 1);
        }
}

TEST_CASE("camera follow: in a game, after scripts and physics have moved the target, on the same frame") {
    Follow t;
    t.s.set<RigidBody2D>(t.player);
    t.s.get<RigidBody2D>(t.player)->gravityScale = 0.0f;
    t.s.set<Collider2D>(t.player);
    PhysicsSystem2D physics;
    physics.start(t.s);
    scripting::ScriptSystem lua;
    lua.init(t.s, &physics, nullptr, {});
    lua.setScreen(kScreen, 1.0f, {});
    lua.execute("scene.find('Player').velocity = vec(6, 0, 0)");
    for (int i = 0; i < 60; ++i) {
        lua.runFrame(1.0f / 60.0f, physics);
        CHECK(t.at().x == doctest::Approx(t.target().x));
    }
    CHECK(t.at().x > 5.0f);
    CHECK(lua.execute("scene.find('Camera').CameraFollow2D.smoothing = vec(1, 1, 0)").ok);
    CHECK(t.follow().smoothing.x == 1.0f);
}
