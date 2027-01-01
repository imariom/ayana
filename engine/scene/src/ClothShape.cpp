#include "ayana/scene/ClothShape.h"

#include "ayana/scene/Animation3D.h"
#include "ayana/scene/Scene.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <map>
#include <set>
#include <unordered_map>

// Models as cloth, and tearing (TODO 9.14, D-462).

namespace ayana::scene {

using math::mat4;
using math::vec3;
using render::ClothMesh;

ClothSource clothSource(const Scene& scene, EntityId id, const Cloth& c) {
    if (!c.model.empty() || c.part.empty()) return {.model = c.model};
    const EntityId character = onSkin(scene, id).character;
    const MeshRenderer* m = scene.exists(character) ? scene.get<MeshRenderer>(character) : nullptr;
    return m ? ClothSource{.model = m->model, .character = character} : ClothSource{};
}

ClothMesh clothSheet(const Cloth& c) {
    ClothMesh out;
    const auto count = usize{c.columns} * c.rows;
    for (u32 j = 0; j < c.rows; ++j)
        for (u32 i = 0; i < c.columns; ++i) {
            const auto at = static_cast<u32>(out.rest.size());
            out.rest.push_back(clothRestPoint(c, i, j));
            out.corners.push_back({.point = at, .smooth = at, .uv = {static_cast<float>(i) / static_cast<float>(c.columns - 1), static_cast<float>(j) / static_cast<float>(c.rows - 1)}});
        }
    for (u32 j = 0; j + 1 < c.rows; ++j)
        for (u32 i = 0; i + 1 < c.columns; ++i) {
            const u32 a = j * c.columns + i, b = a + 1, d = a + c.columns, e = d + 1;
            out.indices.insert(out.indices.end(), {a, d, b, b, d, e});
        }
    out.black.assign(count, false);
    out.smooths = static_cast<u32>(count);
    out.looks = {{.material = 0, .first = 0, .count = static_cast<u32>(out.indices.size())}};
    out.revision = render::nextClothRevision();
    return out;
}

std::vector<bool> clothPins(const ClothMesh& mesh, const Cloth& c) {
    if (c.pin == Cloth::Pin::Painted) return mesh.black;
    std::vector<bool> out(mesh.rest.size(), false);
    const float depth = std::max(c.pinDepth, 1e-5f);
    float top = -FLT_MAX, left = FLT_MAX;
    for (const vec3 p : mesh.rest) top = std::max(top, p.y), left = std::min(left, p.x);
    if (c.pin == Cloth::Pin::LeftEdge) {
        for (usize i = 0; i < out.size(); ++i) out[i] = mesh.rest[i].x <= left + depth;
        return out;
    }
    float first = FLT_MAX, last = -FLT_MAX; // of what's along the top
    for (const vec3 p : mesh.rest)
        if (p.y >= top - depth) first = std::min(first, p.x), last = std::max(last, p.x);
    for (usize i = 0; i < out.size(); ++i) {
        const vec3 p = mesh.rest[i];
        out[i] = p.y >= top - depth && (c.pin == Cloth::Pin::TopEdge || p.x <= first + depth || p.x >= last - depth);
    }
    return out;
}

std::vector<vec3> clothWorn(const ClothMesh& mesh, std::span<const mat4> joints) {
    std::vector<vec3> out = mesh.rest;
    for (usize i = 0; i < std::min(out.size(), mesh.skin.size()); ++i) {
        const assets::SkinVertex& s = mesh.skin[i];
        vec3 at{};
        for (usize k = 0; k < 4; ++k)
            if (s.weights[k] > 0 && s.joints[k] < joints.size()) at += math::transformPoint(joints[s.joints[k]], mesh.rest[i]) * (static_cast<float>(s.weights[k]) / 65535.0f);
        out[i] = at;
    }
    return out;
}

std::vector<bool> clothHeld(const ClothMesh& mesh, const std::vector<bool>& pinned) {
    std::vector<u32> group(mesh.rest.size());
    for (u32 i = 0; i < group.size(); ++i) group[i] = i;
    const auto root = [&](u32 i) {
        while (group[i] != i) i = group[i] = group[group[i]];
        return i;
    };
    for (usize i = 0; i < mesh.indices.size(); ++i) group[root(mesh.pointAt(i))] = root(mesh.pointAt(i - i % 3));
    std::vector<bool> by(group.size(), false), out(group.size(), false);
    for (u32 i = 0; i < group.size(); ++i)
        if (pinned[i]) by[root(i)] = true;
    for (u32 i = 0; i < group.size(); ++i) out[i] = by[root(i)];
    return out;
}

// --- Tearing ---

namespace {

using Edge = std::pair<u32, u32>;
Edge edgeOf(u32 a, u32 b) { return a < b ? Edge{a, b} : Edge{b, a}; }

using Around = std::vector<std::vector<u32>>; // the triangles at each point
Around trianglesAround(const ClothMesh& m) {
    Around out(m.rest.size());
    for (usize i = 0; i < m.indices.size(); ++i) out[m.pointAt(i)].push_back(static_cast<u32>(i / 3));
    return out;
}

// Gives some of the triangles at a point a point of their own.
u32 split(ClothMesh& m, Around& around, u32 point, const std::vector<u32>& mine, std::vector<u32>& copies) {
    const auto made = static_cast<u32>(m.rest.size());
    m.rest.push_back(vec3(m.rest[point]));
    m.black.push_back(m.black[point]);
    if (!m.skin.empty()) m.skin.push_back(assets::SkinVertex(m.skin[point]));
    copies.push_back(point);
    std::vector<u32> ends; // what's cut up to here is, on both
    for (const auto& [a, b] : m.opened)
        if (a == point || b == point) ends.push_back(a == point ? b : a);
    for (const u32 end : ends) m.opened.insert(edgeOf(made, end));
    std::map<u32, u32> corners, smooths;
    for (const u32 f : mine)
        for (usize i = f * usize{3}; i < f * usize{3} + 3; ++i) {
            const u32 old = m.indices[i];
            if (m.corners[old].point != point) continue;
            const auto [it, isNew] = corners.try_emplace(old, static_cast<u32>(m.corners.size()));
            if (isNew) {
                ClothMesh::Corner c = m.corners[old];
                c.point = made;
                const auto [s, first] = smooths.try_emplace(c.smooth, m.smooths);
                if (first) ++m.smooths;
                c.smooth = s->second;
                m.corners.push_back(c);
            }
            m.indices[i] = it->second;
        }
    std::erase_if(around[point], [&](u32 f) { return std::ranges::find(mine, f) != mine.end(); });
    around.push_back(mine);
    return made;
}

// At each of these points, triangles that no longer hang together by a side there get points of their own.
void separate(ClothMesh& m, Around& around, const std::set<u32>& points, std::vector<u32>& copies) {
    for (const u32 p : points) {
        const std::vector<u32> faces = around[p];
        if (faces.size() < 2) continue;
        std::vector<usize> group(faces.size());
        for (usize i = 0; i < group.size(); ++i) group[i] = i;
        const auto root = [&](usize i) {
            while (group[i] != i) i = group[i];
            return i;
        };
        std::map<u32, usize> by; // the point at the other end of a side: a triangle that has it
        for (usize i = 0; i < faces.size(); ++i)
            for (usize k = 0; k < 3; ++k) {
                const u32 q = m.pointAt(faces[i] * usize{3} + k);
                if (q == p || m.opened.contains(edgeOf(p, q))) continue;
                if (const auto [it, isNew] = by.try_emplace(q, i); !isNew) group[root(i)] = root(it->second);
            }
        std::map<usize, std::vector<u32>> parts;
        for (usize i = 0; i < faces.size(); ++i) parts[root(i)].push_back(faces[i]);
        for (auto it = std::next(parts.begin()); it != parts.end(); ++it) split(m, around, p, it->second, copies);
    }
}

} // namespace

bool cutCloth(ClothMesh& mesh, std::span<const vec3> points, vec3 from, vec3 to, std::vector<u32>& copies) {
    const usize count = mesh.indices.size() / 3;
    const vec3 way = to - from, middle = (from + to) * 0.5f;
    const float long2 = math::dot(way, way);
    if (points.size() != mesh.rest.size() || count == 0 || !(long2 > 1e-10f)) return false;
    std::vector<vec3> centers(count);
    vec3 up{};
    float nearest = FLT_MAX;
    for (usize f = 0; f < count; ++f) {
        const vec3 a = points[mesh.pointAt(f * 3)], b = points[mesh.pointAt(f * 3 + 1)], c = points[mesh.pointAt(f * 3 + 2)];
        centers[f] = (a + b + c) * (1.0f / 3.0f);
        const vec3 n = math::cross(b - a, c - a);
        if (const float away = math::length(centers[f] - middle); away < nearest && math::length(n) > 1e-12f) nearest = away, up = math::normalize(n);
    }
    vec3 side = math::cross(way, up);
    if (math::length(side) < 1e-4f * std::sqrt(long2)) return false; // straight through it: a hole, not a cut
    side = math::normalize(side);
    up = math::normalize(math::cross(side, way));
    std::map<Edge, std::vector<u32>> edges;
    for (usize i = 0; i < mesh.indices.size(); ++i) {
        const usize next = i % 3 == 2 ? i - 2 : i + 1;
        edges[edgeOf(mesh.pointAt(i), mesh.pointAt(next))].push_back(static_cast<u32>(i / 3));
    }
    std::set<u32> touched;
    for (const auto& [edge, faces] : edges) {
        if (faces.size() < 2) continue;
        // Where the way from one triangle's middle to the other's goes through the cut: then strokes that go on from each other leave nothing between them.
        float left = 0.0f, right = 0.0f;
        u32 one = 0, other = 0;
        for (const u32 f : faces) {
            const float away = math::dot(centers[f] - from, side);
            if (away > 0.0f) left = away, one = f;
            else right = away, other = f;
        }
        if (!(left > 0.0f) || std::ranges::none_of(faces, [&](u32 f) { return !(math::dot(centers[f] - from, side) > 0.0f); })) continue; // all on one side
        const float wide = math::length(points[edge.second] - points[edge.first]);
        const vec3 at = centers[one] + (centers[other] - centers[one]) * (left / (left - right)) - from;
        const float along = math::dot(at, way) / long2, slack = 0.02f * wide / std::sqrt(long2), reach = std::max(0.25f * std::sqrt(long2), 2.0f * wide);
        if (!(along >= -slack && along <= 1.0f + slack) || std::abs(math::dot(at, up)) > reach) continue;
        if (!mesh.opened.insert(edge).second) continue;
        touched.insert(edge.first);
        touched.insert(edge.second);
    }
    if (touched.empty()) return false;
    const usize before = mesh.rest.size();
    Around around = trianglesAround(mesh);
    separate(mesh, around, touched, copies);
    if (mesh.rest.size() == before) return false; // inside it, and too short: nothing comes apart
    mesh.revision = render::nextClothRevision();
    return true;
}

bool clothStrained(const ClothMesh& mesh, std::span<const vec3> points, const std::vector<bool>& pinned, float scale, float most) {
    const float by2 = scale * scale * most * most;
    for (usize i = 0; i < mesh.indices.size(); ++i) {
        const u32 a = mesh.pointAt(i), b = mesh.pointAt(i % 3 == 2 ? i - 2 : i + 1);
        if (pinned[a] && pinned[b]) continue;
        const vec3 rest = mesh.rest[b] - mesh.rest[a], now = points[b] - points[a];
        if (math::dot(now, now) > math::dot(rest, rest) * by2) return true;
    }
    return false;
}

bool tearCloth(ClothMesh& mesh, std::span<const vec3> points, const std::vector<bool>& pinned, float scale, float most, int places, std::vector<u32>& copies) {
    if (points.size() != mesh.rest.size() || pinned.size() != points.size() || !(scale > 0.0f) || !(most > 0.0f)) return false;
    struct Stretched {
        float by;
        u32 a, b;
    };
    std::vector<Stretched> worst;
    for (usize i = 0; i < mesh.indices.size(); ++i) {
        const u32 a = mesh.pointAt(i), b = mesh.pointAt(i % 3 == 2 ? i - 2 : i + 1);
        if (pinned[a] && pinned[b]) continue;
        const float rest = math::length(mesh.rest[b] - mesh.rest[a]) * scale;
        if (const float by = math::length(points[b] - points[a]); by > rest * most && rest > 0.0f) worst.push_back({by / rest, a, b});
    }
    if (worst.empty()) return false;
    std::ranges::sort(worst, [](const Stretched& x, const Stretched& y) { return x.by != y.by ? x.by > y.by : std::pair(x.a, x.b) < std::pair(y.a, y.b); });
    Around around = trianglesAround(mesh);
    const usize before = mesh.rest.size();
    std::set<u32> done;
    const auto where = [&](u32 p) { // a copy is where what it's from is
        while (p >= points.size()) p = copies[copies.size() - (mesh.rest.size() - p)];
        return points[p];
    };
    for (const Stretched& s : worst) {
        if (places <= 0 || mesh.rest.size() >= render::kMostClothPoints * 2) break;
        for (const auto& [at, other] : {std::pair{s.a, s.b}, std::pair{s.b, s.a}}) {
            if (pinned[at] || done.contains(at) || done.contains(other)) continue;
            const vec3 way = points[other] - points[at];
            std::vector<u32> beyond;
            std::set<u32> near;
            for (const u32 f : around[at]) {
                vec3 center{};
                for (usize k = 0; k < 3; ++k) {
                    const u32 p = mesh.pointAt(f * usize{3} + k);
                    near.insert(p);
                    center += where(p) * (1.0f / 3.0f);
                }
                if (math::dot(center - points[at], way) > 0.0f) beyond.push_back(f);
            }
            if (beyond.empty() || beyond.size() == around[at].size()) continue;
            near.insert(split(mesh, around, at, beyond, copies));
            separate(mesh, around, near, copies);
            done.insert(near.begin(), near.end());
            --places;
            break;
        }
    }
    if (mesh.rest.size() == before) return false;
    mesh.revision = render::nextClothRevision();
    return true;
}

} // namespace ayana::scene
