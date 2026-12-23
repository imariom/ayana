// Light and shadow as gameplay (TODO 5.1, D-351): how bright a point is and by which lights, as the picture has it; a shadow
// that's solid where it's dark and nowhere else; and characters and bodies that stand on it while the light moves. No GPU.
#include <ayana/scene/Components.h>
#include <ayana/scene/LightQueries.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Sprites.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace ayana;
using namespace ayana::scene;
using math::vec2;
using math::vec3;

namespace {

EntityId lamp(Scene& s, const char* name, vec2 at, float radius = 20.0f) {
    const EntityId e = s.create(name);
    s.transform(e).position = {at.x, at.y, 0.0f};
    Light2D l;
    l.color = {1, 1, 1};
    l.radius = radius;
    l.falloff = 0.5f;
    l.shadows = true;
    s.set(e, l);
    return e;
}

EntityId crate(Scene& s, const char* name, vec2 at, vec2 size) {
    const EntityId e = s.create(name);
    s.transform(e).position = {at.x, at.y, 0.0f};
    Collider2D c;
    c.size = size;
    s.set(e, c);
    s.set<ShadowCaster2D>(e);
    return e;
}

// Whether a point is in one of the halves (or within `slack` of it).
bool inShadow(const std::array<ShadowHalf, 2>& halves, vec2 p, float slack = 0.0f) {
    for (const ShadowHalf& h : halves) {
        const float cs = std::cos(h.angle), sn = std::sin(h.angle);
        const vec2 d = p - h.origin, q{d.x * cs + d.y * sn, -d.x * sn + d.y * cs};
        bool in = true;
        for (usize i = 0; i < h.points.size(); ++i) {
            const vec2 a = h.points[i], b = h.points[(i + 1) % h.points.size()], e = b - a;
            in = in && (e.x * (q.y - a.y) - e.y * (q.x - a.x)) >= -slack * length(e);
        }
        if (in) return true;
    }
    return false;
}

constexpr i32 kShadows = 1, kTwin = 2;

// A shadow layer that holds the twin, and not what's on Default.
PhysicsSettings2D layered() {
    PhysicsSettings2D p;
    p.interpolate = false; // the exact positions
    p.layerNames[kShadows] = "Shadows";
    p.layerNames[kTwin] = "Twin";
    p.layers[0] = static_cast<u16>(p.layers[0] & ~(1u << kShadows));
    p.layers[kShadows] = static_cast<u16>(p.layers[kShadows] & ~1u);
    return p;
}

EntityId walker(Scene& s, const char* name, vec2 at, i32 layer) {
    const EntityId e = s.create(name);
    s.transform(e).position = {at.x, at.y, 0.0f};
    s.info(e).layer = layer;
    Collider2D c;
    c.shape = ColliderShape2D::Capsule;
    c.size = {0.6f, 1.4f};
    s.set(e, c);
    s.set<RigidBody2D>(e);
    s.set<CharacterController2D>(e);
    return e;
}

void step(PhysicsSystem2D& physics, Scene& s, int steps = 1) {
    for (int i = 0; i < steps; ++i) {
        physics.syncActive(s);
        physics.step(s, physics::World2D::kFixedStep * 1.0001f);
    }
}

// The height of the shadow's upper edge at `x`.
float topAt(const Scene& s, EntityId caster, float x) {
    const auto halves = solidShadow(s, caster);
    REQUIRE(halves);
    float top = -1e9f;
    for (const ShadowHalf& h : *halves) top = std::max(top, h.origin.y + (x - h.origin.x) * std::tan(h.angle));
    return top;
}

} // namespace

