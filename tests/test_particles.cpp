#include <ayana/scene/Particles.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <cmath>
#include <limits>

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
    // The object's rotation turns the direction: -90 degrees sends them right. In world space that's where they
    // are; in local space they stay in the object's frame (still "up"), and drawing turns them (D-138).
    ParticleState turned;
    e.space = ParticleEmitter2D::ParticleSpace::World;
    run(e, turned, {{0, 0}, math::radians(-90.0f)}, 30);
    for (const Particle2D& p : turned.particles) CHECK(p.position.x >= 0.0f);
    e.space = ParticleEmitter2D::ParticleSpace::Local;
    ParticleState turnedLocal;
    run(e, turnedLocal, {{0, 0}, math::radians(-90.0f)}, 30);
    for (const Particle2D& p : turnedLocal.particles) CHECK(p.position.y >= 0.0f);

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

// ---- Polish 5.1 (D-138): local space follows the object, middle values, rotation, shapes, one-shots ----

TEST_CASE("particles: local space turns and scales with the object (E1)") {
    ParticleEmitter2D e;
    e.rate = 0.0f;
    e.speed = {0.0f, 0.0f};
    e.lifetime = {10.0f, 10.0f};
    ParticleState s;
    emitParticles(e, s, {}, 1);
    s.particles[0].position = {1.0f, 0.0f}; // one unit to the object's right
    // The object turns a quarter and doubles in size: the particle is drawn two units above it, twice as large.
    const ParticleOrigin turned{{5.0f, 0.0f}, math::radians(90.0f), {2.0f, 2.0f}};
    const ParticlePose pose = particlePose(e, s.particles[0], turned);
    CHECK(pose.center.x == doctest::Approx(5.0f));
    CHECK(pose.center.y == doctest::Approx(2.0f));
    CHECK(pose.scale.x == doctest::Approx(2.0f));
    CHECK(pose.rotation == doctest::Approx(math::radians(90.0f)));
    // World space: born where the object put it, and it stays there whatever the object does next.
    e.space = ParticleEmitter2D::ParticleSpace::World;
    e.shape = ParticleEmitter2D::ParticleShape::Ring;
    e.spawnRadius = 1.0f;
    ParticleState w;
    emitParticles(e, w, {{0.0f, 0.0f}, 0.0f, {3.0f, 3.0f}}, 20);
    for (const Particle2D& p : w.particles) CHECK(math::length(p.position) == doctest::Approx(3.0f)); // scaled ring
    CHECK(particlePose(e, w.particles[0], turned).center.x == doctest::Approx(w.particles[0].position.x));
    // Gravity still pulls down in the world for a turned local emitter.
    ParticleEmitter2D falling;
    falling.rate = 0.0f;
    falling.speed = {0.0f, 0.0f};
    falling.lifetime = {10.0f, 10.0f};
    falling.gravity = {0.0f, -10.0f};
    ParticleState f;
    const ParticleOrigin upsideDown{{0.0f, 0.0f}, math::radians(180.0f), {1.0f, 1.0f}};
    emitParticles(falling, f, upsideDown, 1);
    run(falling, f, upsideDown, 30);
    CHECK(particlePose(falling, f.particles[0], upsideDown).center.y < -1.0f);
}

TEST_CASE("particles: a middle color and size, for fading in (E9)") {
    ParticleEmitter2D e;
    e.startColor = {1.0f, 0.5f, 0.0f, 0.0f};
    e.endColor = {0.2f, 0.2f, 0.2f, 0.0f};
    e.startSize = 0.1f;
    e.endSize = 0.0f;
    CHECK(particleColor(e, 0.5f).w == doctest::Approx(0.0f)); // without the middle: start to end, as before
    e.useMiddle = true;
    e.middleAt = 0.25f;
    e.middleColor = {1.0f, 1.0f, 1.0f, 1.0f};
    e.middleSize = 0.5f;
    CHECK(particleColor(e, 0.0f).w == doctest::Approx(0.0f));
    CHECK(particleColor(e, 0.125f).w == doctest::Approx(0.5f)); // fading in
    CHECK(particleColor(e, 0.25f).w == doctest::Approx(1.0f));
    CHECK(particleColor(e, 0.625f).w == doctest::Approx(0.5f)); // fading out
    CHECK(particleSize(e, 0.25f) == doctest::Approx(0.5f));
    CHECK(particleSize(e, 1.0f) == doctest::Approx(0.0f));
    e.middleAt = 0.0f; // the edges don't divide by zero
    CHECK(particleSize(e, 0.0f) == doctest::Approx(0.5f));
}

TEST_CASE("particles: start angle, spin and pointing along the motion (E10)") {
    ParticleEmitter2D e;
    e.rate = 0.0f;
    e.lifetime = {10.0f, 10.0f};
    e.speed = {2.0f, 2.0f};
    e.spread = 0.0f;
    e.direction = 0.0f; // to the right
    e.startAngle = {30.0f, 30.0f};
    e.spin = {90.0f, 90.0f};
    ParticleState s;
    emitParticles(e, s, {}, 1);
    run(e, s, {}, 60); // 1 s
    CHECK(s.particles[0].angle == doctest::Approx(math::radians(120.0f)).epsilon(0.01));
    e.alignToDirection = true; // moving right: its top points right
    CHECK(particlePose(e, s.particles[0], {}).rotation == doctest::Approx(math::radians(-90.0f)));

    // Flat ranges draw no random numbers: an emitter without them gives the particles it always did.
    ParticleEmitter2D plain;
    ParticleEmitter2D turning = plain;
    turning.startAngle = {45.0f, 45.0f};
    ParticleState a, b;
    run(plain, a, {}, 60);
    run(turning, b, {}, 60);
    REQUIRE(a.particles.size() == b.particles.size());
    for (usize i = 0; i < a.particles.size(); ++i) CHECK(a.particles[i].position.x == b.particles[i].position.x);
}

