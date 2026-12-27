#include "ayana/scene/Pathfinding.h"

#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_map>

namespace ayana::scene {

namespace {
u64 key(i32 x, i32 y) { return (u64{static_cast<u32>(x)} << 32) | static_cast<u32>(y); }
constexpr float kDiagonal = 1.41421356f;

// Octile distance: exact on an open grid with diagonals, so A* stays optimal.
float heuristic(const TileGrid& grid, Cell a, Cell b, bool diagonal) {
    if (grid.hexagonal()) return static_cast<float>(grid.distance(a, b));
    const float dx = static_cast<float>(std::abs(a.x - b.x)), dy = static_cast<float>(std::abs(a.y - b.y));
    return diagonal ? std::max(dx, dy) + (kDiagonal - 1.0f) * std::min(dx, dy) : dx + dy;
}
} // namespace

std::vector<Cell> findPath(const std::function<bool(i32, i32)>& blocked, Cell start, Cell goal, const PathOptions& o) {
    const bool diagonal = o.diagonal && !o.grid.hexagonal();
    const auto inside = [&](i32 x, i32 y) { return x >= o.min.x && x <= o.max.x && y >= o.min.y && y <= o.max.y; };
    if (!inside(goal.x, goal.y) || !inside(start.x, start.y) || blocked(goal.x, goal.y)) return {};
    if (start == goal) return {goal};
    struct Node {
        float f;
        float g;
        Cell cell;
        u64 order; // ties by insertion: the same path every run
    };
    const auto worse = [](const Node& a, const Node& b) { return a.f != b.f ? a.f > b.f : a.order > b.order; };
    std::priority_queue<Node, std::vector<Node>, decltype(worse)> open(worse);
    std::unordered_map<u64, float> best;     // cheapest g found per cell
    std::unordered_map<u64, Cell> cameFrom;
    u64 order = 0;
    open.push({heuristic(o.grid, start, goal, diagonal), 0.0f, start, order++});
    best[key(start.x, start.y)] = 0.0f;
    usize visited = 0;
    static constexpr i32 kStraight[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    static constexpr i32 kCorner[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    while (!open.empty() && visited < o.maxVisited) {
        const Node n = open.top();
        open.pop();
        if (n.g > best[key(n.cell.x, n.cell.y)]) continue; // a stale entry
        if (n.cell == goal) {
            std::vector<Cell> path{goal};
            for (Cell c = goal; !(c == start);) {
                c = cameFrom[key(c.x, c.y)];
                path.push_back(c);
            }
            std::reverse(path.begin(), path.end());
            return path;
        }
        ++visited;
        const auto relax = [&](i32 x, i32 y, float step) {
            if (!inside(x, y) || blocked(x, y)) return;
            const float g = n.g + step;
            const u64 k = key(x, y);
            const auto it = best.find(k);
            if (it != best.end() && it->second <= g) return;
            best[k] = g;
            cameFrom[k] = n.cell;
            open.push({g + heuristic(o.grid, {x, y}, goal, diagonal), g, {x, y}, order++});
        };
        if (o.grid.hexagonal())
            for (i32 side = 0; side < o.grid.sides(); ++side) {
                const Cell next = o.grid.neighbor(n.cell, side);
                relax(next.x, next.y, 1.0f);
            }
        else
            for (const auto& d : kStraight) relax(n.cell.x + d[0], n.cell.y + d[1], 1.0f);
        if (diagonal)
            for (const auto& d : kCorner)
                if (!blocked(n.cell.x + d[0], n.cell.y) && !blocked(n.cell.x, n.cell.y + d[1])) // no corner cutting
                    relax(n.cell.x + d[0], n.cell.y + d[1], kDiagonal);
    }
    return {};
}

bool tileBlocked(const Tilemap& map, i32 x, i32 y) {
    for (const TileLayer& l : map.layers)
        if (l.collision && l.get(x, y) != TileLayer::kEmpty) return true;
    return false;
}

PathOptions tilemapPathOptions(const Tilemap& map, Cell start, Cell goal, bool diagonal, i32 margin) {
    PathOptions o;
    o.diagonal = diagonal;
    o.grid = map.cells();
    o.min = {std::min(start.x, goal.x), std::min(start.y, goal.y)};
    o.max = {std::max(start.x, goal.x), std::max(start.y, goal.y)};
    for (const TileLayer& l : map.layers) {
        i32 x0, y0, x1, y1;
        if (!l.collision || !l.bounds(x0, y0, x1, y1)) continue;
        o.min = {std::min(o.min.x, x0), std::min(o.min.y, y0)};
        o.max = {std::max(o.max.x, x1), std::max(o.max.y, y1)};
    }
    o.min = {o.min.x - margin, o.min.y - margin};
    o.max = {o.max.x + margin, o.max.y + margin};
    return o;
}

} // namespace ayana::scene
