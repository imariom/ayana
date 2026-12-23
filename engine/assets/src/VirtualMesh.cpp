#include "ayana/assets/VirtualMesh.h"

#include "ayana/assets/Import.h"
#include "ayana/assets/Model.h"
#include "ayana/core/Files.h"

#include <meshoptimizer.h>
#define CLUSTERLOD_IMPLEMENTATION
#include <clusterlod.h> // meshoptimizer's own (MIT), from its demo folder

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>

namespace ayana::assets {

using namespace math;

u32 foldNormal(vec3 n) {
    const float sum = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
    if (!(sum > 0.0f)) return foldNormal({0, 0, 1});
    float x = n.x / sum, y = n.y / sum;
    if (n.z < 0.0f) {
        const float ox = x;
        x = (1.0f - std::abs(y)) * (ox < 0.0f ? -1.0f : 1.0f);
        y = (1.0f - std::abs(ox)) * (y < 0.0f ? -1.0f : 1.0f);
    }
    const auto whole = [](float v) { return static_cast<u32>(std::lround((std::clamp(v, -1.0f, 1.0f) * 0.5f + 0.5f) * 65535.0f)); };
    return whole(x) | whole(y) << 16;
}

vec3 unfoldNormal(u32 folded) {
    const float x = static_cast<float>(folded & 0xffff) / 65535.0f * 2.0f - 1.0f, y = static_cast<float>(folded >> 16) / 65535.0f * 2.0f - 1.0f;
    const float z = 1.0f - std::abs(x) - std::abs(y), back = std::max(-z, 0.0f);
    return normalize(vec3{x + (x >= 0.0f ? -back : back), y + (y >= 0.0f ? -back : back), z});
}

VirtualMesh buildVirtualMesh(const ModelMesh& mesh, bool looks) {
    VirtualMesh out;
    out.sourceTriangles = mesh.indices.size() / 3;
    if (mesh.indices.empty() || mesh.vertices.empty()) return out;
    out.boxMin = vec3(FLT_MAX);
    out.boxMax = vec3(-FLT_MAX);
    for (const ModelVertex& v : mesh.vertices) {
        out.boxMin = min(out.boxMin, v.position);
        out.boxMax = max(out.boxMax, v.position);
    }

    struct Built {
        std::vector<clodGroup> groups;
        struct Cluster {
            int group = 0, refined = -1;
            clodBounds bounds{};
            std::vector<u32> indices;
        };
        std::vector<Cluster> clusters;
    } built;
    const clodConfig config = clodDefaultConfig(128);
    std::vector<float> positions; // the simplifier may move them: its own copy
    positions.reserve(mesh.vertices.size() * 3);
    for (const ModelVertex& v : mesh.vertices) positions.insert(positions.end(), {v.position.x, v.position.y, v.position.z});
    clodMesh input{};
    input.indices = mesh.indices.data();
    input.index_count = mesh.indices.size();
    input.vertex_count = mesh.vertices.size();
    input.vertex_positions = positions.data();
    input.vertex_positions_stride = sizeof(float) * 3;
    // Normals and colors count by weight. Where the picture has a seam, the two sides are never joined.
    std::vector<float> attributes;
    const usize each = mesh.colors.empty() ? 5 : 8; // normal, (color,) uv
    const float weights[] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    if (looks) {
        attributes.reserve(mesh.vertices.size() * each);
        for (usize i = 0; i < mesh.vertices.size(); ++i) {
            const ModelVertex& v = mesh.vertices[i];
            attributes.insert(attributes.end(), {v.normal.x, v.normal.y, v.normal.z});
            if (each == 8)
                for (usize c = 0; c < 3; ++c) attributes.push_back(static_cast<float>(mesh.colors[i][c]) / 65535.0f);
            attributes.insert(attributes.end(), {v.uv.x, v.uv.y});
        }
        input.vertex_attributes = attributes.data();
        input.vertex_attributes_stride = each * sizeof(float);
        input.attribute_weights = weights;
        input.attribute_count = each - 2;
        input.attribute_protect_mask = 3u << (each - 2);
    }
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
        while (out.levels.size() <= level) out.levels.push_back({.firstCluster = static_cast<u32>(out.clusters.size()), .smallestRefined = FLT_MAX});
        VirtualMesh::Level& l = out.levels[level];
        VirtualMesh::Cluster cluster;
        cluster.group = sphere(g.simplified);
        cluster.refined = c.refined >= 0 ? sphere(built.groups[static_cast<usize>(c.refined)].simplified) : vec4(0, 0, 0, -1);
        cluster.bounds = sphere(c.bounds);
        cluster.errors = {g.simplified.error, c.refined >= 0 ? built.groups[static_cast<usize>(c.refined)].simplified.error : -1.0f, 0, 0};
        cluster.triangles = static_cast<u32>(c.indices.size() / 3);
        cluster.level = static_cast<u32>(g.depth); // its own, for which of its finer ones are there
        out.clusters.push_back(cluster);
        ++l.clusterCount;
        l.indexCount += static_cast<u32>(c.indices.size());
        l.largestError = std::max(l.largestError, std::min(g.simplified.error, 1e30f));
        l.smallestRefined = std::min(l.smallestRefined, c.refined >= 0 ? cluster.errors.y : 0.0f);
    }

