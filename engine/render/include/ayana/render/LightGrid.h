#pragma once

#include "ayana/render/Camera.h"
#include "ayana/render/RenderWorld.h"

#include <span>
#include <vector>

namespace ayana::render {

// Which point and spot lights reach each part of a view, so that a pixel looks only at those near it (TODO 2.4). The view is
// cut into tiles across the picture and slices away from the camera. shaders/mesh_pbr.slang finds its cell the same way.
struct LightGrid {
    static constexpr u32 kTilesX = 16, kTilesY = 9, kSlices = 24, kCells = kTilesX * kTilesY * kSlices;
    static constexpr u32 kMaxLights = 256; // in a view
    static constexpr u32 kMaxInCell = 255;

    // One number for each cell: where its list starts in here, times 256, plus how long it is. The lists come after them.
    std::vector<u32> cells;
    // The slice of a depth z (from the camera along its view): 0 before `start`, else 1 + floor(log(z / start) * scale).
    float start = 0.5f, scale = 1.0f;

    void build(std::span<const LocalLight> lights, const Camera& camera, float aspect);
    void buildAround(std::span<const math::vec4> spheres, const Camera& camera, float aspect); // of anything: where, and how far it reaches (decals, D-360)
    u32 sliceOf(float depth) const;
    // The lights of the cell at a place in the picture (0 to 1, down) and a depth.
    std::span<const u32> lightsAt(float x, float y, float depth) const;
};

} // namespace ayana::render
