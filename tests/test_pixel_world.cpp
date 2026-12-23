// Simulated pixel worlds (TODO 4.23, D-298): sand falls and piles, water spreads, fire burns wood into smoke, painting
// changes cells, and a world left alone goes to sleep. No GPU.
#include <ayana/scene/PixelWorld.h>
#include <doctest/doctest.h>

#include <chrono>

using namespace ayana;
using scene::PixelMaterial;

namespace {
scene::PixelWorld empty(u32 size) {
    scene::PixelWorld w;
    w.width = w.height = size;
    w.cellSize = 1.0f; // a cell a unit: points are cells
    w.terrain = scene::PixelTerrain::Empty;
    scene::preparePixelWorld(w);
    return w;
}
PixelMaterial at(const scene::PixelWorld& w, u32 x, u32 y) { return static_cast<PixelMaterial>(w.cells[usize{y} * w.width + x]); }
u32 count(const scene::PixelWorld& w, PixelMaterial m) {
    u32 n = 0;
    for (const u8 c : w.cells) n += c == static_cast<u8>(m) ? 1 : 0;
    return n;
}
const math::mat4 kAtOrigin = math::mat4::identity();
} // namespace

TEST_CASE("pixel world: sand falls and piles, keeping every grain") {
    scene::PixelWorld w = empty(128);
    const u32 painted = scene::paintPixels(w, kAtOrigin, {64.5f, 100.5f}, 6.0f, PixelMaterial::Sand);
    REQUIRE(painted > 80);
    for (int i = 0; i < 400; ++i) scene::stepPixelWorld(w);
    CHECK(count(w, PixelMaterial::Sand) == painted); // none lost or made
    CHECK(at(w, 64, 0) == PixelMaterial::Sand);       // on the floor
    CHECK(at(w, 64, 100) == PixelMaterial::Empty);    // where it was is empty
    // A pile: wider than it's high, highest in the middle.
    u32 top = 0, left = 128, right = 0;
    for (u32 y = 0; y < 128; ++y)
        for (u32 x = 0; x < 128; ++x)
            if (at(w, x, y) == PixelMaterial::Sand) top = std::max(top, y), left = std::min(left, x), right = std::max(right, x);
    CHECK(right - left > top);
}

TEST_CASE("pixel world: water spreads flat") {
    scene::PixelWorld w = empty(128);
    const u32 painted = scene::paintPixels(w, kAtOrigin, {64.5f, 60.5f}, 8.0f, PixelMaterial::Water);
    for (int i = 0; i < 1500; ++i) scene::stepPixelWorld(w);
    CHECK(count(w, PixelMaterial::Water) == painted);
    u32 top = 0;
    for (u32 y = 0; y < 128; ++y)
        for (u32 x = 0; x < 128; ++x)
            if (at(w, x, y) == PixelMaterial::Water) top = std::max(top, y);
    CHECK(top <= 2); // about 200 cells over 128 across: a layer two deep at most
}

TEST_CASE("pixel world: fire burns wood down to smoke and goes out; water puts it out") {
    scene::PixelWorld w = empty(128);
    w.fireSpread = 0.2f;
    scene::paintPixels(w, kAtOrigin, {64.5f, 20.5f}, 10.0f, PixelMaterial::Wood);
    const u32 wood = count(w, PixelMaterial::Wood);
    scene::paintPixels(w, kAtOrigin, {64.5f, 31.5f}, 1.0f, PixelMaterial::Fire); // lit on top
    for (int i = 0; i < 120; ++i) scene::stepPixelWorld(w);
    CHECK(count(w, PixelMaterial::Wood) < wood); // it caught
    CHECK(count(w, PixelMaterial::Fire) + count(w, PixelMaterial::Smoke) > 0);
    for (int i = 0; i < 3000; ++i) scene::stepPixelWorld(w);
    CHECK(count(w, PixelMaterial::Wood) < wood / 4); // burnt nearly all away
    CHECK(count(w, PixelMaterial::Fire) == 0);       // and out

    scene::PixelWorld wet = empty(64);
    scene::paintPixels(wet, kAtOrigin, {32.5f, 2.5f}, 3.0f, PixelMaterial::Fire);
    scene::paintPixels(wet, kAtOrigin, {32.5f, 12.5f}, 5.0f, PixelMaterial::Water);
    for (int i = 0; i < 60; ++i) scene::stepPixelWorld(wet);
    CHECK(count(wet, PixelMaterial::Fire) == 0);
}

