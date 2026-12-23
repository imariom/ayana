#pragma once

// Virtualized geometry (TODO 4.14 and 5.11, D-289 and D-362): a mesh as clusters of up to 128 triangles in a hierarchy of
// simplified groups (meshoptimizer's clusterlod), so the GPU draws each part of it at the detail its pixels need. Levels
// are counted from the full mesh (0) to the simplest; each cluster knows its group's error and that of the group it was
// simplified from, which is all that choosing it takes, so the choice can't leave cracks.
//
// The geometry lies the simplest level first: what a level needs is what comes before it and its own part, so a view that
// comes nearer only reads on.

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"

#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ayana::assets {

struct ModelMesh;

// A vertex as the GPU reads it: 32 bytes. Its tangent isn't here: the shader has it from the picture.
struct VirtualVertex {
    math::vec3 position;
    u32 normal = 0; // folded onto a square (octahedral), 16 bits each way
    math::vec2 uv;
    std::array<u16, 4> color{65535, 65535, 65535, 65535};
};
static_assert(sizeof(VirtualVertex) == 32);

struct VirtualMesh {
    struct Cluster {
        math::vec4 group;   // the sphere its group's error is seen from, in the mesh's space
        math::vec4 refined; // the same for the group it was simplified from; radius < 0: none (the full mesh's own)
        math::vec4 bounds;  // around its triangles, for culling
        math::vec4 errors;  // x its group's, y the group it was made from (in mesh units; never simplified further: huge)
        u32 firstIndex = 0, triangles = 0, level = 0, pad = 0; // level: its group's depth
    }; // 80 bytes, as virtual_geometry.slang's
    struct Level {
        u32 firstCluster = 0, clusterCount = 0;
        u32 firstIndex = 0, indexCount = 0;
        u32 firstVertex = 0, vertexCount = 0; // those that no simpler level has
        float largestError = 0.0f;  // of its groups: how far it's ever needed
        float smallestRefined = 0.0f; // of the groups it was made from: how near it's ever enough
    };
    std::vector<Cluster> clusters; // by level, the full mesh's first; those never simplified further all with the last level
    std::vector<Level> levels;
    math::vec3 boxMin{}, boxMax{};
    u64 sourceTriangles = 0;
    // The geometry, the simplest level's first.
    std::vector<VirtualVertex> vertices;
    std::vector<u32> indices;
};
static_assert(sizeof(VirtualMesh::Cluster) == 80);

// Builds the hierarchy (a second or more for a million triangles: on a worker thread). With `looks`, normals, colors and the seams
// of its texture count when it's simplified, besides the shape.
VirtualMesh buildVirtualMesh(const ModelMesh& mesh, bool looks = true);

// The mesh as one level of detail: the clusters whose surface is within `error` of the full mesh's, where their simpler
// group's isn't (no cracks between them).
std::vector<u32> cutAt(const VirtualMesh& mesh, float error);

// A virtual mesh to draw: all but the geometry, which is read as it's needed.
struct VirtualSource {
    std::vector<VirtualMesh::Cluster> clusters;
    std::vector<VirtualMesh::Level> levels;
    math::vec3 boxMin{}, boxMax{};
    u64 sourceTriangles = 0;
    u32 vertexCount = 0, indexCount = 0;
    // The geometry in parts of a few megabytes at most, in the order they're needed.
    struct Piece {
        u64 from = 0; // in the file
        u32 bytes = 0;
        u32 level = 0;
        u32 indices = 0; // 1: indices, 0: vertices
        u32 first = 0;   // which vertex or index it begins with
        std::array<char, 32> hash{};
    };
    static_assert(sizeof(Piece) == 56);
    std::vector<Piece> pieces;
    std::filesystem::path file; // where the pieces are; empty: in `bytes`
    std::vector<u8> bytes;

    // Any thread. Nullopt: the file is gone or damaged.
    std::optional<std::vector<u8>> read(const Piece& piece) const;
};

// Splits it into pieces, in memory.
VirtualSource sourceOf(VirtualMesh&& mesh);

// What draws `mesh` the usual way in its clusters' place (shadows, the early depth, see-through materials, picking and
// colliders): `mesh` with no more than a sixteenth of its triangles, or 20,000 if that's more, and simpler levels.
void makeOrdinary(ModelMesh& mesh, const VirtualMesh& from);

// A mesh of fewer triangles gains nothing.
constexpr usize kFewestVirtualTriangles = 5000;

u32 foldNormal(math::vec3 n);
math::vec3 unfoldNormal(u32 folded); // as mesh_pbr.slang does

} // namespace ayana::assets
