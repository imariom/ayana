#pragma once

// Virtualized geometry (TODO 4.14, D-289): a mesh as clusters of up to 128 triangles in a hierarchy of simplified groups
// (meshoptimizer's clusterlod), so the GPU draws each part of it at the detail its pixels need. Levels are counted from
// the full mesh (0) to the simplest; each cluster knows its group's error and that of the group it was simplified from,
// which is all that choosing it takes, so the choice can't leave cracks.

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/render/Mesh.h"

#include <span>
#include <vector>

namespace ayana::render {

struct VirtualMeshData {
    std::vector<float> vertices; // 8 floats each: position, normal, uv
    std::vector<u32> indices;    // every cluster's, by level, the full mesh's first
    struct Cluster {
        math::vec4 group;   // the sphere its group's error is seen from, in the mesh's space
        math::vec4 refined; // the same for the group it was simplified from; radius < 0: none (the full mesh's own)
        math::vec4 bounds;  // around its triangles, for culling
        math::vec4 errors;  // x its group's, y the group it was made from (in mesh units; never simplified further: huge)
        u32 firstIndex = 0, triangles = 0, level = 0, pad = 0; // level: its group's depth
    }; // 80 bytes, as virtual_geometry.slang's

    std::vector<Cluster> clusters; // by level; those never simplified further all with the last
    struct Level {
        u32 firstCluster = 0, clusterCount = 0;
        u32 firstIndex = 0, indexCount = 0;
        float largestError = 0.0f;  // of its groups: how far it's ever needed
        float smallestRefined = 0.0f; // of the groups it was made from: how near it's ever enough
    };
    std::vector<Level> levels;
    math::vec3 boxMin{}, boxMax{};
    u64 sourceTriangles = 0;
};
static_assert(sizeof(VirtualMeshData::Cluster) == 80);

// A mesh to virtualize: more than MeshData's 16-bit indices can number.
struct LargeMesh {
    std::vector<Vertex> vertices;
    std::vector<u32> indices;
};

// Builds the hierarchy (seconds for a million triangles: on a worker thread).
VirtualMeshData buildVirtualMesh(const LargeMesh& mesh);

// The mesh as one level of detail: the clusters whose surface is within `error` of the full mesh's, where their simpler
// group's isn't (no cracks between them). For what draws it as an ordinary mesh: shadows, the early depth.
std::vector<u32> cutAt(const VirtualMeshData& mesh, float error);

// A rough, detailed rock (an icosphere pushed in and out by noise) of 20 x 4^subdivisions triangles: 8 gives 1.3
// million. For the virtualized geometry's samples and tests, as a model that size doesn't belong in the repository.
LargeMesh makeRock(u32 subdivisions, u32 seed = 1);

// The rock's shape in 1280 triangles (makeRock(3)): for what needs its form, not its detail: picking, outlines, colliders.
const MeshData& rockShape();

} // namespace ayana::render
