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

void spawn(const ParticleEmitter2D& e, ParticleState& s, const ParticleOrigin& origin) {
    u64& r = s.random;
    Particle2D p;
    const vec2 offset{(random01(r) - 0.5f) * e.spawnArea.x, (random01(r) - 0.5f) * e.spawnArea.y};
    p.position = e.space == ParticleEmitter2D::ParticleSpace::World ? origin.position + offset : offset;
    const float angle =
        origin.angle + math::radians(e.direction + (random01(r) - 0.5f) * std::clamp(e.spread, 0.0f, 360.0f));
    const float speed = between(r, e.speed);
    p.velocity = {std::cos(angle) * speed, std::sin(angle) * speed};
    p.life = std::max(0.01f, between(r, e.lifetime));
    const u32 frames = static_cast<u32>(std::max(1, e.columns) * std::max(1, e.rows));
    p.frame = nextRandom(r) % frames;
    s.particles.push_back(p);
}

void advance(const ParticleEmitter2D& e, Particle2D& p, float dt) {
    p.velocity = p.velocity + e.gravity * dt;
    if (e.drag > 0.0f) p.velocity = p.velocity * (1.0f / (1.0f + e.drag * dt));
    p.position = p.position + p.velocity * dt;
}

void step(const ParticleEmitter2D& e, ParticleState& s, const ParticleOrigin& origin, float dt) {
    // Age and move, keeping the order (it's the draw order).
    usize kept = 0;
    for (Particle2D& p : s.particles) {
        p.age += dt;
        if (p.age >= p.life) continue;
        advance(e, p, dt);
        s.particles[kept++] = p;
    }
    s.particles.resize(kept);
    if (!e.emitting) {
        s.pending = 0.0f;
        s.burstTimer = 0.0f;
        return;
    }

    const auto room = [&] { return static_cast<i32>(s.particles.size()) < maximum(e); };
    if (e.burst > 0 && e.burstInterval > 0.0f) {
        s.burstTimer += dt;
        if (s.burstTimer >= e.burstInterval) {
            s.burstTimer = std::fmod(s.burstTimer, e.burstInterval);
            for (i32 i = 0; i < e.burst && room(); ++i) spawn(e, s, origin);
        }
    }
    if (e.rate > 0.0f) {
        s.pending += e.rate * dt;
        while (s.pending >= 1.0f) {
            s.pending -= 1.0f;
            if (!room()) continue; // what doesn't fit is skipped, not saved up
            // Spread this step's particles over the step, so a long step doesn't emit in clumps.
            spawn(e, s, origin);
            const float early = std::min(dt, s.pending / e.rate);
            s.particles.back().age = early;
            advance(e, s.particles.back(), early);
        }
    }
}

void start(const ParticleEmitter2D& e, ParticleState& s, const ParticleOrigin& origin) {
    s = {};
    s.started = true;
    s.random = seedFor(e.seed, origin.position);
}

} // namespace

void updateParticles(const ParticleEmitter2D& emitter, ParticleState& state, const ParticleOrigin& origin, float dt) {
    if (!state.started) {
        start(emitter, state, origin);
        if (emitter.emitting)
            for (i32 i = 0; i < std::min(emitter.burst, maximum(emitter)); ++i) spawn(emitter, state, origin);
        if (emitter.prewarm) {
            // Run one longest lifetime ahead, so the effect starts in full swing.
            const float span = std::min(10.0f, std::max(emitter.lifetime.x, emitter.lifetime.y));
            constexpr float kStep = 1.0f / 30.0f;
            for (float t = 0.0f; t < span; t += kStep) step(emitter, state, origin, kStep);
        }
    }
    if (dt > 0.0f) step(emitter, state, origin, std::min(dt, 0.1f));
}

void emitParticles(const ParticleEmitter2D& emitter, ParticleState& state, const ParticleOrigin& origin, i32 count) {
    if (!state.started) updateParticles(emitter, state, origin, 0.0f);
    for (i32 i = 0; i < count && static_cast<i32>(state.particles.size()) < maximum(emitter); ++i)
        spawn(emitter, state, origin);
}

} // namespace ayana::scene
