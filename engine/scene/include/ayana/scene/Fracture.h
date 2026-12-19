#pragma once

// Destruction (TODO 4.18, D-293): a convex shape cut into pieces by Voronoi cells, once, before it's broken. Each piece
// is convex (the shape's cell around a random point inside it), so it's its own convex collider.

#include "ayana/math/Math.h"
#include "ayana/render/Mesh.h"

#include <span>
#include <vector>

namespace ayana::scene {

struct FracturePiece {
    render::MeshData mesh;          // flat-shaded, in the shape's own space
    std::vector<math::vec3> points; // its corners, for its convex collider
    math::vec3 center{};            // of its volume
    float volume = 0.0f;
};

struct Fracture {
    std::vector<FracturePiece> pieces;
    float volume = 0.0f; // of them all
};

// Cuts the convex hull of `points` into `pieces` pieces (fewer if it's too small to hold them), the same for the same seed.
Fracture fracture(std::span<const math::vec3> points, u32 pieces, u32 seed);

} // namespace ayana::scene
