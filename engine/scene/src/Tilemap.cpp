#include "ayana/scene/Tilemap.h"

#include <ayana/render/Sprite.h>
#include <ayana/render/TextureCache.h>

#include <algorithm>
#include <bit>
#include <map>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ayana::scene {

namespace {
constexpr i32 kShift = 5;
static_assert(TileLayer::kChunk == 1 << kShift);
constexpr usize cellIn(i32 x, i32 y) {
    return static_cast<usize>((y & (TileLayer::kChunk - 1)) * TileLayer::kChunk + (x & (TileLayer::kChunk - 1)));
}
} // namespace

i32 TileLayer::get(i32 x, i32 y) const {
    const auto it = m_chunks.find(key(x >> kShift, y >> kShift));
    return it == m_chunks.end() ? kEmpty : it->second.cells[cellIn(x, y)];
}

void TileLayer::set(i32 x, i32 y, i32 tile) {
    tile = std::max(tile, kEmpty);
    const u64 k = key(x >> kShift, y >> kShift);
    auto it = m_chunks.find(k);
    if (it == m_chunks.end()) {
        if (tile == kEmpty) return;
        it = m_chunks.try_emplace(k).first;
    }
    Chunk& chunk = it->second;
    i32& cell = chunk.cells[cellIn(x, y)];
    if (cell == tile) return;
    if (cell == kEmpty) {
        ++chunk.count;
        ++m_size;
    } else if (tile == kEmpty) {
        --chunk.count;
        --m_size;
    }
    cell = tile;
    chunk.drawn.sprites.reset();
    if (chunk.count == 0) m_chunks.erase(it);
}

void TileLayer::forEach(const std::function<void(i32, i32, i32)>& fn) const {
    for (const auto& [k, chunk] : m_chunks) {
        const i32 x0 = static_cast<i32>(static_cast<u32>(k >> 32)) * kChunk, y0 = static_cast<i32>(static_cast<u32>(k & 0xffffffffu)) * kChunk;
        for (i32 i = 0; i < kChunk * kChunk; ++i)
            if (const i32 tile = chunk.cells[static_cast<usize>(i)]; tile != kEmpty) fn(x0 + i % kChunk, y0 + i / kChunk, tile);
    }
}

bool TileLayer::operator==(const TileLayer& o) const {
    if (name != o.name || sortingLayer != o.sortingLayer || order != o.order || visible != o.visible || collision != o.collision ||
        castsShadows != o.castsShadows || tileset != o.tileset || normalMap != o.normalMap || tileWidth != o.tileWidth || tileHeight != o.tileHeight || margin != o.margin || spacing != o.spacing || opacity != o.opacity || !(tileSize == o.tileSize) || !(tileOffset == o.tileOffset) || columns != o.columns || rows != o.rows || m_size != o.m_size || m_chunks.size() != o.m_chunks.size())
        return false;
    return std::ranges::all_of(m_chunks, [&](const auto& entry) {
        const auto it = o.m_chunks.find(entry.first);
        return it != o.m_chunks.end() && it->second.cells == entry.second.cells;
    });
}

math::vec4 Tileset::uv(i32 tile, u32 width, u32 height) const {
    const auto column = static_cast<float>(tile % columns), row = static_cast<float>(tile / columns);
    if (tileWidth <= 0 || tileHeight <= 0 || width == 0 || height == 0) {
        const float w = 1.0f / static_cast<float>(columns), h = 1.0f / static_cast<float>(rows);
        return {column * w, row * h, column * w + w, row * h + h};
    }
    const float w = 1.0f / static_cast<float>(width), h = 1.0f / static_cast<float>(height);
    const float x = static_cast<float>(margin) + column * static_cast<float>(tileWidth + spacing);
    const float y = static_cast<float>(margin) + row * static_cast<float>(tileHeight + spacing);
    return {x * w, y * h, (x + static_cast<float>(tileWidth)) * w, (y + static_cast<float>(tileHeight)) * h};
}

