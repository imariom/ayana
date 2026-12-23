#include "ayana/render/VirtualMesh.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace ayana::render {

using namespace math;

VirtualMeshData buildVirtualMesh(const LargeMesh& mesh) {
    static_assert(sizeof(Vertex) == sizeof(assets::ModelVertex));
    assets::ModelMesh m;
    m.vertices.resize(mesh.vertices.size());
    std::memcpy(m.vertices.data(), mesh.vertices.data(), mesh.vertices.size() * sizeof(Vertex));
    m.indices = mesh.indices;
    return assets::buildVirtualMesh(m, false);
}

namespace {
float hash3(vec3 p, u32 seed) {
    const auto whole = [](float v) { return static_cast<u32>(static_cast<i32>(std::floor(v))); }; // through i32: below 0 too
    u32 h = whole(p.x) * 73856093u ^ whole(p.y) * 19349663u ^ whole(p.z) * 83492791u ^ seed * 2654435761u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xffffff) / static_cast<float>(0xffffff);
}
float noise(vec3 p, u32 seed) { // value noise, smooth between whole numbers
    const vec3 f{p.x - std::floor(p.x), p.y - std::floor(p.y), p.z - std::floor(p.z)};
    const vec3 s = f * f * (vec3(3.0f) - f * 2.0f);
    const auto at = [&](float x, float y, float z) { return hash3({std::floor(p.x) + x, std::floor(p.y) + y, std::floor(p.z) + z}, seed); };
    const auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
    return lerp(lerp(lerp(at(0, 0, 0), at(1, 0, 0), s.x), lerp(at(0, 1, 0), at(1, 1, 0), s.x), s.y),
                lerp(lerp(at(0, 0, 1), at(1, 0, 1), s.x), lerp(at(0, 1, 1), at(1, 1, 1), s.x), s.y), s.z);
}
} // namespace

LargeMesh makeRock(u32 subdivisions, u32 seed) {
    // An icosahedron, each triangle split in four `subdivisions` times, its points on the unit sphere.
    const float t = (1.0f + std::sqrt(5.0f)) / 2.0f;
    std::vector<vec3> points = {{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
    for (vec3& p : points) p = normalize(p);
    std::vector<u32> tris = {0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8,
                             3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
    for (u32 s = 0; s < subdivisions; ++s) {
        std::map<u64, u32> middles;
        const auto middle = [&](u32 a, u32 b) {
            const u64 key = (u64{std::min(a, b)} << 32) | std::max(a, b);
            if (const auto it = middles.find(key); it != middles.end()) return it->second;
            points.push_back(normalize((points[a] + points[b]) * 0.5f));
            return middles[key] = static_cast<u32>(points.size() - 1);
        };
        std::vector<u32> next;
        next.reserve(tris.size() * 4);
        for (usize i = 0; i < tris.size(); i += 3) {
            const u32 a = tris[i], b = tris[i + 1], c = tris[i + 2], ab = middle(a, b), bc = middle(b, c), ca = middle(c, a);
            next.insert(next.end(), {a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca});
        }
        tris.swap(next);
    }
    // Pushed in and out: large lumps and small grit.
    LargeMesh m;
    m.vertices.resize(points.size());
    for (usize i = 0; i < points.size(); ++i) {
        const vec3 p = points[i];
        float r = 1.0f;
        for (float freq = 1.5f, amp = 0.35f; freq < 400.0f; freq *= 2.1f, amp *= 0.5f) r += (noise(p * freq, seed) - 0.5f) * amp;
        m.vertices[i] = {p * r, p, {0.5f + std::atan2(p.z, p.x) / (2.0f * 3.14159265f), 0.5f - std::asin(std::clamp(p.y, -1.0f, 1.0f)) / 3.14159265f}};
    }
    // Normals from the faces around each point.
    std::vector<vec3> normals(points.size(), vec3(0.0f));
    for (usize i = 0; i < tris.size(); i += 3) {
        const vec3 a = m.vertices[tris[i]].position, b = m.vertices[tris[i + 1]].position, c = m.vertices[tris[i + 2]].position;
        const vec3 n = cross(b - a, c - a);
        for (usize k = 0; k < 3; ++k) normals[tris[i + k]] += n;
    }
    for (usize i = 0; i < points.size(); ++i) m.vertices[i].normal = normalize(normals[i]);
    m.indices = std::move(tris);
    return m;
}

const MeshData& rockShape() {
    static const MeshData shape = [] {
        const LargeMesh rock = makeRock(3);
        MeshData m;
        m.vertices = rock.vertices;
        m.indices.assign(rock.indices.begin(), rock.indices.end()); // 642 vertices: they fit
        return m;
    }();
    return shape;
}

} // namespace ayana::render
