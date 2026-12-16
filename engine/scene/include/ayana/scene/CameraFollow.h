#pragma once

#include "ayana/math/Math.h"
#include "ayana/scene/Scene.h"

// Camera Follow 2D (TODO 1.8, D-218): moves 2D cameras after their targets.

namespace ayana::scene {

// One frame of `dt` seconds of game time, for a screen of this size in pixels with `density` pixels a point. Run it after
// scripts and physics have moved the targets.
void updateCameraFollow(Scene& scene, float dt, math::vec2 screenPixels, float density);

} // namespace ayana::scene
