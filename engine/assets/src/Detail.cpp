#include "ayana/assets/Import.h"

#include "ayana/core/Profile.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace ayana::assets {

void makeLevels(ModelMesh& mesh) {
    constexpr usize kFewest = 64 * 3; // indices: below that, the triangles cost less than keeping another version
    constexpr usize kMost = 6;
    mesh.levels.clear();
    if (mesh.indices.size() < 2 * kFewest || mesh.vertices.empty()) return;
    AYANA_PROFILE_SCOPE("Simplify a mesh");
    math::vec3 low = mesh.vertices.front().position, high = low;
    for (const ModelVertex& v : mesh.vertices) {
        low = math::min(low, v.position);
        high = math::max(high, v.position);
    }
    const float size = std::max({high.x - low.x, high.y - low.y, high.z - low.z});
    if (!std::isfinite(size) || size <= 0.0f) return;
    // A corner's normal, its place on the picture and its color count too, so that shading and patterns stay where they are.
    // So does what it follows, in an animated model: standing straight, an arm wouldn't need its elbow. That's some numbers which differ for corners that
    // follow other joints, or the same ones by other amounts (the last tells how evenly they're shared).
    // And how its morph targets move it (D-454): flat as made, a face still needs the points of its nose. All of them in a few numbers: added up twice, each
    // time with other signs, so that what two do hardly ever cancels out in both.
    std::vector<float> looks;
    const usize plain = mesh.colors.empty() ? 5 : 8, still = plain + (mesh.skin.empty() ? 0 : 5), each = still + (mesh.changes.empty() ? 0 : 6);
    std::vector<std::array<float, 6>> moves(mesh.changes.empty() ? 0 : mesh.vertices.size());
    for (const ShapeChange& change : mesh.changes) {
        const u32 signs = (change.shape + 1u) * 2654435761u;
        for (const ShapeChange::Moved& m : change.moved)
            for (usize c = 0; c < 6; ++c) moves[m.vertex][c] += m.position[static_cast<int>(c % 3)] / size * (signs >> (20 + c) & 1u ? 1.0f : -1.0f);
    }
    looks.reserve(mesh.vertices.size() * each);
    for (usize i = 0; i < mesh.vertices.size(); ++i) {
        const ModelVertex& v = mesh.vertices[i];
        looks.insert(looks.end(), {v.normal.x, v.normal.y, v.normal.z, v.uv.x, v.uv.y});
        if (plain == 8)
            for (usize c = 0; c < 3; ++c) looks.push_back(static_cast<float>(mesh.colors[i][c]) / 65535.0f);
        float follows[5] = {};
        for (usize k = 0; k < 4 && !mesh.skin.empty(); ++k) {
            const float w = static_cast<float>(mesh.skin[i].weights[k]) / 65535.0f;
            u32 mix = (mesh.skin[i].joints[k] + 1u) * 2654435761u;
            for (usize c = 0; c < 4; ++c, mix = mix * 1664525u + 1013904223u) follows[c] += w * static_cast<float>(mix >> 16) / 65535.0f;
            follows[4] += w * w;
        }
        if (!mesh.skin.empty()) looks.insert(looks.end(), std::begin(follows), std::end(follows));
        if (!moves.empty()) looks.insert(looks.end(), moves[i].begin(), moves[i].end());
    }
    // Faces with a normal and a color of their own, as low-poly models have, may be joined: how much that shows is part of the error. Not those from
    // different places of a picture: all that lies between them there would show.
    const usize count = mesh.vertices.size();
    std::vector<u32> first(count);
    meshopt_generatePositionRemap(first.data(), &mesh.vertices.front().position.x, count, sizeof(ModelVertex));
    std::vector<unsigned char> keep(count, 0);
    for (usize i = 0; i < count; ++i)
        for (usize c = 3; c < 5; ++c)
            if (std::abs(looks[i * each + c] - looks[first[i] * each + c]) > 1e-3f) keep[first[i]] = meshopt_SimplifyVertex_Protect;
    for (usize i = 0; i < count; ++i) keep[i] = keep[first[i]];
    std::vector<float> weights = {0.15f, 0.15f, 0.15f, 0.1f, 0.1f};
    weights.resize(plain, 0.15f);
    weights.resize(still, 0.5f);
    weights.resize(each, 1.0f); // as much as where it is
    usize before = mesh.indices.size();
    float worst = 0.0f;
    for (usize want = before / 2; mesh.levels.size() < kMost && want >= kFewest; want /= 2) {
        ModelLevel level;
        level.indices.resize(mesh.indices.size());
        float error = 0.0f;
        // Always from the mesh itself, so errors don't add up unseen.
        level.indices.resize(meshopt_simplifyWithAttributes(level.indices.data(), mesh.indices.data(), mesh.indices.size(), &mesh.vertices.front().position.x, mesh.vertices.size(),
                                                            sizeof(ModelVertex), looks.data(), each * sizeof(float), weights.data(), each, keep.data(), want / 3 * 3, size * 0.1f,
                                                            meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPermissive, &error));
        if (level.indices.empty() || level.indices.size() > before * 4 / 5) break; // it can't be made much simpler
        meshopt_optimizeVertexCache(level.indices.data(), level.indices.data(), level.indices.size(), mesh.vertices.size());
        before = level.indices.size();
        worst = level.error = std::max(error, worst);
        mesh.levels.push_back(std::move(level));
    }
}

} // namespace ayana::assets