void TileLayer::drawChunks(const render::CachedTexture& sheet, const Tileset& tiles, const TileGrid& grid, const CellRect& in,
                           const std::function<void(const DrawnChunk&)>& fn) const {
    if (tiles.columns <= 0 || tiles.rows <= 0) return;
    const std::array sheetGrid{tiles.columns, tiles.rows, tiles.tileWidth, tiles.tileHeight, tiles.margin, tiles.spacing};
    const math::vec4 region = sheet.inTexture({0.0f, 0.0f, 1.0f, 1.0f});
    const float cellHigh = grid.height;
    // The farthest line of the block at (0, 0), and each of its cells from there on: the same for every block, as they're
    // an even number of cells apart.
    const i32 top = std::max(grid.line(kChunk - 1, kChunk - 1), grid.line(0, kChunk - 1));
    const auto lineIn = [&](u16 i) { return top - grid.line(i % kChunk, i / kChunk); };
    std::vector<u16> farthestFirst; // the cells of a block, once one is made
    const auto draw = [&](i32 cx, i32 cy, const Chunk& chunk) {
        Drawn& d = chunk.drawn;
        if (!d.sprites || d.sheet != sheetGrid || d.shape != grid.shape || d.cellHeight != cellHigh || !(d.size == tileSize) || !(d.offset == tileOffset) || d.opacity != opacity || !(d.region == region)) {
            auto made = std::make_shared<render::SpriteChunk>();
            made->id = render::newSpriteChunkId();
            made->quads.reserve(static_cast<usize>(chunk.count));
            if (farthestFirst.empty()) {
                farthestFirst.resize(kChunk * kChunk);
                std::iota(farthestFirst.begin(), farthestFirst.end(), u16{0});
                std::ranges::sort(farthestFirst, {}, [&](u16 i) { return lineIn(i) * kChunk + i % kChunk; });
            }
            i32 started = 0;
            for (const u16 i : farthestFirst) {
                for (; started <= lineIn(i); ++started) d.lines[static_cast<usize>(started)] = static_cast<u16>(made->quads.size());
                const i32 cell = chunk.cells[static_cast<usize>(i)], tile = plain(cell);
                if (tile == kEmpty || tile >= i64{tiles.columns} * tiles.rows) continue;
                // Turned along its diagonal is a quarter turn of its mirror image; mirroring that afterwards mirrors the other way.
                const bool turned = (cell & kTurned) != 0, x = (cell & kFlipX) != 0, y = (cell & kFlipY) != 0;
                const float across = (turned ? !y : x) ? -1.0f : 1.0f, up = (turned ? x : y) ? -1.0f : 1.0f;
                const math::vec2 middle = grid.center(cx * kChunk + i % kChunk, cy * kChunk + i / kChunk);
                made->quads.push_back({{middle.x - 0.5f + tileOffset.x + tileSize.x * 0.5f, middle.y - cellHigh * 0.5f + tileOffset.y + tileSize.y * 0.5f},
                                       {across * (turned ? tileSize.y : tileSize.x), up * (turned ? tileSize.x : tileSize.y)},
                                       sheet.inTexture(tiles.uv(tile, sheet.width, sheet.height)),
                                       turned ? math::kHalfPi : 0.0f, std::clamp(opacity, 0.0f, 1.0f)});
            }
            for (; started <= kLines; ++started) d.lines[static_cast<usize>(started)] = static_cast<u16>(made->quads.size());
            d.sprites = std::move(made);
            d.sheet = sheetGrid;
            d.shape = grid.shape;
            d.cellHeight = cellHigh;
            d.size = tileSize;
            d.offset = tileOffset;
            d.opacity = opacity;
            d.region = region;
        }
        if (!d.sprites->quads.empty()) fn({cx * kChunk, cy * kChunk, d.sprites, grid.line(cx * kChunk, cy * kChunk) + top, d.lines});
    };
    const i32 x0 = in.x0 >> kShift, y0 = in.y0 >> kShift, x1 = in.x1 >> kShift, y1 = in.y1 >> kShift;
    struct Near {
        i32 x, y;
        const Chunk* chunk;
    };
    std::vector<Near> near;
    if ((i64{x1} - x0 + 1) * (i64{y1} - y0 + 1) < static_cast<i64>(m_chunks.size())) { // a small view of a big layer
        for (i32 y = y0; y <= y1; ++y)
            for (i32 x = x0; x <= x1; ++x)
                if (const auto it = m_chunks.find(key(x, y)); it != m_chunks.end()) near.push_back({x, y, &it->second});
    } else
        for (const auto& [k, chunk] : m_chunks) {
            const i32 x = static_cast<i32>(static_cast<u32>(k >> 32)), y = static_cast<i32>(static_cast<u32>(k & 0xffffffffu));
            if (x >= x0 && x <= x1 && y >= y0 && y <= y1) near.push_back({x, y, &chunk});
        }
    std::ranges::sort(near, {}, [&](const Near& n) { return std::pair{-i64{grid.line(n.x * 2, n.y * 2)}, n.x}; });
    for (const Near& n : near) draw(n.x, n.y, *n.chunk);
}