TEST_CASE("light queries: how bright a point is and by which lights, less their shadows") {
    Scene s;
    const EntityId a = lamp(s, "Lantern", {0, 0}, 10.0f);
    const EntityId b = lamp(s, "Candle", {0, 6}, 5.0f);
    s.get<Light2D>(b)->intensity = 0.5f;
    crate(s, "Crate", {3, 0}, {1, 1});
    const LightField field(s);
    CHECK(field.brightness({0, 0, 0}) == doctest::Approx(1.0f));
    CHECK(field.brightness({1, 0, 7}) == doctest::Approx(std::sqrt(1.0f - 0.01f))); // z doesn't count
    CHECK(field.at({6, 0, 0}).empty());         // behind the crate
    CHECK(field.brightness({2.7f, 0, 0}) > 0.5f); // its near half is lit, as it's drawn (D-137)
    CHECK(field.brightness({3.3f, 0, 0}) == 0.0f);
    CHECK(field.at({11, 0, 0}).empty()); // past where it reaches
    const std::vector<LightOn> both = field.at({0, 4, 0});
    REQUIRE(both.size() == 2);
    CHECK(both[0].light == a); // the brighter first
    CHECK(both[1].light == b);
    CHECK(both[0].brightness + both[1].brightness == doctest::Approx(field.brightness({0, 4, 0})));
    // Shadows that let half through; none at all without Shadows; a light that's off gives nothing.
    s.get<Light2D>(a)->shadowStrength = 0.5f;
    const float open = std::sqrt(1.0f - 0.36f);
    CHECK(LightField(s).brightness({6, 0, 0}) == doctest::Approx(open * 0.5f));
    s.get<Light2D>(a)->shadows = false;
    CHECK(LightField(s).brightness({6, 0, 0}) == doctest::Approx(open));
    s.get<Light2D>(a)->enabled = false;
    CHECK(LightField(s).brightness({6, 0, 0}) == 0.0f);
}

TEST_CASE("light queries: 3D lights, stopped by what's in between") {
    Scene s;
    const EntityId e = s.create("Spot");
    s.transform(e).position = {0, 5, 0};
    s.transform(e).rotation = math::quat::fromAxisAngle({1, 0, 0}, -math::kPi * 0.5f); // down
    Light l;
    l.kind = Light::Kind::Spot;
    l.color = {1, 1, 1};
    l.intensity = 4.0f;
    l.range = 20.0f;
    l.spotAngle = 60.0f;
    s.set(e, l);
    const LightField field(s);
    CHECK(field.brightness({0, 3, 0}) == doctest::Approx(1.0f).epsilon(0.01)); // 4 / 2^2
    CHECK(field.brightness({5, 3, 0}) == 0.0f);                              // beside the cone
    CHECK(field.brightness({0, 8, 0}) == 0.0f);                              // behind it
    CHECK(field.brightness({0, 3, 0}, [](vec3, vec3) { return true; }) == 0.0f);
}

