#pragma once

#include <ayana/scene/Components.h>

#include <span>

// Starting points for a Particle Emitter 2D (D-139): built into the editor, using the plain particle square,
// so they work in any project. Applying one keeps the emitter's texture, sheet, seed, order and on/off switch.

namespace ayana::editor {

enum class ParticlePreset { Fire, Smoke, Sparks, Rain, Magic, Dust, Explosion };

std::span<const ParticlePreset> particlePresets();
const char* particlePresetName(ParticlePreset preset);

// Sets every look and motion setting of `emitter` to the preset's.
void applyParticlePreset(scene::ParticleEmitter2D& emitter, ParticlePreset preset);

// How many particles the emitter can have alive at once at most: rate x longest lifetime, plus a burst for each
// burst that can be alive at once. Max Particles below this makes the effect thinner (E7).
int particlesNeeded(const scene::ParticleEmitter2D& emitter);

} // namespace ayana::editor
