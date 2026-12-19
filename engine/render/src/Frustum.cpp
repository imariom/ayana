#include "ayana/render/Frustum.h"

#include <cmath>

namespace ayana::render {

using math::vec3;
using math::vec4;

Frustum::Frustum(const math::mat4& viewProj) {
    const math::mat4 t = math::transpose(viewProj); // its rows: a point's x, y, z and w in the picture
    const vec4 x = t.cols[0], y = t.cols[1], z = t.cols[2], w = t.cols[3];
    m_planes = {w + x, w - x, w + y, w - y, z, w - z};
}

bool Frustum::sees(const math::mat4& model, vec3 boxMin, vec3 boxMax) const {
    const vec4 center = model * vec4((boxMin + boxMax) * 0.5f, 1.0f);
    const vec3 half = (boxMax - boxMin) * 0.5f;
    const vec3 x = model.cols[0].xyz() * half.x, y = model.cols[1].xyz() * half.y, z = model.cols[2].xyz() * half.z;
    for (const vec4& plane : m_planes) {
        const vec3 n = plane.xyz();
        const float reach = std::abs(math::dot(n, x)) + std::abs(math::dot(n, y)) + std::abs(math::dot(n, z));
        if (math::dot(plane, center) + reach < 0.0f) return false; // all of it is behind this plane
    }
    return true;
}

std::array<vec4, 6> Frustum::normalizedPlanes() const {
    std::array<vec4, 6> out = m_planes;
    for (vec4& p : out)
        if (const float n = math::length(p.xyz()); n > 0.0f) p = p * (1.0f / n);
    return out;
}

} // namespace ayana::render
