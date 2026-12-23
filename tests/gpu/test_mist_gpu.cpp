// Light in the fog (TODO 5.8, D-359), on every backend: where it is, what stops it, and that the fog is otherwise as it was.
#include "Room.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace ayana;
using math::vec3;
using test::Picture;
using test::Room;

namespace {

math::vec2 seen(const render::Camera& c, vec3 p, float aspect = 1.0f) {
    const math::vec4 h = c.projection(aspect) * c.view() * math::vec4(p, 1.0f);
    return {h.x / h.w * 0.5f + 0.5f, 0.5f - h.y / h.w * 0.5f};
}
float at(const Picture& p, const Room& r, vec3 place) {
    const math::vec2 v = seen(r.camera, place);
    return p.at(v.x, v.y).x;
}

// Fog only shows before something, as there's no sky: a black wall far behind.
void backdrop(Room& r) { r.box({0, 0, -14}, {80, 80, 0.1f}); }

// Black fog, and a white spot light from above onto the middle.
void beam(Room& r) {
    backdrop(r);
    r.world.environment.fogDensity = 0.05f;
    r.world.environment.fogColor = {0, 0, 0};
    r.world.environment.fogLight = 4.0f;
    r.world.environment.fogLightRange = 30.0f;
    r.world.lights.push_back({.position = {0, 5, 0}, .range = 12.0f, .color = {60, 60, 60}, .direction = {0, -1, 0}, .cosOuter = std::cos(0.35f), .cosInner = std::cos(0.2f), .shadows = true, .id = 1});
    r.camera.position = {0, 1, 10};
    r.camera.lookAt({0, 1, 0});
}

} // namespace

TEST_CASE("mist: a lamp's beam shows in the fog, and stops at what's in it") {
    for (const bool flat : {false, true}) {
        CAPTURE(flat);
        Room r;
        REQUIRE(r.ok);
        beam(r);
        if (flat) r.camera.orthoHeight = 10.0f;
        const Picture open = r.run(30);
        CHECK(at(open, r, {0, 3, 0}) > 60);
        CHECK(at(open, r, {0, 0, 0}) > 15);
        CHECK(at(open, r, {0, 3, 0}) > at(open, r, {0, 0, 0}));
        CHECK(at(open, r, {3, 3, 0}) < 5); // beside it
        CHECK(at(open, r, {-3, 3, 0}) < 5);
        r.box({0, 2, 0}, {3, 0.2f, 3});
        const Picture stopped = r.run(30);
        CHECK(at(stopped, r, {0, 3, 0}) > 60);
        CHECK(at(stopped, r, {0, 0, 0}) < 5);
        r.world.draws.pop_back();
        r.world.lights[0].inFog = 0.0f;
        CHECK(at(r.run(60), r, {0, 3, 0}) < 5);
        r.world.lights[0].inFog = 1.0f;
        r.world.environment.fogLight = 0.0f;
        CHECK(at(r.run(3), r, {0, 3, 0}) < 5);
    }
}

TEST_CASE("mist: the sun comes in through a hole in the roof") {
    Room r;
    REQUIRE(r.ok);
    r.world.environment.fogDensity = 0.05f;
    r.world.environment.fogColor = {0, 0, 0};
    r.world.environment.fogLight = 6.0f;
    r.world.environment.fogLightRange = 30.0f;
    r.world.sun = {.direction = {0, -1, 0}, .color = {1, 1, 1}, .intensity = 4.0f, .shadows = true, .shadowDistance = 40.0f};
    backdrop(r);
    r.box({-6, 4, 0}, {10, 0.3f, 60}); // a roof, with a gap from -1 to 1
    r.box({6, 4, 0}, {10, 0.3f, 60});
    r.box({0, 4, 15.5f}, {2, 0.3f, 29}); // and only a hole of it left, 2 wide and long
    r.box({0, 4, -15.5f}, {2, 0.3f, 29});
    r.camera.position = {0, 0, 8};
    r.camera.lookAt({0, 0, 0});
    const Picture p = r.run(30);
    CHECK(at(p, r, {0, 0, 0}) > 60);
    CHECK(at(p, r, {-2.5f, 0, 0}) < at(p, r, {0, 0, 0}) * 0.25f);
    CHECK(at(p, r, {2.5f, 0, 0}) < at(p, r, {0, 0, 0}) * 0.25f);
}