bool TileLayer::bounds(i32& minX, i32& minY, i32& maxX, i32& maxY) const {
    if (m_size == 0) return false;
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

i32 TileStamp::at(i32 x, i32 y) const {
    const i32 cx = ((x % width) + width) % width, cy = ((y % height) + height) % height;
    return tiles[static_cast<usize>(cy) * static_cast<usize>(width) + static_cast<usize>(cx)];
}

void TileLayer::paint(i32 x0, i32 y0, i32 x1, i32 y1, const TileStamp& stamp, i32 originX, i32 originY) {
    for (i32 y = std::min(y0, y1); y <= std::max(y0, y1); ++y)
        for (i32 x = std::min(x0, x1); x <= std::max(x0, x1); ++x)
            if (const i32 tile = stamp.at(x - originX, y - originY); tile != kEmpty) set(x, y, tile);
}

TileStamp TileLayer::copy(i32 x0, i32 y0, i32 x1, i32 y1) const {
    TileStamp s{std::abs(x1 - x0) + 1, std::abs(y1 - y0) + 1, {}};
    for (i32 y = std::min(y0, y1); y <= std::max(y0, y1); ++y)
        for (i32 x = std::min(x0, x1); x <= std::max(x0, x1); ++x) s.tiles.push_back(get(x, y));
    return s;
}

usize TileLayer::floodFill(i32 x, i32 y, i32 tile, i32 around, const TileGrid& grid) {
    if (get(x, y) == tile) return 0;
    const std::vector<std::pair<i32, i32>> cells = connected(x, y, around, grid);
    for (const auto& [cx, cy] : cells) set(cx, cy, tile);
    return cells.size();
}

std::vector<std::pair<i32, i32>> TileLayer::connected(i32 x, i32 y, i32 around, const TileGrid& grid) const {
    return connected(x, y, around, [target = get(x, y)](i32 tile) { return tile == target; }, grid);
}

std::vector<std::pair<i32, i32>> TileLayer::connected(i32 x, i32 y, i32 around, const std::function<bool(i32 tile)>& like, const TileGrid& grid) const {
    // Region: the layer's bounds grown by `around`, stretched to include the
    // clicked cell if it lies outside (an empty layer gives around around the click).
    i32 minX = x, minY = y, maxX = x, maxY = y;
    if (i32 a, b, c, d; bounds(a, b, c, d)) {
        minX = a;
        minY = b;
        maxX = c;
        maxY = d;
    }
    minX = std::min(minX - around, x);
    minY = std::min(minY - around, y);
    maxX = std::max(maxX + around, x);
    maxY = std::max(maxY + around, y);
    std::vector<std::pair<i32, i32>> found;
    std::unordered_set<u64> seen;
    std::vector<std::pair<i32, i32>> stack{{x, y}};
    while (!stack.empty()) {
        const auto [cx, cy] = stack.back();
        stack.pop_back();
        if (cx < minX || cx > maxX || cy < minY || cy > maxY || !like(get(cx, cy))) continue;
        if (!seen.insert(key(cx, cy)).second) continue;
        found.push_back({cx, cy});
        for (i32 side = 0; side < grid.sides(); ++side) {
            const Cell next = grid.neighbor({cx, cy}, side);
            stack.push_back({next.x, next.y});
        }
    }
    return found;
}

std::vector<std::vector<CellCorner>> outlineSquares(const TileLayer& layer); // TileGrid.cpp calls it

std::vector<std::vector<CellCorner>> outlineSquares(const TileLayer& layer) {
    // Every edge between a cell and an empty one, by where it starts, going with the cell on its left.
    constexpr i32 kDx[4] = {1, 0, -1, 0}, kDy[4] = {0, 1, 0, -1}; // right, up, left, down
    std::map<std::pair<i32, i32>, u8> edges;                        // a bit for each direction that starts there
    const auto empty = [&](i32 x, i32 y) { return layer.get(x, y) < 0; };
    layer.forEach([&](i32 x, i32 y, i32) {
        if (empty(x, y - 1)) edges[{x, y}] |= 1u << 0;
        if (empty(x + 1, y)) edges[{x + 1, y}] |= 1u << 1;
        if (empty(x, y + 1)) edges[{x + 1, y + 1}] |= 1u << 2;
        if (empty(x - 1, y)) edges[{x, y + 1}] |= 1u << 3;
    });
    std::vector<std::vector<CellCorner>> loops;
    while (!edges.empty()) {
        // The first corner has nothing left of it or below it in its loop, so it's never in the middle of a run.
        const std::pair<i32, i32> start = edges.begin()->first;
        std::pair<i32, i32> at = start;
        int direction = -1;
        std::vector<CellCorner> loop;
        do {
            const auto it = edges.find(at);
            int next = -1;
            if (direction < 0) next = std::countr_zero(it->second);
            else // left first, which stays with the same cell where two touch at a corner
                for (const int turn : {1, 0, 3})
                    if (const int d = (direction + turn) % 4; it->second & (1u << d)) {
                        next = d;
                        break;
                    }
            it->second = static_cast<u8>(it->second & ~(1u << next));
            if (it->second == 0) edges.erase(it);
            if (next != direction) loop.push_back({at.first, at.second});
            direction = next;
            at = {at.first + kDx[next], at.second + kDy[next]};
        } while (at != start);
        loops.push_back(std::move(loop));
    }
    return loops;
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

bool tileBounds(const Tilemap& map, CellRect& out) {
    bool any = false;
    for (const TileLayer& layer : map.layers) {
        CellRect c{};
        if (!layer.visible || !layer.bounds(c.x0, c.y0, c.x1, c.y1)) continue;
        out = any ? CellRect{std::min(out.x0, c.x0), std::min(out.y0, c.y0), std::max(out.x1, c.x1), std::max(out.y1, c.y1)} : c;
        any = true;
    }
    return any;
}

bool tileExtent(const Tilemap& map, math::vec4& out) {
    const TileGrid grid = map.cells();
    if (grid.square()) {
        CellRect c{};
        if (!tileBounds(map, c)) return false;
        out = {static_cast<float>(c.x0), static_cast<float>(c.y0), static_cast<float>(c.x1) + 1.0f, static_cast<float>(c.y1) + 1.0f};
        return true;
    }
    bool any = false;
    const math::vec2 half{0.5f, grid.height * 0.5f};
    for (const TileLayer& layer : map.layers)
        if (layer.visible)
            layer.forEach([&](i32 x, i32 y, i32) {
                const math::vec2 low = grid.center(x, y) - half, high = low + half * 2.0f;
                out = any ? math::vec4{std::min(out.x, low.x), std::min(out.y, low.y), std::max(out.z, high.x), std::max(out.w, high.y)}
                          : math::vec4{low.x, low.y, high.x, high.y};
                any = true;
            });
    return any;
}

} // namespace ayana::scene
