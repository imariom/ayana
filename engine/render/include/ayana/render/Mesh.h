#pragma once

#include "ayana/assets/Model.h"
#include "ayana/math/Math.h"
#include "ayana/rhi/Device.h"

#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace ayana::render {

struct Vertex {
    math::vec3 position;
    math::vec3 normal;
    math::vec2 uv;
};
static_assert(sizeof(Vertex) == 32);

// What a mesh has besides its vertices (D-237). Each is a buffer of its own, so a pass reads only what it needs: shadows
// and plain materials take the vertices alone.
enum class VertexStreams : u8 {
    None = 0,
    Tangents = 1 << 0, // vec4: xyz, and the bitangent's side (assets::ModelMesh::tangents)
    Skin = 1 << 1,     // assets::SkinVertex
    Colors = 1 << 2,   // four u16, linear (assets::ModelMesh::colors)
};
constexpr VertexStreams operator|(VertexStreams a, VertexStreams b) { return static_cast<VertexStreams>(static_cast<u8>(a) | static_cast<u8>(b)); }
constexpr bool has(VertexStreams all, VertexStreams one) { return (static_cast<u8>(all) & static_cast<u8>(one)) == static_cast<u8>(one); }

// What a pipeline that reads these streams declares. Locations: 0 position, 1 normal, 2 uv, 3 tangent, 4 joints,
// 5 weights, 6 color, whichever are there.
struct VertexInput {
    std::vector<rhi::VertexAttribute> attributes;
    std::vector<rhi::VertexBufferLayout> buffers;
};
VertexInput vertexInput(VertexStreams streams);

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<math::vec4> tangents; // one for each vertex
    std::vector<u16> indices;
    std::vector<assets::ModelLevel> levels; // simpler versions, of the same vertices
};

// Unit cube centered at the origin (24 vertices, flat normals, CCW faces).
MeshData makeCube(float halfExtent = 0.5f);
// UV sphere centered at the origin.
MeshData makeSphere(float radius = 0.5f, u32 segments = 48, u32 rings = 24);
// A square of 1 x 1 in the XY plane, facing +Z, with v going down as a picture's (a lit sprite in 3D, D-280).
MeshData makeQuad();
// The same lying down, facing up: a floor.
MeshData makePlane();
// Standing on their end around the middle, one unit across. The cylinder and the cone are one unit high, the capsule two, as
// a Collider 3D's capsule is.
MeshData makeCylinder(u32 segments = 48);
MeshData makeCapsule(u32 segments = 48, u32 rings = 12);
MeshData makeCone(u32 segments = 48);

enum class MeshId : u32;
// A built-in mesh's shape, made once: to draw, pick and collide with. The rock's is a simple one (rockShape). None: empty.
const MeshData& shapeOf(MeshId id);

// A part of the index buffer: the mesh itself, or a simpler version of it (TODO 3.10).
struct MeshLevel {
    u32 firstIndex = 0, indexCount = 0;
    float error = 0.0f; // how far off it is, in the mesh's units
};

struct GpuMesh {
    rhi::BufferHandle vertexBuffer;
    rhi::BufferHandle tangentBuffer, skinBuffer, colorBuffer; // null: the mesh doesn't have them
    rhi::BufferHandle indexBuffer;
    u32 vertexCount = 0;
    u32 indexCount = 0;
    rhi::IndexType indexType = rhi::IndexType::U16;
    bool moving = false; // its vertices are written again and again (a cloth's)
    std::vector<MeshLevel> levels; // the simpler ones
    // The simplest that's off by `error` at most: 0 is the mesh itself.
    u32 levelFor(float error) const;
    MeshLevel level(u32 i) const { return i == 0 ? MeshLevel{0, indexCount, 0.0f} : levels[i - 1]; }
    math::vec3 boundsMin{}, boundsMax{}; // of its vertices, as they are: skinning can move them out
    std::shared_ptr<const assets::VirtualSource> clusters; // virtualized geometry (D-362): the scene pass draws these in its place, where it can
    VertexStreams streams() const {
        return (tangentBuffer ? VertexStreams::Tangents : VertexStreams::None) | (skinBuffer ? VertexStreams::Skin : VertexStreams::None) |
               (colorBuffer ? VertexStreams::Colors : VertexStreams::None);
    }
};

// A mesh that can change shape (morph targets, D-454), as the renderer makes the changed one for each object that shows it.
struct MeshMorph {
    struct Moved {
        u32 at = 0; // in `touched`
        math::vec3 position{}, normal{};
    };
    struct Change {
        u32 shape = 0; // of the model's
        std::vector<Moved> moved;
    };
    std::vector<Vertex> vertices; // as made
    std::vector<u32> touched;     // those that some shape moves
    std::vector<Change> changes;
    math::vec3 restMin{1e30f}, restMax{-1e30f}; // around the others

    static std::shared_ptr<const MeshMorph> of(const assets::ModelMesh& mesh); // null: it has no shapes
    bool shownBy(std::span<const float> shapes) const; // whether these change it
    // Writes the vertices that move into `out`, which has all the others already, and makes the box go around them.
    void write(std::span<const float> shapes, Vertex* out, math::vec3& low, math::vec3& high) const;
};

// What else a mesh's buffers are used for, where the device traces rays (D-385): its triangles are read, and rays are traced through them.
rhi::BufferUsage tracedUsage(const rhi::Device& device);

GpuMesh uploadMesh(rhi::Device& device, const MeshData& data, std::string_view name);
// 32-bit indices (imported models). `tangents`, `skin` and `colors`: empty, or one for each vertex.
GpuMesh uploadMesh(rhi::Device& device, std::span<const Vertex> vertices, std::span<const u32> indices, std::string_view name,
                   std::span<const math::vec4> tangents = {}, std::span<const assets::SkinVertex> skin = {},
                   std::span<const std::array<u16, 4>> colors = {}, std::span<const assets::ModelLevel> levels = {});
// The buffers for a pipeline made with vertexInput(streams). The mesh must have them.
void bindVertices(rhi::CommandList& cmd, const GpuMesh& mesh, VertexStreams streams);
void destroyMesh(rhi::Device& device, GpuMesh& mesh);

} // namespace ayana::render
