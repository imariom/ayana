#pragma once

#include "ayana/render/Camera.h"

#include <vector>

namespace ayana::render {

inline constexpr u32 kMaxCascades = 4;

// A part of the view with a shadow map of its own: near the camera they're small, so their shadows are sharp.
struct Cascade {
    math::mat4 viewProj; // the sun's: orthographic, reverse-Z
    float texel = 0.0f;  // how large one of the map's pixels is in the world
};

// Splits what `camera` sees, up to `distance`, into `count` cascades for a sun shining along `direction`. Their maps are
// `resolution` pixels wide. `casters`: how far towards the sun anything that casts a shadow reaches, measured from the
// origin along the way to the sun.
//
// A cascade's size depends only on the lens, and it moves in whole pixels of its map. So shadows keep still while the camera
// moves and turns.
std::vector<Cascade> fitCascades(const Camera& camera, float aspect, math::vec3 direction, u32 count, float distance,
                                 u32 resolution, float casters);

} // namespace ayana::render
