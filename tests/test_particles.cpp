#include <ayana/scene/Particles.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <cmath>

using namespace ayana;
using namespace ayana::scene;

namespace {

ParticleEmitter2D fire() {
    ParticleEmitter2D e;
    e.rate = 20.0f;
    e.maxParticles = 100;
    e.lifetime = {0.5f, 1.0f};
    e.speed = {1.0f, 2.0f};
    e.direction = 90.0f;
    e.spread = 40.0f;
    e.spawnArea = {0.5f, 0.1f};
    return e;
}

void run(const ParticleEmitter2D& e, ParticleState& s, const ParticleOrigin& at, int steps, float dt = 1.0f / 60.0f) {
    for (int i = 0; i < steps; ++i) updateParticles(e, s, at, dt);
}

bool same(const ParticleState& a, const ParticleState& b) {
    if (a.particles.size() != b.particles.size()) return false;
    for (usize i = 0; i < a.particles.size(); ++i) {
        const Particle2D &x = a.particles[i], &y = b.particles[i];
        if (x.position.x != y.position.x || x.position.y != y.position.y || x.age != y.age || x.life != y.life)
            return false;
    }
    return true;
}

} // namespace

TEST_CASE("particles: the same seed and steps give the same particles; seed and place change them") {
    const ParticleEmitter2D e = fire();
    ParticleState a, b, moved, reseeded;
    run(e, a, {{3, 4}, 0}, 90);
    run(e, b, {{3, 4}, 0}, 90);
    CHECK_FALSE(a.particles.empty());
    CHECK(same(a, b));
    run(e, moved, {{9, 4}, 0}, 90); // two torches don't flicker in step
    CHECK_FALSE(same(a, moved));
    ParticleEmitter2D other = e;
    other.seed = 2;
    run(other, reseeded, {{3, 4}, 0}, 90);
    CHECK_FALSE(same(a, reseeded));
}

TEST_CASE("particles: the rate, lifetime, direction and maximum are kept") {
    ParticleEmitter2D e = fire();
    e.spawnArea = {0, 0};
    ParticleState s;
    run(e, s, {}, 120); // 2 s: about rate x average lifetime alive
    CHECK(s.particles.size() >= 12);
    CHECK(s.particles.size() <= 18);
    for (const Particle2D& p : s.particles) {
        CHECK(p.age < p.life);
        CHECK(p.life >= 0.5f);
        CHECK(p.life <= 1.0f);
        CHECK(p.position.y >= 0.0f); // 90 degrees +- 20 goes up (a new one hasn't moved)
        CHECK(std::abs(p.position.x) <= p.position.y * std::tan(math::radians(20.5f)));
    }
    // The object's rotation turns the direction: -90 degrees sends them right.
    ParticleState turned;
    run(e, turned, {{0, 0}, math::radians(-90.0f)}, 30);
    for (const Particle2D& p : turned.particles) CHECK(p.position.x >= 0.0f);

    e.rate = 1000.0f;
    e.maxParticles = 8;
    ParticleState full;
    run(e, full, {}, 60);
    CHECK(full.particles.size() == 8);
    emitParticles(e, full, {}, 50);
    CHECK(full.particles.size() == 8);

    // Not emitting: live ones finish, nothing new appears.
    e.emitting = false;
    run(e, full, {}, 90);
    CHECK(full.particles.empty());
}

