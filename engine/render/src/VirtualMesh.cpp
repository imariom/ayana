#include "ayana/render/VirtualMesh.h"

#include <meshoptimizer.h>
#define CLUSTERLOD_IMPLEMENTATION
#include <clusterlod.h> // meshoptimizer's own (MIT), from its demo folder

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <map>
#include <numeric>

namespace ayana::render {

using namespace math;

VirtualMeshData buildVirtualMesh(const LargeMesh& mesh) {
    VirtualMeshData out;
    out.sourceTriangles = mesh.indices.size() / 3;
    out.vertices.reserve(mesh.vertices.size() * 8);
    out.boxMin = vec3(FLT_MAX);
    out.boxMax = vec3(-FLT_MAX);
    for (const Vertex& v : mesh.vertices) {
        out.vertices.insert(out.vertices.end(), {v.position.x, v.position.y, v.position.z, v.normal.x, v.normal.y, v.normal.z, v.uv.x, v.uv.y});
        out.boxMin = min(out.boxMin, v.position);
        out.boxMax = max(out.boxMax, v.position);
    }
    if (mesh.indices.empty()) return out;

    struct Built {
        std::vector<clodGroup> groups;
        struct Cluster {
            int group = 0, refined = -1;
            clodBounds bounds{};
            std::vector<u32> indices;
        };
        std::vector<Cluster> clusters;
    } built;
    clodConfig config = clodDefaultConfig(128);
    config.max_vertices = 128;
    std::vector<float> positions; // the simplifier may move them: its own copy
    positions.reserve(mesh.vertices.size() * 3);
    for (const Vertex& v : mesh.vertices) positions.insert(positions.end(), {v.position.x, v.position.y, v.position.z});
    clodMesh input{};
    input.indices = mesh.indices.data();
    input.index_count = mesh.indices.size();
    input.vertex_count = mesh.vertices.size();
    input.vertex_positions = positions.data();
    input.vertex_positions_stride = sizeof(float) * 3;
    clodBuild(config, input, &built, [](void* context, clodGroup group, const clodCluster* clusters, size_t count) -> int {
        Built& b = *static_cast<Built*>(context);
        const int id = static_cast<int>(b.groups.size());
        b.groups.push_back(group);
        for (size_t i = 0; i < count; ++i)
            b.clusters.push_back({id, clusters[i].refined, clusters[i].bounds, std::vector<u32>(clusters[i].indices, clusters[i].indices + clusters[i].index_count)});
        return id;
    });

    // By level (the depth of the group a cluster is in), then into one list each. Those that couldn't be simplified
    // further go with the last level, whatever their depth: every view draws them, however few levels it has.
    int deepest = 0;
    for (const clodGroup& g : built.groups) deepest = std::max(deepest, g.depth);
    const auto bucket = [&](const Built::Cluster& c) {
        const clodGroup& g = built.groups[static_cast<usize>(c.group)];
        return g.simplified.error >= FLT_MAX ? deepest : g.depth;
    };
    std::stable_sort(built.clusters.begin(), built.clusters.end(), [&](const Built::Cluster& a, const Built::Cluster& b) { return bucket(a) < bucket(b); });
    const auto sphere = [](const clodBounds& b) { return vec4(b.center[0], b.center[1], b.center[2], b.radius); };
    for (const Built::Cluster& c : built.clusters) {
        const clodGroup& g = built.groups[static_cast<usize>(c.group)];
        const auto level = static_cast<u32>(bucket(c));
        while (out.levels.size() <= level) out.levels.push_back({static_cast<u32>(out.clusters.size()), 0, static_cast<u32>(out.indices.size()), 0, 0.0f, FLT_MAX});
        VirtualMeshData::Level& l = out.levels[level];
        VirtualMeshData::Cluster cluster;
        cluster.group = sphere(g.simplified);
        cluster.refined = c.refined >= 0 ? sphere(built.groups[static_cast<usize>(c.refined)].simplified) : vec4(0, 0, 0, -1);
        cluster.bounds = sphere(c.bounds);
        cluster.errors = {g.simplified.error, c.refined >= 0 ? built.groups[static_cast<usize>(c.refined)].simplified.error : -1.0f, 0, 0};
        cluster.firstIndex = static_cast<u32>(out.indices.size());
        cluster.triangles = static_cast<u32>(c.indices.size() / 3);
        cluster.level = static_cast<u32>(g.depth); // its own, for which of its finer ones are there
        out.indices.insert(out.indices.end(), c.indices.begin(), c.indices.end());
        out.clusters.push_back(cluster);
        ++l.clusterCount;
        l.indexCount += static_cast<u32>(c.indices.size());
        l.largestError = std::max(l.largestError, std::min(g.simplified.error, 1e30f));
        l.smallestRefined = std::min(l.smallestRefined, c.refined >= 0 ? cluster.errors.y : 0.0f);
    }
    return out;
}

std::vector<u32> cutAt(const VirtualMeshData& mesh, float error) {
    std::vector<u32> out;
    for (const VirtualMeshData::Cluster& c : mesh.clusters) {
        const bool coarse = c.errors.x > error;                       // its group, simplified, would be too far off
        const bool fine = c.refined.w < 0.0f || c.errors.y <= error; // and it isn't
        if (coarse && fine) out.insert(out.end(), mesh.indices.begin() + c.firstIndex, mesh.indices.begin() + c.firstIndex + c.triangles * 3);
    }
    return out;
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
