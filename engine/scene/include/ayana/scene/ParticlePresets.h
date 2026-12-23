#pragma once

#include <ayana/scene/Components.h>

#include <span>

// Starting points for a Particle Emitter 2D (D-139): the editor's Create > Effects and Start From, and the sample
// scenes (D-144). They use the plain particle square, so they work in any project. Applying one keeps the emitter's texture, sheet, seed, order and on/off switch.

namespace ayana::scene {

enum class ParticlePreset { Fire, Smoke, Sparks, Rain, Magic, Dust, Explosion };

std::span<const ParticlePreset> particlePresets();
const char* particlePresetName(ParticlePreset preset);

// Sets every look and motion setting of `emitter` to the preset's.
void applyParticlePreset(ParticleEmitter2D& emitter, ParticlePreset preset);
// The same for a 3D emitter (D-287): the 2D preset turned into 3D (its direction a cone, its gravity in the world), with
// the GPU's many more particles.
void applyParticlePreset(ParticleEmitter3D& emitter, ParticlePreset preset);

// How many particles the emitter can have alive at once at most: rate x longest lifetime, plus a burst for each
// burst that can be alive at once. Max Particles below this makes the effect thinner (E7).
int particlesNeeded(const ParticleEmitter2D& emitter);

} // namespace ayana::scene
