#include "ayana/scene/Particles.h"

#include <algorithm>
#include <cmath>

namespace ayana::scene {

using math::vec2;

namespace {

// PCG32 (O'Neill, pcg-random.org): small, fast and the same on every platform.
u32 nextRandom(u64& state) {
    const u64 old = state;
    state = old * 6364136223846793005ull + 1442695040888963407ull;
    const auto shifted = static_cast<u32>(((old >> 18u) ^ old) >> 27u);
    const auto turn = static_cast<u32>(old >> 59u);
    return (shifted >> turn) | (shifted << ((32u - turn) & 31u));
}

// 0 <= x < 1
float random01(u64& state) { return static_cast<float>(nextRandom(state) >> 8) * (1.0f / 16777216.0f); }

float between(u64& state, vec2 range) { return range.x + (range.y - range.x) * random01(state); }

i32 maximum(const ParticleEmitter2D& e) { return std::clamp(e.maxParticles, 0, kMaxParticlesPerEmitter); }

// Identical emitters in different places (a row of torches) shouldn't flicker in step.
u64 seedFor(i32 seed, vec2 position) {
    u64 h = 0x9e3779b97f4a7c15ull;
    for (const i64 v : {static_cast<i64>(seed), static_cast<i64>(std::lround(position.x * 16.0f)),
                        static_cast<i64>(std::lround(position.y * 16.0f))}) {
        h ^= static_cast<u64>(v) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
        nextRandom(h);
    }
    return h;
}

bool isLocal(const ParticleEmitter2D& e) { return e.space == ParticleEmitter2D::ParticleSpace::Local; }

vec2 rotate(vec2 v, float angle) {
    const float c = std::cos(angle), s = std::sin(angle);
    return {v.x * c - v.y * s, v.x * s + v.y * c};
}

// Where a new particle starts, from the middle of the spawn shape, in the emitter's own (unscaled) frame.
vec2 spawnOffset(const ParticleEmitter2D& e, u64& r) {
    switch (e.shape) {
    case ParticleEmitter2D::ParticleShape::Circle:
    case ParticleEmitter2D::ParticleShape::Ring: {
        const float a = random01(r) * 2.0f * math::kPi;
        const float u = random01(r); // drawn for both, so changing the shape doesn't reshuffle everything else
        const float radius = std::max(0.0f, e.spawnRadius) *
                             (e.shape == ParticleEmitter2D::ParticleShape::Circle ? std::sqrt(u) : 1.0f);
        return {std::cos(a) * radius, std::sin(a) * radius};
    }
    case ParticleEmitter2D::ParticleShape::Box:
    default:
        return {(random01(r) - 0.5f) * e.spawnArea.x, (random01(r) - 0.5f) * e.spawnArea.y};
    }
}

void spawn(const ParticleEmitter2D& e, ParticleState& s, const ParticleOrigin& origin) {
    u64& r = s.random;
    Particle2D p;
    const vec2 offset = spawnOffset(e, r);
    const float jitter = (random01(r) - 0.5f) * std::clamp(e.spread, 0.0f, 360.0f);
    // Along Direction, or away from the middle of the shape (a particle born at the middle uses Direction).
    float heading = math::radians(e.direction);
    if (e.outward && (offset.x != 0.0f || offset.y != 0.0f)) heading = std::atan2(offset.y, offset.x);
    heading += math::radians(jitter);
    const float speed = between(r, e.speed);
    if (isLocal(e)) { // in the object's frame: drawing turns and scales it (D-138)
        p.position = offset;
        p.velocity = {std::cos(heading) * speed, std::sin(heading) * speed};
    } else { // in the world, turned and scaled as the object is now
        p.position = origin.position + rotate({offset.x * origin.scale.x, offset.y * origin.scale.y}, origin.angle);
        heading += origin.angle;
        p.velocity = {std::cos(heading) * speed, std::sin(heading) * speed};
    }
    p.life = std::max(0.01f, between(r, e.lifetime));
    const u32 frames = static_cast<u32>(std::max(1, e.columns) * std::max(1, e.rows));
    p.frame = nextRandom(r) % frames;
    // Drawn only when they vary, so emitters without them get exactly the particles they always did.
    const auto pick = [&r](vec2 range) { return range.x == range.y ? range.x : between(r, range); };
    p.angle = math::radians(pick(e.startAngle)) + (isLocal(e) ? 0.0f : origin.angle);
    p.spin = math::radians(pick(e.spin));
    s.particles.push_back(p);
}

// Gravity in the particles' frame: in local space the object's turn and scale are undone, so it still pulls
// down in the world.
vec2 gravityFor(const ParticleEmitter2D& e, const ParticleOrigin& origin) {
    if (!isLocal(e)) return e.gravity;
    const vec2 g = rotate(e.gravity, -origin.angle);
    return {origin.scale.x != 0.0f ? g.x / origin.scale.x : 0.0f, origin.scale.y != 0.0f ? g.y / origin.scale.y : 0.0f};
}

void advance(const ParticleEmitter2D& e, Particle2D& p, vec2 gravity, float dt) {
    p.velocity = p.velocity + gravity * dt;
    if (e.drag > 0.0f) p.velocity = p.velocity * (1.0f / (1.0f + e.drag * dt));
    p.position = p.position + p.velocity * dt;
    p.angle += p.spin * dt;
}

void step(const ParticleEmitter2D& e, ParticleState& s, const ParticleOrigin& origin, float dt) {
    const vec2 gravity = gravityFor(e, origin);
    // Age and move, keeping the order (it's the draw order).
    usize kept = 0;
    for (Particle2D& p : s.particles) {
        p.age += dt;
        if (p.age >= p.life) continue;
        advance(e, p, gravity, dt);
        s.particles[kept++] = p;
    }
    s.particles.resize(kept);
    // A one-shot emitter emits for its duration; it's finished once its last particle is gone.
    const float before = s.elapsed;
    s.elapsed += dt;
    const bool running = e.loop || before < std::max(0.0f, e.duration);
    if (!e.loop && !running && s.particles.empty()) s.finished = true;
    if (!e.emitting || !running) {
        s.pending = 0.0f;
        s.burstTimer = 0.0f;
        return;
    }
    // The part of this step inside the duration.
    const float active = e.loop ? dt : std::min(dt, std::max(0.0f, e.duration) - before);

    const auto room = [&] { return static_cast<i32>(s.particles.size()) < maximum(e); };
    if (e.burst > 0 && e.burstInterval > 0.0f) {
        s.burstTimer += active;
        if (s.burstTimer >= e.burstInterval) {
            s.burstTimer = std::fmod(s.burstTimer, e.burstInterval);
            for (i32 i = 0; i < e.burst && room(); ++i) spawn(e, s, origin);
        }
    }
    if (e.rate > 0.0f) {
        // What doesn't fit is skipped, not saved up, so never more than one emitter's worth is pending: a huge rate
        // would otherwise loop for ever (subtracting 1 from 1e30 changes nothing).
        const float add = e.rate * active; // NaN for an infinite rate over no time: counts as none
        s.pending = std::min(s.pending + (add > 0.0f ? add : 0.0f), static_cast<float>(maximum(e)) + 1.0f);
        while (s.pending >= 1.0f) {
            s.pending -= 1.0f;
            if (!room()) continue; // what doesn't fit is skipped, not saved up
            // Spread this step's particles over the step, so a long step doesn't emit in clumps.
            spawn(e, s, origin);
            const float early = std::min(dt, s.pending / e.rate);
            s.particles.back().age = early;
            advance(e, s.particles.back(), gravity, early);
        }
    }
}

void start(const ParticleEmitter2D& e, ParticleState& s, const ParticleOrigin& origin) {
    s = {};
    s.started = true;
    s.random = seedFor(e.seed, origin.position);
    if (e.emitting)
        for (i32 i = 0; i < std::min(e.burst, maximum(e)); ++i) spawn(e, s, origin);
    if (e.prewarm && e.loop) {
        // Run one longest lifetime ahead, so the effect starts in full swing.
        const float span = std::min(10.0f, std::max(e.lifetime.x, e.lifetime.y));
        constexpr float kStep = 1.0f / 30.0f;
        for (float t = 0.0f; t < span; t += kStep) step(e, s, origin, kStep);
    }
}

float mix(float a, float b, float t) { return a + (b - a) * t; }
math::vec4 mix(math::vec4 a, math::vec4 b, float t) { return a + (b - a) * t; }

} // namespace

math::vec4 particleColor(const ParticleEmitter2D& e, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    if (!e.useMiddle) return mix(e.startColor, e.endColor, t);
    const float m = std::clamp(e.middleAt, 0.0f, 1.0f);
    if (t <= m) return m > 0.0f ? mix(e.startColor, e.middleColor, t / m) : e.middleColor;
    return m < 1.0f ? mix(e.middleColor, e.endColor, (t - m) / (1.0f - m)) : e.middleColor;
}

float particleSize(const ParticleEmitter2D& e, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    if (!e.useMiddle) return mix(e.startSize, e.endSize, t);
    const float m = std::clamp(e.middleAt, 0.0f, 1.0f);
    if (t <= m) return m > 0.0f ? mix(e.startSize, e.middleSize, t / m) : e.middleSize;
    return m < 1.0f ? mix(e.middleSize, e.endSize, (t - m) / (1.0f - m)) : e.middleSize;
}

ParticlePose particlePose(const ParticleEmitter2D& e, const Particle2D& p, const ParticleOrigin& origin) {
    ParticlePose pose;
    pose.scale = origin.scale;
    vec2 velocity = p.velocity;
    if (isLocal(e)) {
        pose.center = origin.position + rotate({p.position.x * origin.scale.x, p.position.y * origin.scale.y}, origin.angle);
        velocity = rotate({velocity.x * origin.scale.x, velocity.y * origin.scale.y}, origin.angle);
        pose.rotation = p.angle + origin.angle;
    } else {
        pose.center = p.position;
        pose.rotation = p.angle;
    }
    if (e.alignToDirection && (velocity.x != 0.0f || velocity.y != 0.0f))
        pose.rotation = std::atan2(velocity.y, velocity.x) - math::kPi * 0.5f; // its top points along the motion
    return pose;
}

void updateParticles(const ParticleEmitter2D& emitter, ParticleState& state, const ParticleOrigin& origin, float dt) {
    if (!state.started) start(emitter, state, origin);
    if (dt > 0.0f) step(emitter, state, origin, std::min(dt, 0.1f));
}

void restartParticles(const ParticleEmitter2D& emitter, ParticleState& state, const ParticleOrigin& origin) {
    start(emitter, state, origin);
}

void emitParticles(const ParticleEmitter2D& emitter, ParticleState& state, const ParticleOrigin& origin, i32 count) {
    if (!state.started) updateParticles(emitter, state, origin, 0.0f);
    for (i32 i = 0; i < count && static_cast<i32>(state.particles.size()) < maximum(emitter); ++i)
        spawn(emitter, state, origin);
    state.finished = false;
}

} // namespace ayana::scene
