#include "ayana/render/LightGrid.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ayana::render {

using namespace math;

u32 LightGrid::sliceOf(float depth) const {
    if (!(depth > start)) return 0;
    return std::min(1 + static_cast<u32>(std::min(std::log(depth / start) * scale, 1000.0f)), kSlices - 1);
}

std::span<const u32> LightGrid::lightsAt(float x, float y, float depth) const {
    const auto tile = [](float t, u32 count) { return std::min(static_cast<u32>(std::max(t, 0.0f) * static_cast<float>(count)), count - 1); };
    const u32 cell = cells[(sliceOf(depth) * kTilesY + tile(y, kTilesY)) * kTilesX + tile(x, kTilesX)];
    return std::span(cells).subspan(cell >> 8, cell & 255);
}

void LightGrid::build(std::span<const LocalLight> lights, const Camera& camera, float aspect) {
    std::vector<vec4> spheres;
    for (const LocalLight& l : lights.first(std::min<usize>(lights.size(), kMaxLights))) spheres.push_back(vec4(l.position, l.range));
    buildAround(spheres, camera, aspect);
}

void LightGrid::buildAround(std::span<const vec4> spheres, const Camera& camera, float aspect) {
    const mat4 view = camera.view();
    std::vector<vec3> centers; // seen from the camera: x right, y up, z how far away
    float furthest = start * 2.0f;
    for (const vec4& s : spheres) {
        const vec3 c = transformPoint(view, s.xyz());
        centers.push_back({c.x, c.y, -c.z});
        furthest = std::max(furthest, -c.z + s.w);
    }
    furthest = std::min(furthest, std::max(camera.farPlane, start * 2.0f));
    scale = static_cast<float>(kSlices - 1) / std::log(furthest / start) * 0.9999f; // the furthest is in the last slice

    const bool flat = camera.orthoHeight > 0.0f;
    const float tall = flat ? camera.orthoHeight * 0.5f : std::tan(camera.fovY * 0.5f), wide = tall * aspect;
    // Where tile `i` of `count` begins, at a depth, for half the picture being `half` wide at depth 1.
    const auto edge = [&](u32 i, u32 count, float half, float depth) {
        return (static_cast<float>(i) / static_cast<float>(count) * 2.0f - 1.0f) * half * (flat ? 1.0f : depth);
    };
    const auto away = [](float v, float lo, float hi) { return std::max({lo - v, v - hi, 0.0f}); };

    std::array<std::vector<u32>, kCells> lists;
    for (u32 n = 0; n < spheres.size(); ++n) {
        const vec3 c = centers[n];
        const float r = spheres[n].w;
        if (c.z + r <= 0.0f) continue; // all of it is behind the camera
        for (u32 s = sliceOf(c.z - r), last = sliceOf(c.z + r); s <= last; ++s) {
            const float nearest = s == 0 ? 0.0f : start * std::exp(static_cast<float>(s - 1) / scale);
            const float end = s + 1 == kSlices ? std::max(furthest, c.z + r) : start * std::exp(static_cast<float>(s) / scale);
            const float dz = away(c.z, nearest, end);
            for (u32 y = 0; y < kTilesY; ++y) {
                const u32 up = kTilesY - 1 - y; // rows go down, the view's y goes up
                const float dy = away(c.y, std::min(edge(up, kTilesY, tall, nearest), edge(up, kTilesY, tall, end)),
                                      std::max(edge(up + 1, kTilesY, tall, nearest), edge(up + 1, kTilesY, tall, end)));
                if (dy * dy + dz * dz > r * r) continue;
                for (u32 x = 0; x < kTilesX; ++x) {
                    const float dx = away(c.x, std::min(edge(x, kTilesX, wide, nearest), edge(x, kTilesX, wide, end)),
                                          std::max(edge(x + 1, kTilesX, wide, nearest), edge(x + 1, kTilesX, wide, end)));
                    std::vector<u32>& list = lists[(s * kTilesY + y) * kTilesX + x];
                    if (dx * dx + dy * dy + dz * dz <= r * r && list.size() < kMaxInCell) list.push_back(n);
                }
            }
        }
    }
    cells.assign(kCells, 0);
    for (u32 i = 0; i < kCells; ++i) {
        cells[i] = static_cast<u32>(cells.size()) << 8 | static_cast<u32>(lists[i].size());
        cells.insert(cells.end(), lists[i].begin(), lists[i].end());
    }
}

} // namespace ayana::render