TEST_CASE("mist: without lights the fog is as the plain one, near and past the range, before walls and the sky") {
    Room r;
    REQUIRE(r.ok);
    r.world.drawSky = true;
    render::Environment& e = r.world.environment;
    e.skyTop = e.skyHorizon = e.skyGround = {0.02f, 0.02f, 0.02f};
    e.fogColor = {0.5f, 0.3f, 0.2f};
    e.fogLightRange = 25.0f;
    r.box({0, -1, -40}, {200, 0.2f, 100});
    r.box({-3, 1, -4}, {2, 4, 1});
    r.box({3, 1, -14}, {3, 6, 1});
    r.box({0, 5, -60}, {12, 14, 1});
    r.camera.position = {0, 1, 4};
    r.camera.lookAt({0, 1, -10});
    for (const float falloff : {0.0f, 0.2f})
        for (const float start : {0.0f, 6.0f}) {
            CAPTURE(falloff);
            CAPTURE(start);
            e.fogDensity = 0.03f;
            e.fogFalloff = falloff;
            e.fogStart = start;
            e.fogLight = 0.0f;
            const Picture plain = r.run(2);
            e.fogLight = 1.0f;
            const Picture lit = r.run(60);
            float worst = 0.0f;
            for (float y = 0.4f; y < 0.98f; y += 0.04f) // above the ground and the walls is the sky, which takes less of the plain fog
                for (float x = y < 0.52f ? 0.46f : 0.02f; x < (y < 0.52f ? 0.55f : 0.98f); x += 0.04f) worst = std::max(worst, std::abs(plain.at(x, y).x - lit.at(x, y).x));
            CHECK(worst <= 9.0f); // of 255: boxes are coarser than a pixel at a wall's edge
        }
}

TEST_CASE("mist: it stays where it is when the camera moves, and what goes out is gone") {
    Room r;
    REQUIRE(r.ok);
    beam(r);
    r.run(40);
    r.camera.position = {3, 1.5f, 9};
    r.camera.lookAt({0, 1, 0});
    const Picture moved = r.run(3); // mostly from the frames before
    Room fresh;
    beam(fresh);
    fresh.camera = r.camera;
    const Picture right = fresh.run(40);
    CHECK(at(right, r, {0, 3, 0}) > 60);
    for (const vec3 p : {vec3{0, 3, 0}, {0, 1.5f, 0}, {0, 0, 0}, {2.5f, 2, 0}, {-2.5f, 2, 0}}) CHECK(std::abs(at(moved, r, p) - at(right, r, p)) < 14);
    r.world.lights.clear();
    CHECK(at(r.run(50), r, {0, 3, 0}) < 5);
}

TEST_CASE("mist: patches leave gaps") {
    Room r;
    REQUIRE(r.ok);
    r.world.environment.fogDensity = 0.15f;
    r.world.environment.fogColor = {1, 1, 1};
    r.world.environment.fogLight = 1.0f;
    r.world.environment.fogLightRange = 12.0f;
    r.world.environment.fogPatchSize = 6.0f;
    r.box({0, 0, -8}, {40, 40, 0.1f});
    r.camera.position = {0, 0, 0};
    r.camera.lookAt({0, 0, -1});
    const auto spread = [&] {
        const Picture p = r.run(40);
        float low = 255, high = 0, sum = 0, n = 0;
        for (float y = 0.05f; y < 1; y += 0.05f)
            for (float x = 0.05f; x < 1; x += 0.05f, ++n) low = std::min(low, p.at(x, y).x), high = std::max(high, p.at(x, y).x), sum += p.at(x, y).x;
        return vec3{low, high, sum / n};
    };
    const vec3 even = spread();
    r.world.environment.fogPatches = 1.0f;
    const vec3 patchy = spread();
    CHECK(even.y - even.x < 25);
    CHECK(patchy.y - patchy.x > 60);
    CHECK(std::abs(patchy.z - even.z) < 45);
}

TEST_CASE("mist: cost" * doctest::skip()) {
    Room r;
    REQUIRE(r.ok);
    beam(r);
    r.world.environment.fogLight = 0.0f;
    r.box({0, -1, 0}, {60, 0.2f, 60}).material.baseColor = {0.5f, 0.5f, 0.5f};
    for (int i = 0; i < 40; ++i) r.box({static_cast<float>(i % 8) * 2.0f - 7.0f, 0, -static_cast<float>(i / 8) * 2.0f}, {0.8f, 2, 0.8f}).material.baseColor = {0.5f, 0.5f, 0.6f};
    r.world.sun = {.direction = {-0.3f, -1, -0.2f}, .intensity = 3.0f, .shadows = true};
    for (int i = 0; i < 15; ++i) r.world.lights.push_back({.position = {static_cast<float>(i % 5) * 3.0f - 6.0f, 2, -static_cast<float>(i / 5) * 3.0f}, .range = 5.0f, .color = {4, 3, 2}, .shadows = true, .id = static_cast<u64>(i) + 2});
    const auto took = [&](const char* what) {
        double ms = 0.0;
        r.run(60, 1920, 1080, &ms);
        std::printf("%s: %.2f ms:%s\n", what, ms, r.parts.c_str());
    };
    took("plain fog");
    r.world.environment.fogLight = 2.0f;
    took("the sun and 16 lamps in it, with shadows");
    r.world.environment.fogPatches = 0.7f;
    took("and patches");
}
