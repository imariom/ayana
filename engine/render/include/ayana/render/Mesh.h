#pragma once

#include "ayana/math/Math.h"
#include "ayana/rhi/Device.h"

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

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<u16> indices;
};

// Unit cube centered at the origin (24 vertices, flat normals, CCW faces).
MeshData makeCube(float halfExtent = 0.5f);
// UV sphere centered at the origin.
MeshData makeSphere(float radius = 0.5f, u32 segments = 48, u32 rings = 24);

struct GpuMesh {
    rhi::BufferHandle vertexBuffer;
    rhi::BufferHandle indexBuffer;
    u32 indexCount = 0;
    rhi::IndexType indexType = rhi::IndexType::U16;
};

GpuMesh uploadMesh(rhi::Device& device, const MeshData& data, std::string_view name);
// 32-bit indices (imported models).
GpuMesh uploadMesh(rhi::Device& device, std::span<const Vertex> vertices, std::span<const u32> indices,
                   std::string_view name);
void destroyMesh(rhi::Device& device, GpuMesh& mesh);

} // namespace ayana::render
