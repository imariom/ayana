#include "ayana/render/Sprite.h"
#include "ayana/render/Camera.h"

#include <algorithm>
#include <atomic>
#include <numeric>

namespace ayana::render {

u64 newSpriteChunkId() {
    static std::atomic<u64> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
}

SpritePlanes::SpritePlanes(const Camera& camera) : m_eye(camera.position.z), m_ahead(camera.orthoHeight > 0.0f ? camera.forward().z : 0.0f) {}
float SpritePlanes::away(float depth) const { return m_ahead != 0.0f ? (depth - m_eye) * m_ahead : std::abs(depth - m_eye); }
bool SpritePlanes::behind(math::vec3 point, float depth) const {
    return m_ahead != 0.0f ? (point.z - depth) * m_ahead > 0.0f : (point.z - depth) * (m_eye - depth) < 0.0f;
}

std::vector<SpriteBatch> buildSpriteBatches(std::span<const SpriteDraw> sprites, std::vector<u32>& sorted, bool asGiven) {
    sorted.clear();
    for (u32 i = 0; i < sprites.size(); ++i)
        if (sprites[i].texture) sorted.push_back(i);
    if (!asGiven) std::stable_sort(sorted.begin(), sorted.end(), [&](u32 a, u32 b) {
        const SpriteDraw& x = sprites[a];
        const SpriteDraw& y = sprites[b];
        if (x.order != y.order) return x.order < y.order;
        if (x.sortY != y.sortY) return x.sortY < y.sortY;
        if (x.depth != y.depth) return x.depth < y.depth; // farther (more negative z) first
        return false;
    });
    std::vector<SpriteBatch> batches;
    bool alone = false; // the last one is a path, which has a draw of its own
    for (u32 i = 0; i < sorted.size(); ++i) {
        const SpriteDraw& s = sprites[sorted[i]];
        const bool path = s.shape && s.shape->corners;
        if (s.chunk < 0 && !s.mesh && !path && !batches.empty() && !alone && batches.back().shape == (s.shape != nullptr) && !batches.back().chunk && !batches.back().mesh && batches.back().texture == s.texture &&
            batches.back().filter == s.filter && batches.back().blend == s.blend && batches.back().normalMap == s.normalMap &&
            batches.back().material == s.material && batches.back().values == s.values.get()) {
            ++batches.back().count;
        } else {
            batches.push_back({s.texture, s.filter, s.blend, s.normalMap, i, 1, s.chunk >= 0, s.mesh != nullptr, s.shape != nullptr, s.material, s.values.get()});
            alone = path;
        }
    }
    return batches;
}

} // namespace ayana::render
