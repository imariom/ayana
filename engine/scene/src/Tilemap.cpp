#include "ayana/scene/Tilemap.h"

#include <algorithm>
#include <map>
#include <limits>
#include <vector>

namespace ayana::scene {

i32 TileLayer::get(i32 x, i32 y) const {
    const auto it = m_cells.find(key(x, y));
    return it == m_cells.end() ? kEmpty : it->second;
}

void TileLayer::set(i32 x, i32 y, i32 tile) {
    if (tile < 0) m_cells.erase(key(x, y));
    else m_cells[key(x, y)] = tile;
}

void TileLayer::forEach(const std::function<void(i32, i32, i32)>& fn) const {
    for (const auto& [k, tile] : m_cells)
        fn(static_cast<i32>(static_cast<u32>(k >> 32)), static_cast<i32>(static_cast<u32>(k & 0xffffffffu)), tile);
}

bool TileLayer::bounds(i32& minX, i32& minY, i32& maxX, i32& maxY) const {
    if (m_cells.empty()) return false;
    minX = minY = std::numeric_limits<i32>::max();
    maxX = maxY = std::numeric_limits<i32>::min();
    forEach([&](i32 x, i32 y, i32) {
        minX = std::min(minX, x);
        minY = std::min(minY, y);
        maxX = std::max(maxX, x);
        maxY = std::max(maxY, y);
    });
    return true;
}

void TileLayer::fillRect(i32 x0, i32 y0, i32 x1, i32 y1, i32 tile) {
    for (i32 y = std::min(y0, y1); y <= std::max(y0, y1); ++y)
        for (i32 x = std::min(x0, x1); x <= std::max(x0, x1); ++x) set(x, y, tile);
}

usize TileLayer::floodFill(i32 x, i32 y, i32 tile, i32 margin) {
    const i32 target = get(x, y);
    if (target == tile) return 0;
    // Region: the layer's bounds grown by `margin`, stretched to include the
    // clicked cell if it lies outside (an empty layer gives margin around the click).
    i32 minX = x, minY = y, maxX = x, maxY = y;
    if (i32 a, b, c, d; bounds(a, b, c, d)) {
        minX = a;
        minY = b;
        maxX = c;
        maxY = d;
    }
    minX = std::min(minX - margin, x);
    minY = std::min(minY - margin, y);
    maxX = std::max(maxX + margin, x);
    maxY = std::max(maxY + margin, y);
    usize changed = 0;
    std::vector<std::pair<i32, i32>> stack{{x, y}};
    while (!stack.empty()) {
        const auto [cx, cy] = stack.back();
        stack.pop_back();
        if (cx < minX || cx > maxX || cy < minY || cy > maxY || get(cx, cy) != target) continue;
        set(cx, cy, tile);
        ++changed;
        stack.push_back({cx + 1, cy});
        stack.push_back({cx - 1, cy});
        stack.push_back({cx, cy + 1});
        stack.push_back({cx, cy - 1});
    }
    return changed;
}

std::vector<CellRect> mergeCells(const TileLayer& layer) {
    // Collect cells per row, sorted.
    std::map<i32, std::vector<i32>> rows;
    layer.forEach([&](i32 x, i32 y, i32) { rows[y].push_back(x); });
    std::vector<CellRect> out;
    std::map<std::pair<i32, i32>, usize> open; // (x0, x1) -> rect still growing upward
    i32 prevY = std::numeric_limits<i32>::min();
    for (auto& [y, xs] : rows) {
        std::sort(xs.begin(), xs.end());
        std::map<std::pair<i32, i32>, usize> next;
        for (usize i = 0; i < xs.size();) {
            usize j = i;
            while (j + 1 < xs.size() && xs[j + 1] == xs[j] + 1) ++j;
            const std::pair<i32, i32> span{xs[i], xs[j]};
            const auto it = open.find(span);
            if (it != open.end() && prevY == y - 1) {
                out[it->second].y1 = y; // extend upward
                next[span] = it->second;
            } else {
                out.push_back({xs[i], y, xs[j], y});
                next[span] = out.size() - 1;
            }
            i = j + 1;
        }
        open = std::move(next);
        prevY = y;
    }
    return out;
}

} // namespace ayana::scene