TEST_CASE("solid shadows: solid where it's dark, and nowhere else") {
    Scene s;
    const EntityId light = lamp(s, "Lantern", {0, 0}, 12.0f);
    const EntityId box = crate(s, "Crate", {3, 0.4f}, {1.2f, 1.0f});
    SolidShadow2D solid;
    s.set(box, solid);
    int dark = 0, lit = 0;
    // From all round it, and with other shapes.
    for (const int shape : {0, 1, 2})
        for (int turn = 0; turn < 12; ++turn) {
            Collider2D& c = *s.get<Collider2D>(box);
            c.shape = shape == 0 ? ColliderShape2D::Box : shape == 1 ? ColliderShape2D::Circle : ColliderShape2D::Polygon;
            c.points = {{-0.8f, -0.5f}, {0.9f, -0.3f}, {0.2f, 0.0f}, {0.7f, 0.8f}, {-0.4f, 0.6f}}; // with a dent
            const float a = static_cast<float>(turn) * math::kTwoPi / 12.0f + 0.1f;
            s.transform(light).position = {3 + 2.5f * std::cos(a), 0.4f + 2.5f * std::sin(a), 0};
            const auto halves = solidShadow(s, box);
            REQUIRE(halves);
            const LightField field(s);
            const vec2 from{s.transform(light).position.x, s.transform(light).position.y};
            for (int k = 0; k < 900; ++k) {
                const vec2 p{3 + static_cast<float>(k % 30) * 0.8f - 12.0f, 0.4f + static_cast<float>(k / 30) * 0.8f - 12.0f};
                const float away = length(p - from);
                if (away > 11.4f || length(p - vec2{3, 0.4f}) < 1.3f) continue; // its round end has corners; and the crate itself
                const bool isDark = field.brightness({p.x, p.y, 0}) == 0.0f;
                (isDark ? dark : lit)++;
                CHECK(inShadow(*halves, p, isDark ? 0.02f : -0.02f) == isDark);
            }
        }
    CHECK(dark > 500);
    CHECK(lit > 5000);
    // Inside the caster, or out of its reach, a light throws none; Length cuts it short.
    s.transform(light).position = {3, 0.4f, 0};
    CHECK_FALSE(solidShadow(s, box));
    s.transform(light).position = {-20, 0, 0};
    CHECK_FALSE(solidShadow(s, box));
    s.transform(light).position = {0, 0, 0};
    s.get<SolidShadow2D>(box)->length = 2.0f;
    CHECK(inShadow(*solidShadow(s, box), {5, 0.6f}));
    CHECK_FALSE(inShadow(*solidShadow(s, box), {7.5f, 0.9f}));
}

TEST_CASE("solid shadows: a character stands on one, and is carried as the light swings") {
    Scene s;
    const EntityId light = lamp(s, "Lantern", {-2, 0.5f}, 16.0f);
    const EntityId box = crate(s, "Crate", {0, 0}, {1, 1});
    SolidShadow2D solid;
    solid.layer = "Shadows";
    s.set(box, solid);
    const EntityId twin = walker(s, "Twin", {5, 2}, kTwin), boy = walker(s, "Boy", {7, 2}, 0);
    PhysicsSystem2D physics;
    physics.start(s, layered());
    step(physics, s, 60);
    const auto& c = *s.get<CharacterController2D>(twin);
    const auto feet = [&] { return s.transform(twin).position.y - 0.7f; };
    REQUIRE(c.onGround);
    CHECK(c.ground == box);
    CHECK(feet() == doctest::Approx(0.5f).epsilon(0.05)); // the light is level with the crate's top: a level shadow
    CHECK(s.transform(boy).position.y < 0.0f);           // the layers: only the twin stands on shadows

    // The lantern goes up and down for four seconds: the shadow under the twin swings by more than two units. The twin stays
    // on it, where it stands.
    float low = 1e9f, high = -1e9f, worst = 0.0f, strayed = 0.0f;
    int off = 0;
    for (int i = 0; i < 240; ++i) {
        s.transform(light).position.y = 0.5f + 0.55f * std::sin(static_cast<float>(i) * math::kTwoPi / 120.0f);
        step(physics, s);
        const float x = s.transform(twin).position.x, top = topAt(s, box, x);
        low = std::min(low, top), high = std::max(high, top);
        worst = std::max(worst, std::abs(feet() - top));
        strayed = std::max(strayed, std::abs(x - 5.0f));
        off += c.onGround ? 0 : 1;
    }
    CHECK(high - low > 2.0f);
    CHECK(worst < 0.2f); // a round foot on a slope is a little above the line under its middle
    CHECK(strayed < 0.4f); // along the arc that the edge under it turns through
    CHECK(s.transform(twin).position.x == doctest::Approx(5.0f).epsilon(0.02)); // and back
    CHECK(off == 0);

    // Pushing the crate along under it doesn't drag it.
    s.transform(light).position.y = 0.5f;
    step(physics, s, 30);
    const float x = s.transform(twin).position.x;
    for (int i = 0; i < 60; ++i) {
        s.transform(box).position.x += 0.02f;
        s.transform(light).position.x += 0.02f;
        physics.syncTransform(s, box);
        step(physics, s);
    }
    CHECK(s.transform(twin).position.x == doctest::Approx(x).epsilon(0.01));
    CHECK(c.onGround);

    // It walks along it, and falls when the lantern goes out.
    physics.setVelocity(s, twin, {-2, 0});
    step(physics, s, 30);
    CHECK(s.transform(twin).position.x == doctest::Approx(x - 1.0f).epsilon(0.05));
    CHECK(c.onGround);
    s.get<Light2D>(light)->enabled = false;
    step(physics, s, 40);
    CHECK_FALSE(c.onGround);
    CHECK(feet() < -1.0f);
    // And a jump from it goes up.
    physics.stop(s);
}

