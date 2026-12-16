#include "ayana/render/Sprite.h"

#include <algorithm>
#include <numeric>

namespace ayana::render {

std::vector<SpriteBatch> buildSpriteBatches(std::span<const SpriteDraw> sprites, std::vector<u32>& sorted) {
    sorted.clear();
    for (u32 i = 0; i < sprites.size(); ++i)
        if (sprites[i].texture) sorted.push_back(i);
    std::stable_sort(sorted.begin(), sorted.end(), [&](u32 a, u32 b) {
        const SpriteDraw& x = sprites[a];
        const SpriteDraw& y = sprites[b];
        if (x.order != y.order) return x.order < y.order;
        if (x.sortY != y.sortY) return x.sortY < y.sortY;
        if (x.depth != y.depth) return x.depth < y.depth; // farther (more negative z) first
        return false;
    });
    std::vector<SpriteBatch> batches;
    for (u32 i = 0; i < sorted.size(); ++i) {
        const SpriteDraw& s = sprites[sorted[i]];
        if (!batches.empty() && batches.back().texture == s.texture && batches.back().filter == s.filter &&
            batches.back().blend == s.blend) {
            ++batches.back().count;
        } else {
            batches.push_back({s.texture, s.filter, s.blend, i, 1});
        }
    }
    return batches;
}

} // namespace ayana::render
