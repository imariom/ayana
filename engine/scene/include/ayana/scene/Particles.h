#pragma once

#include "ayana/scene/Components.h"

// CPU particle simulation for Particle Emitter 2D (D-088). Deterministic: each emitter has its own random
// generator, seeded from its seed and the place it starts at, and advances only by the time step it's given.
// Particles are visual: nothing in gameplay or physics reads them.

namespace ayana::scene {

inline constexpr i32 kMaxParticlesPerEmitter = 4096;

// Where the emitter is: its world position, z rotation (radians) and scale. In world space the rotation and
// scale apply to particles as they're born; in local space particles live in the object's frame (D-138).
struct ParticleOrigin {
    math::vec2 position{};
    float angle = 0.0f;
    math::vec2 scale{1.0f, 1.0f};
};

// A particle's color and size at `t` (0 at birth, 1 at death), through the middle when the emitter uses one.
math::vec4 particleColor(const ParticleEmitter2D& emitter, float t);
float particleSize(const ParticleEmitter2D& emitter, float t);

// Where a particle is drawn, how much its size is scaled, and its turn (radians), for an emitter at `origin`:
// local particles turn and scale with the object; every particle's size follows the object's scale (D-138).
struct ParticlePose {
    math::vec2 center{};
    math::vec2 scale{1.0f, 1.0f};
    float rotation = 0.0f;
};
ParticlePose particlePose(const ParticleEmitter2D& emitter, const Particle2D& particle, const ParticleOrigin& origin);

// Starts the emitter again from nothing: its burst, its duration and its prewarm.
void restartParticles(const ParticleEmitter2D& emitter, ParticleState& state, const ParticleOrigin& origin);

// Advances the emitter by `dt` seconds: ages, moves and removes particles, then emits those that are due.
// The first call starts it (the first burst, and the prewarm).
void updateParticles(const ParticleEmitter2D& emitter, ParticleState& state, const ParticleOrigin& origin, float dt);

// Emits `count` particles now (up to the emitter's maximum), whether or not it's emitting.
void emitParticles(const ParticleEmitter2D& emitter, ParticleState& state, const ParticleOrigin& origin, i32 count);

} // namespace ayana::scene
