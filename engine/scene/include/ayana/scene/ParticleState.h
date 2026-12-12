#pragma once

#include "ayana/math/Math.h"

#include <vector>

namespace ayana::scene {

// One live particle of a Particle Emitter 2D.
struct Particle2D {
    math::vec2 position{}; // world units; relative to the emitter in local space
    math::vec2 velocity{};
    float age = 0.0f;
    float life = 1.0f;
    u32 frame = 0; // the sheet frame, when frames are picked at random
    float angle = 0.0f; // radians
    float spin = 0.0f;  // radians per second
};

// An emitter's runtime state. It isn't reflected: it's never saved and editing it is never an undo step.
struct ParticleState {
    std::vector<Particle2D> particles; // oldest first
    u64 random = 0;                    // PCG32 state
    float pending = 0.0f;              // fraction of the next particle due from the rate
    float burstTimer = 0.0f;           // time to the next repeated burst
    float elapsed = 0.0f;              // seconds since it started (one-shot emitters stop at their duration)
    bool started = false;
    bool finished = false;             // a one-shot emitter whose last particle is gone
};

} // namespace ayana::scene
