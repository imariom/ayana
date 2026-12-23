#pragma once

// The built-in rock (MeshId::Rock), a mesh large enough to need virtualized geometry (TODO 4.14, D-289). The clusters
// themselves are in ayana/assets/VirtualMesh.h.

#include "ayana/assets/VirtualMesh.h"
#include "ayana/render/Mesh.h"

#include <vector>

namespace ayana::render {

using VirtualMeshData = assets::VirtualMesh;
using assets::cutAt;

// More than MeshData's 16-bit indices can number.
struct LargeMesh {
    std::vector<Vertex> vertices;
    std::vector<u32> indices;
};

VirtualMeshData buildVirtualMesh(const LargeMesh& mesh); // by its shape alone

// A rough, detailed rock (an icosphere pushed in and out by noise) of 20 x 4^subdivisions triangles: 8 gives 1.3
// million. For the virtualized geometry's samples and tests, as a model that size doesn't belong in the repository.
LargeMesh makeRock(u32 subdivisions, u32 seed = 1);

// The rock's shape in 1280 triangles (makeRock(3)): for what needs its form, not its detail: picking, outlines, colliders.
const MeshData& rockShape();

} // namespace ayana::render
