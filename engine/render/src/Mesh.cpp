#include "ayana/render/Mesh.h"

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

void destroyMesh(rhi::Device& device, GpuMesh& mesh) {
    if (mesh.vertexBuffer) device.destroy(mesh.vertexBuffer);
    if (mesh.indexBuffer) device.destroy(mesh.indexBuffer);
    mesh = {};
}

} // namespace ayana::render
