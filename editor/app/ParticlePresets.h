#pragma once

// The particle presets live in the scene library, so sample scenes can use them too (D-144).
#include <ayana/scene/ParticlePresets.h>

namespace ayana::editor {

using scene::applyParticlePreset;
using scene::ParticlePreset;
using scene::particlePresetName;
using scene::particlePresets;
using scene::particlesNeeded;

} // namespace ayana::editor
