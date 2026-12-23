#pragma once

#include "ayana/math/Math.h"

#include <array>

namespace ayana::render {

// What a camera, or a light's shadow map, can see: the space between six planes. For leaving out what's outside it.
class Frustum {
public:
    // From a view's projection * view, perspective or orthographic, with depths from 0 to 1.
    explicit Frustum(const math::mat4& viewProj);

    // Whether a box, given in an object's own space, might be seen. Near the corners of the view it can say yes to one that
    // isn't; it never says no to one that is.
    bool sees(const math::mat4& model, math::vec3 boxMin, math::vec3 boxMax) const;

    // Its planes, scaled so that dot(plane, point) is the distance inside: for spheres.
    std::array<math::vec4, 6> normalizedPlanes() const;

private:
    std::array<math::vec4, 6> m_planes; // dot(plane, point) >= 0 inside
};

} // namespace ayana::render
