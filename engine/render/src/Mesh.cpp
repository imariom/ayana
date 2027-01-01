#include "ayana/render/Mesh.h"

#include "ayana/render/RenderWorld.h"
#include "ayana/render/VirtualMesh.h"

#include "ayana/core/Assert.h"

#include <algorithm>
#include <cmath>
#include <cstring>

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
        m.tangents.insert(m.tangents.end(), 4, math::vec4(f.u, 1.0f));
        for (int i : {0, 1, 2, 0, 2, 3}) m.indices.push_back(static_cast<u16>(base + i));
    }
    return m;
}

MeshData makeQuad() {
    MeshData m;
    m.vertices = {{{-0.5f, -0.5f, 0}, {0, 0, 1}, {0, 1}}, {{0.5f, -0.5f, 0}, {0, 0, 1}, {1, 1}},
                  {{0.5f, 0.5f, 0}, {0, 0, 1}, {1, 0}},   {{-0.5f, 0.5f, 0}, {0, 0, 1}, {0, 0}}};
    m.tangents.assign(4, math::vec4(1, 0, 0, 1));
    m.indices = {0, 1, 2, 0, 2, 3};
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
            m.tangents.push_back({-std::sin(theta), 0.0f, -std::cos(theta), 1.0f});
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

MeshData makePlane() {
    MeshData m;
    m.vertices = {{{-0.5f, 0, 0.5f}, {0, 1, 0}, {0, 1}}, {{0.5f, 0, 0.5f}, {0, 1, 0}, {1, 1}},
                  {{0.5f, 0, -0.5f}, {0, 1, 0}, {1, 0}}, {{-0.5f, 0, -0.5f}, {0, 1, 0}, {0, 0}}};
    m.tangents.assign(4, math::vec4(1, 0, 0, 1));
    m.indices = {0, 1, 2, 0, 2, 3};
    return m;
}

namespace {

struct ProfilePoint {
    float radius, y;       // how far from the axis, and how high
    float outward, upward; // its normal
    float v = 0.0f;
};

// A surface turned around the Y axis. `strips`: profiles from top to bottom; points are shared within one, not between them,
// so an edge between two is sharp. A flat strip (a cap) has its picture laid on it, not wrapped around.
MeshData turned(const std::vector<std::vector<ProfilePoint>>& strips, u32 segments) {
    MeshData m;
    for (const std::vector<ProfilePoint>& strip : strips) {
        const bool cap = strip.front().outward == 0.0f && strip.back().outward == 0.0f;
        const auto base = static_cast<u32>(m.vertices.size());
        for (const ProfilePoint& p : strip)
            for (u32 i = 0; i <= segments; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(segments), angle = u * math::kTwoPi;
                const float x = std::cos(angle), z = -std::sin(angle);
                const vec3 at{x * p.radius, p.y, z * p.radius};
                m.vertices.push_back({at, {x * p.outward, p.upward, z * p.outward}, cap ? vec2{at.x + 0.5f, at.z * p.upward + 0.5f} : vec2{u, p.v}});
                m.tangents.push_back(cap ? math::vec4(1, 0, 0, 1) : math::vec4(-std::sin(angle), 0.0f, -std::cos(angle), 1.0f));
            }
        const u32 stride = segments + 1;
        for (u32 r = 0; r + 1 < strip.size(); ++r)
            for (u32 i = 0; i < segments; ++i) {
                const u32 a = base + r * stride + i, b = a + stride, c = a + 1, d = b + 1;
                if (strip[r].radius > 0.0f)
                    for (const u32 k : {a, b, c}) m.indices.push_back(static_cast<u16>(k));
                if (strip[r + 1].radius > 0.0f)
                    for (const u32 k : {c, b, d}) m.indices.push_back(static_cast<u16>(k));
            }
    }
    return m;
}

} // namespace

MeshData makeCylinder(u32 segments) {
    return turned({{{0, 0.5f, 0, 1}, {0.5f, 0.5f, 0, 1}}, {{0.5f, 0.5f, 1, 0, 0}, {0.5f, -0.5f, 1, 0, 1}}, {{0.5f, -0.5f, 0, -1}, {0, -0.5f, 0, -1}}}, segments);
}

MeshData makeCapsule(u32 segments, u32 rings) {
    std::vector<ProfilePoint> side;
    for (const float middle : {0.5f, -0.5f})
        for (u32 r = 0; r <= rings; ++r) {
            const float phi = (static_cast<float>(r) / static_cast<float>(rings) + (middle < 0.0f ? 1.0f : 0.0f)) * math::kPi * 0.5f;
            const float out = std::max(std::sin(phi), 0.0f), up = std::cos(phi);
            const bool pole = (middle > 0.0f && r == 0) || (middle < 0.0f && r == rings);
            side.push_back({pole ? 0.0f : out * 0.5f, middle + up * 0.5f, out, up, (1.0f - (middle + up * 0.5f)) * 0.5f});
        }
    return turned({side}, segments);
}

MeshData makeCone(u32 segments) {
    const float out = 1.0f / std::sqrt(1.25f), up = 0.5f / std::sqrt(1.25f); // square to its side
    return turned({{{0, 0.5f, out, up, 0}, {0.5f, -0.5f, out, up, 1}}, {{0.5f, -0.5f, 0, -1}, {0, -0.5f, 0, -1}}}, segments);
}

const MeshData& shapeOf(MeshId id) {
    static const MeshData none, cube = makeCube(), sphere = makeSphere(), quad = makeQuad(), plane = makePlane(), cylinder = makeCylinder(), capsule = makeCapsule(),
                              cone = makeCone();
    switch (id) {
    case MeshId::None: return none;
    case MeshId::Cube: return cube;
    case MeshId::Sphere: return sphere;
    case MeshId::Quad: return quad;
    case MeshId::Rock: return rockShape();
    case MeshId::Plane: return plane;
    case MeshId::Cylinder: return cylinder;
    case MeshId::Capsule: return capsule;
    case MeshId::Cone: return cone;
    }
    return none;
}

VertexInput vertexInput(VertexStreams streams) {
    VertexInput in;
    in.buffers.push_back({sizeof(Vertex), false});
    in.attributes = {{0, 0, rhi::Format::RGB32Float, offsetof(Vertex, position)},
                     {1, 0, rhi::Format::RGB32Float, offsetof(Vertex, normal)},
                     {2, 0, rhi::Format::RG32Float, offsetof(Vertex, uv)}};
    if (has(streams, VertexStreams::Tangents)) {
        in.attributes.push_back({3, static_cast<u32>(in.buffers.size()), rhi::Format::RGBA32Float, 0});
        in.buffers.push_back({sizeof(math::vec4), false});
    }
    if (has(streams, VertexStreams::Skin)) {
        const auto slot = static_cast<u32>(in.buffers.size());
        in.attributes.push_back({4, slot, rhi::Format::RGBA16Uint, offsetof(assets::SkinVertex, joints)});
        in.attributes.push_back({5, slot, rhi::Format::RGBA16Unorm, offsetof(assets::SkinVertex, weights)});
        in.buffers.push_back({sizeof(assets::SkinVertex), false});
    }
    if (has(streams, VertexStreams::Colors)) {
        in.attributes.push_back({6, static_cast<u32>(in.buffers.size()), rhi::Format::RGBA16Unorm, 0});
        in.buffers.push_back({sizeof(std::array<u16, 4>), false});
    }
    return in;
}

void bindVertices(rhi::CommandList& cmd, const GpuMesh& mesh, VertexStreams streams) {
    u32 slot = 0;
    cmd.setVertexBuffer(slot++, mesh.vertexBuffer);
    if (has(streams, VertexStreams::Tangents)) cmd.setVertexBuffer(slot++, mesh.tangentBuffer);
    if (has(streams, VertexStreams::Skin)) cmd.setVertexBuffer(slot++, mesh.skinBuffer);
    if (has(streams, VertexStreams::Colors)) cmd.setVertexBuffer(slot++, mesh.colorBuffer);
}

rhi::BufferUsage tracedUsage(const rhi::Device& device) {
    return device.info().rayQueries ? rhi::BufferUsage::Storage | rhi::BufferUsage::Rays : rhi::BufferUsage::None;
}

namespace {

// A buffer that never changes, or none for no data.
template <typename T>
rhi::BufferHandle upload(rhi::Device& device, std::span<const T> data, rhi::BufferUsage usage, std::string_view name) {
    if (data.empty()) return {};
    return device.createBuffer(
        {.size = data.size_bytes(), .usage = usage | tracedUsage(device), .memory = rhi::MemoryType::GpuOnly, .initialData = data.data(), .debugName = name});
}

template <typename Index>
GpuMesh uploadStreams(rhi::Device& device, std::span<const Vertex> vertices, std::span<const Index> indices,
                      std::span<const math::vec4> tangents, std::span<const assets::SkinVertex> skin,
                      std::span<const std::array<u16, 4>> colors, std::string_view name) {
    AYANA_VERIFY((tangents.empty() || tangents.size() == vertices.size()) && (skin.empty() || skin.size() == vertices.size()) &&
                     (colors.empty() || colors.size() == vertices.size()),
                 "a vertex stream has one entry for each vertex");
    GpuMesh g;
    g.vertexBuffer = upload(device, vertices, rhi::BufferUsage::Vertex, name);
    g.tangentBuffer = upload(device, tangents, rhi::BufferUsage::Vertex, name);
    g.skinBuffer = upload(device, skin, rhi::BufferUsage::Vertex, name);
    g.colorBuffer = upload(device, colors, rhi::BufferUsage::Vertex, name);
    if (sizeof(Index) == 2 && indices.size() % 2 == 1) { // whole words, as a shader may read them
        std::vector<Index> even(indices.begin(), indices.end());
        even.push_back(0);
        g.indexBuffer = upload(device, std::span<const Index>(even), rhi::BufferUsage::Index, name);
    } else {
        g.indexBuffer = upload(device, indices, rhi::BufferUsage::Index, name);
    }
    g.vertexCount = static_cast<u32>(vertices.size());
    g.indexCount = static_cast<u32>(indices.size());
    g.indexType = sizeof(Index) == 2 ? rhi::IndexType::U16 : rhi::IndexType::U32;
    if (!vertices.empty()) g.boundsMin = g.boundsMax = vertices.front().position;
    for (const Vertex& v : vertices) {
        g.boundsMin = math::min(g.boundsMin, v.position);
        g.boundsMax = math::max(g.boundsMax, v.position);
    }
    return g;
}

} // namespace

GpuMesh uploadMesh(rhi::Device& device, const MeshData& data, std::string_view name) {
    if (!data.levels.empty()) return uploadMesh(device, data.vertices, std::vector<u32>(data.indices.begin(), data.indices.end()), name, data.tangents, {}, {}, data.levels);
    return uploadStreams<u16>(device, data.vertices, data.indices, data.tangents, {}, {}, name);
}

GpuMesh uploadMesh(rhi::Device& device, std::span<const Vertex> vertices, std::span<const u32> indices, std::string_view name,
                   std::span<const math::vec4> tangents, std::span<const assets::SkinVertex> skin,
                   std::span<const std::array<u16, 4>> colors, std::span<const assets::ModelLevel> levels) {
    if (levels.empty()) return uploadStreams<u32>(device, vertices, indices, tangents, skin, colors, name);
    std::vector<u32> all(indices.begin(), indices.end());
    std::vector<MeshLevel> parts;
    for (const assets::ModelLevel& l : levels) {
        parts.push_back({static_cast<u32>(all.size()), static_cast<u32>(l.indices.size()), l.error});
        all.insert(all.end(), l.indices.begin(), l.indices.end());
    }
    GpuMesh g = uploadStreams<u32>(device, vertices, all, tangents, skin, colors, name);
    g.indexCount = static_cast<u32>(indices.size());
    g.levels = std::move(parts);
    return g;
}

u32 GpuMesh::levelFor(float error) const {
    u32 best = 0;
    for (u32 i = 0; i < levels.size() && levels[i].error <= error; ++i) best = i + 1;
    return best;
}

std::shared_ptr<const MeshMorph> MeshMorph::of(const assets::ModelMesh& mesh) {
    if (mesh.changes.empty()) return nullptr;
    auto m = std::make_shared<MeshMorph>();
    m->vertices.resize(mesh.vertices.size());
    std::memcpy(m->vertices.data(), mesh.vertices.data(), m->vertices.size() * sizeof(Vertex));
    std::vector<i32> at(mesh.vertices.size(), -1);
    for (const assets::ShapeChange& change : mesh.changes) {
        Change& out = m->changes.emplace_back();
        out.shape = change.shape;
        out.moved.reserve(change.moved.size());
        for (const assets::ShapeChange::Moved& moved : change.moved) {
            if (moved.vertex >= at.size()) continue;
            i32& place = at[moved.vertex];
            if (place < 0) {
                place = static_cast<i32>(m->touched.size());
                m->touched.push_back(moved.vertex);
            }
            out.moved.push_back({static_cast<u32>(place), moved.position, moved.normal});
        }
    }
    for (usize i = 0; i < at.size(); ++i) {
        if (at[i] >= 0) continue;
        m->restMin = math::min(m->restMin, m->vertices[i].position);
        m->restMax = math::max(m->restMax, m->vertices[i].position);
    }
    return m;
}

bool MeshMorph::shownBy(std::span<const float> shapes) const {
    return std::ranges::any_of(changes, [&](const Change& c) { return c.shape < shapes.size() && shapes[c.shape] != 0.0f; });
}

void MeshMorph::write(std::span<const float> shapes, Vertex* out, math::vec3& low, math::vec3& high) const {
    std::vector<Vertex> now; // apart: what `out` points to is slow to read
    now.reserve(touched.size());
    for (const u32 i : touched) now.push_back(vertices[i]);
    for (const Change& c : changes) {
        const float much = c.shape < shapes.size() ? shapes[c.shape] : 0.0f;
        if (much == 0.0f) continue;
        for (const Moved& m : c.moved) {
            now[m.at].position += m.position * much;
            now[m.at].normal += m.normal * much;
        }
    }
    low = restMin;
    high = restMax;
    for (usize i = 0; i < now.size(); ++i) {
        const float length = math::length(now[i].normal);
        now[i].normal = length > 1e-6f ? now[i].normal / length : vertices[touched[i]].normal;
        low = math::min(low, now[i].position);
        high = math::max(high, now[i].position);
        out[touched[i]] = now[i];
    }
}

void destroyMesh(rhi::Device& device, GpuMesh& mesh) {
    for (const rhi::BufferHandle b : {mesh.vertexBuffer, mesh.tangentBuffer, mesh.skinBuffer, mesh.colorBuffer, mesh.indexBuffer})
        if (b) device.destroy(b);
    mesh = {};
}

} // namespace ayana::render
