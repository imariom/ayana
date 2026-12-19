#include "ayana/scene/Fracture.h"

#include "ayana/scene/Physics3D.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace ayana::scene {

using math::vec3;

namespace {
using Polygon = std::vector<vec3>; // a face, its corners counter-clockwise seen from outside
using Polyhedron = std::vector<Polygon>;

vec3 normalOf(const Polygon& p) {
    vec3 n{};
    for (usize i = 0; i < p.size(); ++i) n = n + math::cross(p[i], p[(i + 1) % p.size()]); // Newell's
    const float l = math::length(n);
    return l > 1e-12f ? n / l : vec3{0, 1, 0};
}

// What's on the side of `n . x <= d` of a convex polyhedron, closed again with a face on the plane.
Polyhedron clip(const Polyhedron& shape, vec3 n, float d) {
    constexpr float kEps = 1e-6f;
    Polyhedron out;
    std::vector<vec3> cut; // where the plane crosses the edges
    for (const Polygon& face : shape) {
        Polygon kept;
        for (usize i = 0; i < face.size(); ++i) {
            const vec3 a = face[i], b = face[(i + 1) % face.size()];
            const float da = math::dot(n, a) - d, db = math::dot(n, b) - d;
            if (da <= kEps) kept.push_back(a);
            if (da <= kEps) {
                if (std::abs(da) <= kEps) cut.push_back(a);
            }
            if ((da < -kEps && db > kEps) || (da > kEps && db < -kEps)) {
                const vec3 at = a + (b - a) * (da / (da - db));
                kept.push_back(at);
                cut.push_back(at);
            }
        }
        if (kept.size() >= 3) out.push_back(std::move(kept));
    }
    // The cap: the crossing points, in order round their middle, facing +n.
    std::vector<vec3> unique;
    for (const vec3 p : cut)
        if (std::ranges::none_of(unique, [&](vec3 q) { return math::length(p - q) < 1e-5f; })) unique.push_back(p);
    if (unique.size() >= 3) {
        vec3 middle{};
        for (const vec3 p : unique) middle = middle + p;
        middle = middle * (1.0f / static_cast<float>(unique.size()));
        const vec3 u = math::normalize(math::length(math::cross(n, {1, 0, 0})) > 0.1f ? math::cross(n, {1, 0, 0}) : math::cross(n, {0, 1, 0}));
        const vec3 v = math::cross(n, u);
        std::ranges::sort(unique, {}, [&](vec3 p) { return std::atan2(math::dot(p - middle, v), math::dot(p - middle, u)); });
        out.push_back(std::move(unique));
    }
    return out;
}

float volumeOf(const Polyhedron& p, vec3& center) {
    vec3 ref{};
    usize count = 0;
    for (const Polygon& f : p)
        for (const vec3 c : f) {
            ref = ref + c;
            ++count;
        }
    if (count == 0) return 0.0f;
    ref = ref * (1.0f / static_cast<float>(count));
    float volume = 0.0f;
    vec3 weighted{};
    for (const Polygon& f : p)
        for (usize i = 1; i + 1 < f.size(); ++i) {
            const float v = math::dot(f[0] - ref, math::cross(f[i] - ref, f[i + 1] - ref)) / 6.0f;
            volume += v;
            weighted = weighted + (ref + f[0] + f[i] + f[i + 1]) * (v / 4.0f);
        }
    center = volume > 1e-12f ? weighted / volume : ref;
    return volume;
}
} // namespace

Fracture fracture(std::span<const vec3> points, u32 pieces, u32 seed) {
    Fracture out;
    // The shape's hull as faces: triangles from Jolt's, joined where they're in one plane.
    const std::vector<vec3> triangles = convexHull(points);
    if (triangles.size() < 12) return out;
    Polyhedron hull;
    for (usize i = 0; i + 2 < triangles.size(); i += 3) hull.push_back({triangles[i], triangles[i + 1], triangles[i + 2]});
    vec3 low{1e30f}, high{-1e30f};
    for (const vec3 p : triangles) {
        low = math::min(low, p);
        high = math::max(high, p);
    }
    const auto inside = [&](vec3 p) {
        for (const Polygon& f : hull)
            if (math::dot(normalOf(f), p - f[0]) > -1e-4f) return false;
        return true;
    };
    // The cells' points: random, inside the hull, the same for the same seed.
    u32 state = seed * 2654435761u + 12345u;
    const auto random = [&] {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) / 16777216.0f;
    };
    std::vector<vec3> seeds;
    for (u32 tries = 0; seeds.size() < std::clamp(pieces, 1u, 256u) && tries < pieces * 200; ++tries) {
        const vec3 p{low.x + (high.x - low.x) * random(), low.y + (high.y - low.y) * random(), low.z + (high.z - low.z) * random()};
        if (inside(p)) seeds.push_back(p);
    }
    for (usize i = 0; i < seeds.size(); ++i) {
        Polyhedron cell = hull;
        for (usize j = 0; j < seeds.size() && !cell.empty(); ++j) {
            if (j == i) continue;
            const vec3 n = math::normalize(seeds[j] - seeds[i]);
            cell = clip(cell, n, math::dot(n, (seeds[i] + seeds[j]) * 0.5f));
        }
        FracturePiece piece;
        piece.volume = volumeOf(cell, piece.center);
        if (piece.volume <= 1e-9f) continue;
        for (const Polygon& f : cell) {
            if (f.size() < 3 || piece.mesh.vertices.size() + f.size() > 65535) continue;
            const vec3 n = normalOf(f);
            const vec3 u = math::normalize(std::abs(n.y) < 0.9f ? math::cross(n, {0, 1, 0}) : math::cross(n, {1, 0, 0})), v = math::cross(n, u);
            const auto first = static_cast<u16>(piece.mesh.vertices.size());
            for (const vec3 c : f) piece.mesh.vertices.push_back({c, n, {math::dot(c, u), math::dot(c, v)}});
            for (usize k = 1; k + 1 < f.size(); ++k) piece.mesh.indices.insert(piece.mesh.indices.end(), {first, static_cast<u16>(first + k), static_cast<u16>(first + k + 1)});
            for (const vec3 c : f)
                if (std::ranges::none_of(piece.points, [&](vec3 q) { return math::length(c - q) < 1e-5f; })) piece.points.push_back(c);
        }
        out.volume += piece.volume;
        out.pieces.push_back(std::move(piece));
    }
    return out;
}

} // namespace ayana::scene
