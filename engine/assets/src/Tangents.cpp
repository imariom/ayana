#include "ayana/assets/Model.h"

#include <mikktspace.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace ayana::assets {

using math::vec3;
using math::vec4;

namespace {

struct Job {
    const ModelMesh& mesh;
    usize firstIndex;
    std::vector<vec4> corners; // a tangent for each corner of each triangle
    const ModelVertex& at(int face, int corner) const { return mesh.vertices[mesh.indices[index(face, corner)]]; }
    usize index(int face, int corner) const { return firstIndex + static_cast<usize>(face) * 3 + static_cast<usize>(corner); }
    static Job& of(const SMikkTSpaceContext* c) { return *static_cast<Job*>(c->m_pUserData); }
};

} // namespace

vec4 anyTangent(vec3 n) {
    const vec3 axis = std::abs(n.x) < 0.9f ? vec3{1, 0, 0} : vec3{0, 1, 0};
    return vec4(math::normalize(axis - n * math::dot(axis, n)), 1.0f);
}

void generateTangents(ModelMesh& mesh, usize firstIndex) {
    Job job{mesh, firstIndex, std::vector<vec4>(mesh.indices.size() - firstIndex)};
    SMikkTSpaceInterface calls{};
    calls.m_getNumFaces = [](const SMikkTSpaceContext* c) { return static_cast<int>(Job::of(c).corners.size() / 3); };
    calls.m_getNumVerticesOfFace = [](const SMikkTSpaceContext*, int) { return 3; };
    calls.m_getPosition = [](const SMikkTSpaceContext* c, float out[], int face, int corner) {
        const vec3 p = Job::of(c).at(face, corner).position;
        out[0] = p.x, out[1] = p.y, out[2] = p.z;
    };
    calls.m_getNormal = [](const SMikkTSpaceContext* c, float out[], int face, int corner) {
        const vec3 n = Job::of(c).at(face, corner).normal;
        out[0] = n.x, out[1] = n.y, out[2] = n.z;
    };
    calls.m_getTexCoord = [](const SMikkTSpaceContext* c, float out[], int face, int corner) {
        const math::vec2 uv = Job::of(c).at(face, corner).uv;
        out[0] = uv.x, out[1] = 1.0f - uv.y; // MikkTSpace counts v upward, glTF downward
    };
    calls.m_setTSpaceBasic = [](const SMikkTSpaceContext* c, const float t[], float sign, int face, int corner) {
        Job& j = Job::of(c);
        j.corners[j.index(face, corner) - j.firstIndex] = {t[0], t[1], t[2], sign};
    };
    SMikkTSpaceContext context{&calls, &job};
    const bool made = !job.corners.empty() && genTangSpaceDefault(&context) != 0;

    mesh.tangents.resize(mesh.vertices.size());
    // A corner takes its vertex when that has no tangent yet or the same one, else a copy of it.
    const auto same = [](const vec4& a, const vec4& b) { return a.w == b.w && math::dot(a.xyz(), b.xyz()) > 0.9999f; };
    std::vector<bool> taken(mesh.vertices.size());
    std::unordered_map<u32, std::vector<u32>> copies;
    for (usize i = 0; i < job.corners.size(); ++i) {
        u32& index = mesh.indices[firstIndex + i];
        vec4 tangent = job.corners[i];
        if (!made || !(math::length(tangent.xyz()) > 0.5f)) tangent = anyTangent(mesh.vertices[index].normal);
        if (!taken[index]) {
            taken[index] = true;
            mesh.tangents[index] = tangent;
            continue;
        }
        if (same(mesh.tangents[index], tangent)) continue;
        std::vector<u32>& others = copies[index];
        const auto it = std::find_if(others.begin(), others.end(), [&](u32 o) { return same(mesh.tangents[o], tangent); });
        if (it != others.end()) {
            index = *it;
            continue;
        }
        const auto copy = static_cast<u32>(mesh.vertices.size());
        others.push_back(copy);
        mesh.vertices.push_back(ModelVertex(mesh.vertices[index]));
        if (!mesh.skin.empty()) mesh.skin.push_back(SkinVertex(mesh.skin[index]));
        if (!mesh.colors.empty()) mesh.colors.push_back(std::array<u16, 4>(mesh.colors[index]));
        mesh.tangents.push_back(tangent);
        index = copy;
    }
    for (ShapeChange& change : mesh.changes) // the copies change shape as what they're copies of
        for (usize i = 0, n = change.moved.size(); i < n; ++i)
            if (const auto it = copies.find(change.moved[i].vertex); it != copies.end())
                for (const u32 copy : it->second) {
                    ShapeChange::Moved moved = change.moved[i];
                    moved.vertex = copy;
                    change.moved.push_back(moved);
                }
}

} // namespace ayana::assets
