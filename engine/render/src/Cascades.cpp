#include "ayana/render/Cascades.h"

#include <algorithm>
#include <cmath>

namespace ayana::render {

using namespace math;

std::vector<Cascade> fitCascades(const Camera& camera, float aspect, vec3 direction, u32 count, float distance, u32 resolution,
                                 float casters) {
    count = std::clamp(count, 1u, kMaxCascades);
    const bool flat = camera.orthoHeight > 0.0f;
    const float start = std::max(camera.nearPlane, 1e-3f), end = std::max(start * 1.01f, std::min(distance, camera.farPlane));
    const auto split = [&](u32 i) { // between even steps and equal ratios: even ones waste the maps near the camera
        const float t = static_cast<float>(i) / static_cast<float>(count), even = start + (end - start) * t;
        return flat ? even : even + (start * std::pow(end / start, t) - even) * 0.7f;
    };
    const float tall = flat ? camera.orthoHeight * 0.5f : std::tan(camera.fovY * 0.5f);
    const float corner = tall * std::sqrt(1.0f + aspect * aspect); // from the middle of the picture to its corner, at depth 1
    const vec3 down = normalize(direction);
    const mat4 toLight = math::lookAt({0, 0, 0}, down, std::abs(down.y) > 0.99f ? vec3{0, 0, 1} : vec3{0, 1, 0});

    std::vector<Cascade> out;
    for (u32 i = 0; i < count; ++i) {
        // The smallest ball around this part of the view: however the camera turns, it's as large.
        const float n = i == 0 ? start : split(i), f = split(i + 1);
        const float rn = flat ? corner : corner * n, rf = flat ? corner : corner * f;
        const float middle = std::clamp((f * f + rf * rf - n * n - rn * rn) / (2.0f * (f - n)), n, f);
        float radius = std::max(std::hypot(middle - n, rn), std::hypot(f - middle, rf));
        const float texel = radius * 2.0f / static_cast<float>(resolution - 4); // some pixels to spare for filtering and moving
        radius = texel * static_cast<float>(resolution) * 0.5f;
        vec3 c = transformPoint(toLight, camera.position + camera.forward() * middle);
        c.x = std::floor(c.x / texel) * texel;
        c.y = std::floor(c.y / texel) * texel;
        const float nearest = std::max(c.z + radius, std::isfinite(casters) ? casters : c.z + radius);
        out.push_back({orthographicReverseZ(c.x - radius, c.x + radius, c.y - radius, c.y + radius, -nearest, -(c.z - radius)) * toLight, texel});
    }
    return out;
}

} // namespace ayana::render