TEST_CASE("solid shadows: lifted against a ceiling, a character stays below it; bodies rest on shadows") {
    Scene s;
    const EntityId light = lamp(s, "Lantern", {-2, 0.5f}, 16.0f);
    const EntityId box = crate(s, "Crate", {0, 0}, {1, 1});
    s.set<SolidShadow2D>(box); // no layer: the crate's own, for all but it
    const EntityId twin = walker(s, "Twin", {5, 2}, kTwin);
    const EntityId roof = s.create("Roof");
    s.transform(roof).position = {5, 3.5f, 0};
    Collider2D c;
    c.size = {6, 1};
    s.set(roof, c);
    const EntityId ball = s.create("Ball");
    s.transform(ball).position = {9, 1.5f, 0};
    s.info(ball).layer = kTwin;
    Collider2D round;
    round.size = {0.8f, 0.8f};
    s.set(ball, round);
    s.set<RigidBody2D>(ball);
    PhysicsSystem2D physics;
    PhysicsSettings2D settings;
    settings.interpolate = false;
    physics.start(s, settings);
    step(physics, s, 90);
    REQUIRE(s.get<CharacterController2D>(twin)->onGround);
    CHECK(s.transform(ball).position.y == doctest::Approx(0.9f).epsilon(0.05)); // a body rests on it too
    // The shadow rises past the ceiling: from 0.5 to 4 at the twin.
    for (int i = 0; i < 90; ++i) {
        s.transform(light).position.y -= 0.011f;
        step(physics, s);
        const float head = s.transform(twin).position.y + 0.7f;
        CHECK(std::isfinite(head));
        CHECK(head < 3.1f); // never through the roof
    }
    // It meets it from below or beside, wherever it ended up, and walks on once there's room.
    s.transform(light).position.y = 0.5f;
    step(physics, s, 60);
    CHECK(std::isfinite(s.transform(twin).position.y));
}

TEST_CASE("light queries from scripts") {
    Scene s;
    lamp(s, "Lantern", {0, 0}, 10.0f);
    crate(s, "Crate", {3, 0}, {1, 1});
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    CHECK(lua.execute("lighting.at(vec(0, 0, 0))").text == "1");
    CHECK(lua.execute("lighting.at(vec(6, 0, 0))").text == "0");
    CHECK(lua.execute("#lighting.lights_at(vec(6, 0, 0))").text == "0");
    CHECK(lua.execute("lighting.lights_at(vec(1, 1, 0))[1].name").text == "Lantern");
    CHECK(lua.execute("scene.find('Lantern'):light_at(vec(0, 0, 0))").text == "1");
    CHECK_FALSE(lua.execute("scene.find('Crate'):light_at(vec(0, 0, 0))").ok);
}

