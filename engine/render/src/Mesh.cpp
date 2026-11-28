#include "ayana/render/Mesh.h"

#include <cmath>

namespace ayana::render {

using math::vec2;
using math::vec3;

MeshData makeCube(float h) {
    MeshData m;
    struct Face {
        vec3 n, u, v; // normal and the two in-plane axes (u x v = n)
    };
    const Face faces[6] = {
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},  {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}},  {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},   {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
    };
    for (const Face& f : faces) {
        const auto base = static_cast<u16>(m.vertices.size());
        const vec3 c = f.n * h;
        m.vertices.push_back({c - f.u * h - f.v * h, f.n, vec2{0, 1}});
        m.vertices.push_back({c + f.u * h - f.v * h, f.n, vec2{1, 1}});
        m.vertices.push_back({c + f.u * h + f.v * h, f.n, vec2{1, 0}});
        m.vertices.push_back({c - f.u * h + f.v * h, f.n, vec2{0, 0}});
        for (int i : {0, 1, 2, 0, 2, 3}) m.indices.push_back(static_cast<u16>(base + i));
    }
    return m;
}

MeshData makeSphere(float radius, u32 segments, u32 rings) {
    MeshData m;
    for (u32 r = 0; r <= rings; ++r) {
        const float v = static_cast<float>(r) / static_cast<float>(rings);
        const float phi = v * math::kPi;
        for (u32 sgm = 0; sgm <= segments; ++sgm) {
            const float u = static_cast<float>(sgm) / static_cast<float>(segments);
            const float theta = u * math::kTwoPi;
            const vec3 n{std::sin(phi) * std::cos(theta), std::cos(phi), -std::sin(phi) * std::sin(theta)};
            m.vertices.push_back({n * radius, n, vec2{u, v}});
        }
    }
    const u32 stride = segments + 1;
    for (u32 r = 0; r < rings; ++r) {
        for (u32 sgm = 0; sgm < segments; ++sgm) {
            const auto a = static_cast<u16>(r * stride + sgm);
            const auto b = static_cast<u16>((r + 1) * stride + sgm);
            const auto c = static_cast<u16>(a + 1);
            const auto d = static_cast<u16>(b + 1);
            for (u16 i : {a, b, c, c, b, d}) m.indices.push_back(i);
        }
    }
    return m;
}

GpuMesh uploadMesh(rhi::Device& device, const MeshData& data, std::string_view name) {
    GpuMesh g;
    g.vertexBuffer = device.createBuffer({.size = data.vertices.size() * sizeof(Vertex),
                                          .usage = rhi::BufferUsage::Vertex,
                                          .memory = rhi::MemoryType::GpuOnly,
                                          .initialData = data.vertices.data(),
                                          .debugName = name});
    g.indexBuffer = device.createBuffer({.size = data.indices.size() * sizeof(u16),
                                         .usage = rhi::BufferUsage::Index,
                                         .memory = rhi::MemoryType::GpuOnly,
                                         .initialData = data.indices.data(),
                                         .debugName = name});
    g.indexCount = static_cast<u32>(data.indices.size());
    return g;
}

GpuMesh uploadMesh(rhi::Device& device, std::span<const Vertex> vertices, std::span<const u32> indices,
                   std::string_view name) {
    GpuMesh g;
    g.vertexBuffer = device.createBuffer({.size = vertices.size_bytes(),
                                          .usage = rhi::BufferUsage::Vertex,
                                          .memory = rhi::MemoryType::GpuOnly,
                                          .initialData = vertices.data(),
                                          .debugName = name});
    g.indexBuffer = device.createBuffer({.size = indices.size_bytes(),
                                         .usage = rhi::BufferUsage::Index,
                                         .memory = rhi::MemoryType::GpuOnly,
                                         .initialData = indices.data(),
                                         .debugName = name});
    g.indexCount = static_cast<u32>(indices.size());
    g.indexType = rhi::IndexType::U32;
    return g;
}

void destroyMesh(rhi::Device& device, GpuMesh& mesh) {
    if (mesh.vertexBuffer) device.destroy(mesh.vertexBuffer);
    if (mesh.indexBuffer) device.destroy(mesh.indexBuffer);
    mesh = {};
}

} // namespace ayana::render