    // The geometry, from the simplest level to the finest. A vertex goes with the first of them that has it.
    constexpr u32 kNone = ~0u;
    std::vector<u32> place(mesh.vertices.size(), kNone);
    out.indices.reserve(mesh.indices.size() * 2);
    for (usize i = out.levels.size(); i-- > 0;) {
        VirtualMesh::Level& l = out.levels[i];
        l.firstIndex = static_cast<u32>(out.indices.size());
        l.firstVertex = static_cast<u32>(out.vertices.size());
        for (u32 k = l.firstCluster; k < l.firstCluster + l.clusterCount; ++k) {
            out.clusters[k].firstIndex = static_cast<u32>(out.indices.size());
            for (const u32 v : built.clusters[k].indices) {
                if (place[v] == kNone) {
                    place[v] = static_cast<u32>(out.vertices.size());
                    const ModelVertex& from = mesh.vertices[v];
                    VirtualVertex to{.position = from.position, .normal = foldNormal(from.normal), .uv = from.uv};
                    if (!mesh.colors.empty()) to.color = mesh.colors[v];
                    out.vertices.push_back(to);
                }
                out.indices.push_back(place[v]);
            }
        }
        l.vertexCount = static_cast<u32>(out.vertices.size()) - l.firstVertex;
    }
    return out;
}

std::vector<u32> cutAt(const VirtualMesh& mesh, float error) {
    std::vector<u32> out;
    for (const VirtualMesh::Cluster& c : mesh.clusters) {
        const bool coarse = c.errors.x > error;                       // its group, simplified, would be too far off
        const bool fine = c.refined.w < 0.0f || c.errors.y <= error; // and it isn't
        if (coarse && fine) out.insert(out.end(), mesh.indices.begin() + c.firstIndex, mesh.indices.begin() + c.firstIndex + c.triangles * 3);
    }
    return out;
}

VirtualSource sourceOf(VirtualMesh&& mesh) {
    constexpr u32 kPiece = 4u << 20;
    VirtualSource s;
    s.clusters = std::move(mesh.clusters);
    s.levels = std::move(mesh.levels);
    s.boxMin = mesh.boxMin;
    s.boxMax = mesh.boxMax;
    s.sourceTriangles = mesh.sourceTriangles;
    s.vertexCount = static_cast<u32>(mesh.vertices.size());
    s.indexCount = static_cast<u32>(mesh.indices.size());
    s.bytes.reserve(mesh.vertices.size() * sizeof(VirtualVertex) + mesh.indices.size() * sizeof(u32));
    const auto add = [&](u32 level, bool indices, const void* all, u32 stride, u32 first, u32 count) {
        const u32 most = kPiece / stride;
        for (u32 done = 0; done < count; done += most) {
            VirtualSource::Piece p{.from = s.bytes.size(), .bytes = std::min(most, count - done) * stride, .level = level, .indices = indices ? 1u : 0u, .first = first + done};
            const u8* from = static_cast<const u8*>(all) + usize{p.first} * stride;
            std::ranges::copy(contentHash({from, p.bytes}), p.hash.begin());
            s.bytes.insert(s.bytes.end(), from, from + p.bytes);
            s.pieces.push_back(p);
        }
    };
    for (usize i = s.levels.size(); i-- > 0;) {
        const VirtualMesh::Level& l = s.levels[i];
        add(static_cast<u32>(i), false, mesh.vertices.data(), sizeof(VirtualVertex), l.firstVertex, l.vertexCount);
        add(static_cast<u32>(i), true, mesh.indices.data(), sizeof(u32), l.firstIndex, l.indexCount);
    }
    return s;
}

