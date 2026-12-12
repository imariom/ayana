// Physics as games use it: PhysicsSystem2D on a scene, and the script API (polish phase 4, D-129).
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <string>

using namespace ayana;
using namespace ayana::scene;

namespace {
EntityId boxAt(Scene& s, const char* name, math::vec2 pos, math::vec2 size, i32 layer = 0) {
    const EntityId e = s.create(name);
    s.transform(e).position = {pos.x, pos.y, 0.0f};
    Collider2D c;
    c.size = size;
    s.set(e, c);
    s.info(e).layer = layer;
    return e;
}
} // namespace

TEST_CASE("a ground check doesn't count triggers or the player itself (F1, F2)") {
    Scene s;
    const EntityId player = boxAt(s, "Player", {0.0f, 0.5f}, {1.0f, 1.0f});
    s.set<RigidBody2D>(player);
    const EntityId coin = boxAt(s, "Coin", {0.0f, 0.5f}, {1.0f, 1.0f});
    s.get<Collider2D>(coin)->sensor = true;
    const EntityId ground = boxAt(s, "Ground", {0.0f, -2.0f}, {10.0f, 1.0f}, 2);

    PhysicsSettings2D settings;
    settings.gravity = {0.0f, 0.0f};
    settings.layerNames[2] = "Ground";
    PhysicsSystem2D physics;
    physics.start(s, settings);

    // The samples' ground check: a short ray down from inside the player, standing in a coin.
    CHECK_FALSE(physics.raycast({0.0f, 0.0f}, {0.0f, -0.6f}, 0xFFFF, false, player));
    const auto hit = physics.raycast({0.0f, 0.0f}, {0.0f, -10.0f}, 0xFFFF, false, player);
    REQUIRE(hit);
    CHECK(hit->entity == ground);
    CHECK(hit->point.y == doctest::Approx(-1.5f));
    CHECK(physics.layerBit("Ground") == (1u << 2));
    CHECK(physics.layerBit("Nope") == 0);

    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, {});
    CHECK(lua.execute("physics.raycast(vec(0, 1.5, 0), vec(0, -10, 0), scene.find('Player')).entity.name").text == "Ground");
    CHECK(lua.execute("physics.raycast(vec(0, 1.5, 0), vec(0, -10, 0), scene.find('Player'), -1, true).entity.name").text ==
          "Coin");
    CHECK(lua.execute("physics.raycast(vec(0, 0, 0), vec(0, -10, 0), nil, physics.layer('Ground')).entity.name").text ==
          "Ground");
    CHECK(lua.execute("physics.raycast(vec(0, -1.2, 0), vec(0, -10, 0), nil, physics.layer('Default'))").text == "nil");
    const auto missing = lua.execute("physics.layer('Water')");
    CHECK_FALSE(missing.ok);
    CHECK(missing.text.find("no collision layer called 'Water'") != std::string::npos);
}

TEST_CASE("overlap checks list objects nearest first (F10)") {
    Scene s;
    boxAt(s, "Far", {3.0f, 0.0f}, {1.0f, 1.0f});
    boxAt(s, "Near", {1.0f, 0.0f}, {1.0f, 1.0f});
    const EntityId zone = boxAt(s, "Zone", {0.0f, 0.0f}, {1.0f, 1.0f});
    s.get<Collider2D>(zone)->sensor = true;
    PhysicsSystem2D physics;
    physics.start(s, {0.0f, 0.0f});

    const auto found = physics.overlapCircle({0.0f, 0.0f}, 3.0f);
    REQUIRE(found.size() == 2);
    CHECK(s.name(found[0]) == "Near");
    CHECK(s.name(found[1]) == "Far");
    CHECK(physics.overlapCircle({0.0f, 0.0f}, 3.0f, 0xFFFF, true).size() == 3);
    CHECK(physics.overlapBox({1.0f, 0.0f}, {1.2f, 1.2f}, 0.0f).size() == 1);

    scripting::ScriptSystem lua;
    lua.init(s, &physics, nullptr, {});
    CHECK(lua.execute("#physics.overlap_circle(vec(0, 0, 0), 3)").text == "2");
    CHECK(lua.execute("physics.overlap_circle(vec(0, 0, 0), 3)[1].name").text == "Near");
    CHECK(lua.execute("#physics.overlap_box(vec(2, 0, 0), vec(4, 1), 0, scene.find('Near'))").text == "1");
    CHECK(lua.execute("#physics.overlap_box(vec(0, 0, 0), vec(0.8, 0.8), 0, nil, -1, true)").text == "1");
    CHECK_FALSE(lua.execute("physics.overlap_circle(vec(0/0, 0, 0), 1)").ok);
}