TEST_CASE("a 2D light's cone counts for how lit a place is, and for solid shadows") { // D-356
    Scene s;
    const EntityId id = s.create("Torch");
    s.get<Transform>(id)->position = {0, 0, 0};
    Light2D& l = s.set(id, Light2D{});
    l.radius = 10.0f;
    l.shadows = true;
    CHECK(LightField(s).brightness({-3, 0, 0}) > 0.0f);
    l.angle = 60.0f;
    CHECK(LightField(s).brightness({3, 0, 0}) > 0.0f);
    CHECK(LightField(s).brightness({3, 1.2f, 0}) > 0.0f);
    CHECK(LightField(s).brightness({3, 2.5f, 0}) == 0.0f);
    CHECK(LightField(s).brightness({-3, 0, 0}) == 0.0f);
    s.get<Transform>(id)->rotation = math::quat::fromAxisAngle({0, 0, 1}, math::kPi);
    CHECK(LightField(s).brightness({-3, 0, 0}) > 0.0f);
    CHECK(LightField(s).brightness({3, 0, 0}) == 0.0f);

    const EntityId box = crate(s, "Box", {3, 0}, {1, 1});
    s.set(box, SolidShadow2D{});
    CHECK_FALSE(solidShadow(s, box)); // it shines the other way
    s.get<SolidShadow2D>(box)->light = id;
    CHECK_FALSE(solidShadow(s, box));
    s.get<Transform>(id)->rotation = {};
    CHECK(solidShadow(s, box));
}

TEST_CASE("haze lies in front of its sorting layer, and of each one behind it when asked") { // D-356
    Scene s;
    const EntityId id = s.create("Haze");
    Haze2D& h = s.set(id, Haze2D{});
    h.sortingLayer = "Near";
    const std::vector<assets::SortingLayer> layers{{"Sky"}, {"Hills"}, {"Default"}, {"Near"}};
    render::RenderWorld world;
    world.sortingLayers = layers;
    s.buildRenderWorld(world);
    REQUIRE(world.haze2D.size() == 1);
    CHECK(world.haze2D[0].order == drawOrder(layers, "Near", -1, 0.0f).order);
    h.everyLayer = true;
    s.buildRenderWorld(world);
    REQUIRE(world.haze2D.size() == 4);
    CHECK(world.haze2D[1].order >= drawOrder(layers, "Sky", 5000, 0.0f).order);
    CHECK(world.haze2D[1].order < drawOrder(layers, "Hills", -5000, 0.0f).order);
}

TEST_CASE("scripts give an object its own values for its material's shader") { // D-354
    Scene s;
    const EntityId e = crate(s, "Crate", {0, 0}, {1, 1});
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {});
    REQUIRE(lua.execute("scene.find('Crate'):set_material_value('amount', 0.5)").ok);
    REQUIRE(lua.execute("scene.find('Crate'):set_material_value('amount', 0.7)").ok);
    REQUIRE(lua.execute("scene.find('Crate'):set_material_value('edge', 1, 0.5, 0.1)").ok);
    REQUIRE(s.has<MaterialValues>(e));
    REQUIRE(s.get<MaterialValues>(e)->values.size() == 2);
    CHECK(s.get<MaterialValues>(e)->values[0].value.x == 0.7f);
    CHECK(s.get<MaterialValues>(e)->values[1].value.z == 0.1f);
    CHECK_FALSE(lua.execute("scene.find('Crate'):set_material_value('', 1)").ok);
    REQUIRE(lua.execute("scene.find('Crate'):clear_material_value('amount')").ok);
    CHECK(s.get<MaterialValues>(e)->values.size() == 1);

    // And another material, or one of the engine's styles (D-355).
    s.set(e, SpriteRenderer{});
    REQUIRE(lua.execute("scene.find('Crate'):set_material('engine:Outline')").ok);
    CHECK(s.get<SpriteRenderer>(e)->material == "engine:Outline");
    s.set(e, MeshRenderer{});
    REQUIRE(lua.execute("scene.find('Crate'):set_material('')").ok);
    CHECK(s.get<SpriteRenderer>(e)->material.empty());
    s.set(s.create("Empty"), Transform{});
    CHECK_FALSE(lua.execute("scene.find('Empty'):set_material('engine:Outline')").ok);
}