TEST_CASE("particles: circle and ring shapes, and leaving outward (E11)") {
    ParticleEmitter2D e;
    e.rate = 0.0f;
    e.lifetime = {10.0f, 10.0f};
    e.speed = {1.0f, 1.0f};
    e.spread = 0.0f;
    e.spawnRadius = 2.0f;
    e.shape = ParticleEmitter2D::ParticleShape::Circle;
    ParticleState s;
    emitParticles(e, s, {}, 200);
    for (const Particle2D& p : s.particles) CHECK(math::length(p.position) <= 2.0f + 1e-4f);
    e.shape = ParticleEmitter2D::ParticleShape::Ring;
    e.outward = true;
    ParticleState r;
    emitParticles(e, r, {}, 50);
    for (const Particle2D& p : r.particles) {
        CHECK(math::length(p.position) == doctest::Approx(2.0f));
        // Outward: moving away from the middle, along where it was born.
        CHECK(math::dot(p.position, p.velocity) == doctest::Approx(2.0f).epsilon(0.001));
    }
}

TEST_CASE("particles: one-shot emitters stop, finish, and restart (E12)") {
    ParticleEmitter2D e;
    e.rate = 30.0f;
    e.lifetime = {0.5f, 0.5f};
    e.loop = false;
    e.duration = 1.0f;
    e.maxParticles = 100;
    ParticleState s;
    run(e, s, {}, 60); // the full second: about 30 emitted
    CHECK_FALSE(s.particles.empty());
    run(e, s, {}, 20); // emitting has stopped; the last ones are fading
    const usize afterStop = s.particles.size();
    run(e, s, {}, 5);
    CHECK(s.particles.size() <= afterStop);
    CHECK_FALSE(s.finished);
    run(e, s, {}, 30); // past the longest lifetime
    CHECK(s.particles.empty());
    CHECK(s.finished);
    restartParticles(e, s, {});
    CHECK_FALSE(s.finished);
    run(e, s, {}, 10);
    CHECK_FALSE(s.particles.empty());

    // In Play, a finished one-shot set to Destroy is handed to the script system, which removes it.
    registerReflection();
    Scene scene;
    const EntityId boom = scene.create("Boom");
    e.whenDone = ParticleEmitter2D::ParticleDone::Destroy;
    e.burst = 10;
    e.rate = 0.0f;
    e.duration = 0.0f;
    scene.set(boom, e);
    PhysicsSystem2D physics;
    physics.start(scene);
    scripting::ScriptSystem scripts;
    scripts.init(scene, &physics, nullptr, {});
    for (int i = 0; i < 60 && scene.exists(boom); ++i) {
        scripts.runFrame(1.0f / 60.0f, physics);
        scene.update(1.0f / 60.0f, true);
    }
    CHECK_FALSE(scene.exists(boom));
    // The editor's preview (not simulating) never removes anything.
    const EntityId preview = scene.create("Preview");
    scene.set(preview, e);
    for (int i = 0; i < 60; ++i) scene.update(1.0f / 60.0f, false);
    CHECK(scene.takeFinishedEffects().empty());
    CHECK(scene.exists(preview));
}

TEST_CASE("particles: Lua restarts an emitter") {
    registerReflection();
    Scene scene;
    const EntityId e = scene.create("Puff");
    ParticleEmitter2D puff;
    puff.rate = 0.0f;
    puff.burst = 5;
    puff.lifetime = {0.2f, 0.2f};
    scene.set(e, puff);
    scene.update(1.0f / 60.0f, true);
    for (int i = 0; i < 30; ++i) scene.update(1.0f / 60.0f, true);
    CHECK(scene.get<ParticleEmitter2D>(e)->state.particles.empty());
    scripting::ScriptSystem lua;
    lua.init(scene, nullptr, nullptr, {});
    CHECK(lua.execute("scene.find('Puff'):restart_particles()").ok);
    CHECK(scene.get<ParticleEmitter2D>(e)->state.particles.size() == 5);
    CHECK(lua.execute("scene.find('Puff'):particle_count()").text == "5");
}

TEST_CASE("particles: a huge rate is capped instead of looping for ever (polish 6.1, S2)") {
    // 1e30 particles a second: the pending count went up by 1e28 a step and `pending -= 1` changed nothing.
    for (const bool prewarm : {false, true}) {
        ParticleEmitter2D e = fire();
        e.rate = 1e30f;
        e.loop = true;
        e.prewarm = prewarm;
        ParticleState s;
        run(e, s, {}, 10);
        CHECK(s.particles.size() == 100); // full, and back in a moment
        e.rate = std::numeric_limits<float>::infinity();
        ParticleState t;
        run(e, t, {}, 3);
        CHECK(t.particles.size() <= 100);
    }
}