TEST_CASE("particles: bursts, prewarm, gravity and drag") {
    ParticleEmitter2D e;
    e.rate = 0.0f;
    e.burst = 5;
    e.lifetime = {10.0f, 10.0f};
    ParticleState once;
    run(e, once, {}, 120);
    CHECK(once.particles.size() == 5);
    e.burstInterval = 0.5f;
    ParticleState repeated;
    run(e, repeated, {}, 61);
    CHECK(repeated.particles.size() == 15);

    ParticleEmitter2D warm = fire();
    warm.prewarm = true;
    ParticleState started;
    updateParticles(warm, started, {}, 0.0f);
    CHECK(started.particles.size() >= 10);

    ParticleEmitter2D falling;
    falling.rate = 0.0f;
    falling.speed = {0.0f, 0.0f};
    falling.lifetime = {5.0f, 5.0f};
    falling.gravity = {0.0f, -10.0f};
    ParticleState drop, damped;
    emitParticles(falling, drop, {}, 1);
    run(falling, drop, {}, 60);
    CHECK(drop.particles[0].position.y < -4.0f);
    falling.drag = 4.0f;
    emitParticles(falling, damped, {}, 1);
    run(falling, damped, {}, 60);
    CHECK(damped.particles[0].position.y > drop.particles[0].position.y);
}

TEST_CASE("particles: local space moves with the object, world space stays; copies and files start empty") {
    registerReflection();
    Scene scene;
    const EntityId a = scene.create("Local"), b = scene.create("World");
    ParticleEmitter2D e;
    e.rate = 0.0f;
    e.burst = 3;
    e.speed = {0.0f, 0.0f};
    e.lifetime = {10.0f, 10.0f};
    scene.set(a, e);
    e.space = ParticleEmitter2D::ParticleSpace::World;
    scene.set(b, e);
    scene.transform(a).position = {1, 0, 0};
    scene.transform(b).position = {1, 0, 0};
    scene.update(1.0f / 60.0f);
    CHECK(scene.get<ParticleEmitter2D>(a)->state.particles[0].position.x == doctest::Approx(0.0f));
    CHECK(scene.get<ParticleEmitter2D>(b)->state.particles[0].position.x == doctest::Approx(1.0f));

    const EntityId copy = scene.duplicate(a);
    CHECK(scene.get<ParticleEmitter2D>(copy)->state.particles.empty());
    const std::string text = writeScene(scene);
    CHECK(text.find("ParticleEmitter2D") != std::string::npos);
    CHECK(text.find("state") == std::string::npos);
    const auto loaded = readScene(text);
    REQUIRE(loaded);
    CHECK((loaded->get<ParticleEmitter2D>(loaded->find(scene.guid(b)))->space == ParticleEmitter2D::ParticleSpace::World));

    // Inactive objects drop their particles and start afresh.
    scene.info(a).active = false;
    scene.update(1.0f / 60.0f);
    CHECK(scene.get<ParticleEmitter2D>(a)->state.particles.empty());
    scene.info(a).active = true;
    scene.update(1.0f / 60.0f);
    CHECK(scene.get<ParticleEmitter2D>(a)->state.particles.size() == 3);
    scene.resetParticles();
    CHECK(scene.get<ParticleEmitter2D>(b)->state.particles.empty());
}

TEST_CASE("particles: Lua can emit, count, stop and change an emitter") {
    registerReflection();
    Scene scene;
    const EntityId id = scene.create("Sparks");
    ParticleEmitter2D e;
    e.rate = 0.0f;
    e.maxParticles = 20;
    scene.set(id, e);
    scripting::ScriptSystem lua;
    lua.init(scene, nullptr, nullptr, {});
    CHECK(lua.execute("local s = scene.find('Sparks'); s:emit(); s:emit(6)").ok);
    CHECK(lua.execute("scene.find('Sparks'):particle_count()").text == "7");
    CHECK(lua.execute("scene.find('Sparks').ParticleEmitter2D.emitting = false").ok);
    CHECK_FALSE(scene.get<ParticleEmitter2D>(id)->emitting);
    CHECK(lua.execute("scene.find('Sparks').ParticleEmitter2D.rate = 30").ok);
    CHECK(scene.get<ParticleEmitter2D>(id)->rate == 30.0f);
    scene.create("Plain");
    const auto bad = lua.execute("scene.find('Plain'):emit(1)");
    CHECK_FALSE(bad.ok);
    CHECK(bad.text.find("has no Particle Emitter 2D") != std::string::npos);
}