TEST_CASE("pixel world: made from its terrain, the same each time; at rest it sleeps") {
    scene::PixelWorld a, b;
    a.width = b.width = 512;
    a.height = b.height = 256;
    scene::preparePixelWorld(a);
    scene::preparePixelWorld(b);
    CHECK(a.cells == b.cells);
    CHECK(count(a, PixelMaterial::Stone) > 512 * 30);
    CHECK(count(a, PixelMaterial::Water) > 100);
    CHECK(count(a, PixelMaterial::Wood) > 100);
    for (int i = 0; i < 600; ++i) scene::stepPixelWorld(a);
    usize awake = 0;
    for (const u8 c : a.awake) awake += c;
    CHECK(awake < a.awake.size() / 4); // settled: most chunks asleep
}

TEST_CASE("pixel world: a step of 1024 x 1024 with sand pouring" * doctest::skip()) {
    // Timing means something in Release only: run with -tc="*1024 x 1024*" --no-skip.
    scene::PixelWorld w;
    scene::preparePixelWorld(w);
    for (int i = 0; i < 30; ++i) scene::stepPixelWorld(w);
    double worst = 0.0, sum = 0.0;
    for (int i = 0; i < 120; ++i) {
        for (int k = 0; k < 8; ++k) scene::paintPixels(w, kAtOrigin, {(100.0f + 100.0f * static_cast<float>(k)) * w.cellSize, 1000.0f * w.cellSize}, 4.0f * w.cellSize, PixelMaterial::Sand);
        const auto t0 = std::chrono::steady_clock::now();
        scene::stepPixelWorld(w);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        sum += ms;
        worst = std::max(worst, ms);
    }
    MESSAGE("a step: " << sum / 120.0 << " ms on average, " << worst << " ms at worst");
    CHECK(sum / 120.0 < 8.0);
}

#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>

namespace {
scene::EntityId box(scene::Scene& s, math::vec2 at) {
    const scene::EntityId e = s.create("Box");
    s.transform(e).position = {at.x, at.y, 0.0f};
    s.set(e, scene::Collider2D{});
    s.set<scene::RigidBody2D>(e);
    return e;
}
void play(scene::Scene& s, scene::PhysicsSystem2D& p, int frames) {
    for (int i = 0; i < frames; ++i) {
        s.update(1.0f / 60.0f); // the world steps
        p.syncActive(s);
        p.step(s, 1.0f / 60.0f); // and physics
    }
}
} // namespace

TEST_CASE("pixel world: bodies stand on its solid cells, and break them when they hit hard enough") {
    scene::Scene s;
    const scene::EntityId ground = s.create("World");
    scene::PixelWorld pw;
    pw.width = pw.height = 128;
    pw.cellSize = 0.1f; // 12.8 units across
    pw.terrain = scene::PixelTerrain::Empty;
    pw.breakSpeed = 8.0f;
    s.set(ground, pw);
    scene::PixelWorld& w = *s.get<scene::PixelWorld>(ground);
    scene::preparePixelWorld(w);
    for (float x = 0.0f; x <= 12.8f; x += 0.4f) scene::paintPixels(w, math::mat4::identity(), {x, 1.0f}, 1.0f, PixelMaterial::Stone); // a floor up to 2
    const u32 stone = count(w, PixelMaterial::Stone);

    const scene::EntityId gentle = box(s, {3.0f, 2.8f});
    scene::PhysicsSystem2D physics;
    physics.start(s, {0.0f, -20.0f});
    play(s, physics, 90);
    const float y = s.worldMatrix(gentle).cols[3].y;
    CAPTURE(y);
    CHECK(y > 2.2f); // on the floor, not through it
    CHECK(y < 2.9f);
    CHECK(count(w, PixelMaterial::Stone) == stone); // set down gently: nothing broke

    const scene::EntityId fast = box(s, {9.0f, 12.0f}); // 10 units up: some 20 units a second when it lands
    play(s, physics, 90);
    CHECK(count(w, PixelMaterial::Stone) < stone);    // it broke some
    CHECK(count(w, PixelMaterial::Sand) > 0);        // into sand
    CHECK(s.worldMatrix(fast).cols[3].y < 3.0f);      // and came down where it hit
}