std::optional<std::vector<u8>> VirtualSource::read(const Piece& piece) const {
    if (file.empty()) {
        if (piece.from + piece.bytes > bytes.size()) return std::nullopt;
        const auto at = bytes.begin() + static_cast<std::ptrdiff_t>(piece.from);
        return std::vector<u8>(at, at + piece.bytes);
    }
    std::optional<std::vector<u8>> part = readFile(file, piece.from, piece.bytes);
    if (part && std::memcmp(contentHash(*part).data(), piece.hash.data(), piece.hash.size()) != 0) return std::nullopt;
    return part;
}

void makeOrdinary(ModelMesh& mesh, const VirtualMesh& from) {
    const usize source = mesh.indices.size(), most = std::max(source / 16, usize{20'000} * 3);
    // Cuts at errors that double; each is kept if it has well under the last one's triangles.
    float least = 1e30f, furthest = 0.0f;
    for (const VirtualMesh::Cluster& c : from.clusters) {
        if (c.errors.y > 0.0f) least = std::min(least, c.errors.y);
        if (c.errors.x < 1e29f) furthest = std::max(furthest, c.errors.x);
    }
    std::vector<u32> finest;
    std::vector<ModelLevel> levels;
    usize last = source;
    if (source <= most) finest = cutAt(from, 0.0f), last = finest.size();
    for (float e = least; e <= furthest * 2.0f && levels.size() < 8; e *= 2.0f) {
        std::vector<u32> cut = cutAt(from, e);
        if (cut.empty() || cut.size() > most || (!finest.empty() && cut.size() * 5 > last * 2)) continue;
        last = cut.size();
        if (finest.empty()) finest = std::move(cut);
        else levels.push_back({std::move(cut), e});
    }
    if (finest.empty()) finest = cutAt(from, FLT_MAX * 0.5f); // the simplest there is
    if (finest.empty()) return;
    // The simplest levels' vertices come first, so those of the finest cut are found by numbering as they come.
    std::vector<u32> place(from.vertices.size(), ~0u);
    ModelMesh small;
    const auto keep = [&](std::vector<u32>& indices) {
        for (u32& i : indices) {
            if (place[i] == ~0u) {
                place[i] = static_cast<u32>(small.vertices.size());
                const VirtualVertex& v = from.vertices[i];
                small.vertices.push_back({v.position, unfoldNormal(v.normal), v.uv});
                if (!mesh.colors.empty()) small.colors.push_back(v.color);
            }
            i = place[i];
        }
        meshopt_optimizeVertexCache(indices.data(), indices.data(), indices.size(), small.vertices.size());
    };
    keep(finest);
    for (ModelLevel& l : levels) keep(l.indices);
    small.indices = std::move(finest);
    small.material = mesh.material;
    small.node = mesh.node;
    if (!mesh.tangents.empty()) {
        // Worked out for the simple surface. Corners that disagree get copies, which the simpler levels do without.
        generateTangents(small);
        const auto count = small.tangents.size();
        for (usize i = 0; i < count; ++i)
            if (!(length(small.tangents[i].xyz()) > 0.5f)) small.tangents[i] = anyTangent(small.vertices[i].normal);
    }
    small.levels = std::move(levels);
    mesh = std::move(small);
}

} // namespace ayana::assets
