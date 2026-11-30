#pragma once

#include "ayana/scene/Components.h"

// CPU particle simulation for Particle Emitter 2D (D-088). Deterministic: each emitter has its own random
// generator, seeded from its seed and the place it starts at, and advances only by the time step it's given.
// Particles are visual: nothing in gameplay or physics reads them.

namespace ayana::scene {

inline constexpr i32 kMaxParticlesPerEmitter = 4096;

// Where the emitter is: its world position and z rotation (radians). The rotation turns the emission
// direction; the object's scale doesn't apply.
struct ParticleOrigin {
    math::vec2 position{};
    float angle = 0.0f;
};

// Advances the emitter by `dt` seconds: ages, moves and removes particles, then emits those that are due.
// The first call starts it (the first burst, and the prewarm).
void updateParticles(const ParticleEmitter2D& emitter, ParticleState& state, const ParticleOrigin& origin, float dt);

// Emits `count` particles now (up to the emitter's maximum), whether or not it's emitting.
void emitParticles(const ParticleEmitter2D& emitter, ParticleState& state, const ParticleOrigin& origin, i32 count);

} // namespace ayana::scene
