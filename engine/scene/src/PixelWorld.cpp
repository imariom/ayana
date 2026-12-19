#include "ayana/scene/PixelWorld.h"

#include "ayana/core/JobSystem.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>

namespace ayana::scene {

using namespace math;
using M = PixelMaterial;

namespace {

u32 mix(u32 x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
u32 hash3(u32 a, u32 b, u32 c) { return mix(a * 73856093u ^ mix(b * 19349663u ^ mix(c * 83492791u + 1u))); }
float unit(u32 h) { return static_cast<float>(h & 0xffffff) / 16777216.0f; }

// Shared by every pixel world: the workers that step its chunks.
JobSystem& workers() {
    static JobSystem jobs;
    return jobs;
}

u32 rgba(u32 r, u32 g, u32 b, u32 a) { return r | g << 8 | b << 16 | a << 24; }

// A cell's color: its material's, a little lighter or darker by where it is; fire flickers as it burns down.
u32 colorOf(M m, u32 x, u32 y, u8 life, u32 tick) {
    const float shade = 0.88f + 0.24f * unit(hash3(x, y, 7));
    const auto tint = [&](float r, float g, float b, u32 a) {
        return rgba(static_cast<u32>(std::min(r * shade, 255.0f)), static_cast<u32>(std::min(g * shade, 255.0f)), static_cast<u32>(std::min(b * shade, 255.0f)), a);
    };
    switch (m) {
    case M::Empty: return 0;
    case M::Stone: return tint(112, 104, 100, 255);
    case M::Sand: return tint(218, 182, 112, 255);
    case M::Water: return tint(52, 112, 205, 215);
    case M::Wood: return tint(118, 78, 44, 255);
    case M::Fire: {
        const float f = 0.6f + 0.4f * unit(hash3(x, y, tick)) * std::min(1.0f, static_cast<float>(life) / 40.0f);
        return rgba(255, static_cast<u32>(80 + 140 * f), static_cast<u32>(20 + 40 * f * f), 255);
    }
    case M::Smoke: return tint(92, 90, 96, std::min<u32>(40u + life * 2u, 170u));
    }
    return 0;
}

u64 settingsHash(const PixelWorld& w) {
    u64 h = 1469598103934665603ull;
    for (const u64 v : {u64{w.width}, u64{w.height}, static_cast<u64>(w.terrain), u64{w.seed}}) h = (h ^ v) * 1099511628211ull;
    return h | 1;
}

// One step's work on the cells: what every chunk being stepped shares.
struct Stepper {
    PixelWorld& w;
    u32 width, height, chunksX, chunksY;
    u8 stamp;
    std::vector<u8>& next; // which chunks are awake next step

    u32 index(u32 x, u32 y) const { return y * width + x; }
    M at(u32 x, u32 y) const { return static_cast<M>(w.cells[index(x, y)]); }
    bool inside(i64 x, i64 y) const { return x >= 0 && y >= 0 && x < width && y < height; }

    void wake(u32 x, u32 y) {
        const u32 cx = x / kPixelChunk, cy = y / kPixelChunk;
        for (i32 dy = -1; dy <= 1; ++dy)
            for (i32 dx = -1; dx <= 1; ++dx) {
                const i64 nx = static_cast<i64>(cx) + dx, ny = static_cast<i64>(cy) + dy;
                if (nx < 0 || ny < 0 || nx >= chunksX || ny >= chunksY) continue;
                // Only the chunk itself, or a neighbor when the cell is at its edge.
                if (dx != 0 && (x % kPixelChunk) != (dx < 0 ? 0u : kPixelChunk - 1)) continue;
                if (dy != 0 && (y % kPixelChunk) != (dy < 0 ? 0u : kPixelChunk - 1)) continue;
                std::atomic_ref<u8>(next[static_cast<usize>(ny * chunksX + nx)]).store(1, std::memory_order_relaxed);
            }
    }
    void changed(u32 x, u32 y, bool solidity) {
        const usize c = (y / kPixelChunk) * chunksX + x / kPixelChunk;
        std::atomic_ref<u32>(w.drawn[c]).fetch_add(1, std::memory_order_relaxed);
        if (solidity) std::atomic_ref<u32>(w.solids[c]).fetch_add(1, std::memory_order_relaxed);
        const u32 i = index(x, y);
        w.pixels[(height - 1 - y) * width + x] = colorOf(static_cast<M>(w.cells[i]), x, y, w.life[i], w.tick);
        wake(x, y);
    }
    void set(u32 x, u32 y, M m, u8 life) {
        const u32 i = index(x, y);
        const bool solidity = pixelSolid(static_cast<M>(w.cells[i])) != pixelSolid(m);
        w.cells[i] = static_cast<u8>(m);
        w.life[i] = life;
        w.stamps[i] = stamp;
        changed(x, y, solidity);
    }
    void swap(u32 ax, u32 ay, u32 bx, u32 by) {
        const u32 a = index(ax, ay), b = index(bx, by);
        const bool solidity = pixelSolid(static_cast<M>(w.cells[a])) != pixelSolid(static_cast<M>(w.cells[b]));
        std::swap(w.cells[a], w.cells[b]);
        std::swap(w.life[a], w.life[b]);
        w.stamps[a] = w.stamps[b] = stamp;
        changed(ax, ay, solidity);
        changed(bx, by, solidity);
    }

    // Where a falling cell may go: empty, or (sand) water, which it sinks through.
    bool open(i64 x, i64 y, bool sinks) const {
        if (!inside(x, y)) return false;
        const M m = at(static_cast<u32>(x), static_cast<u32>(y));
        return m == M::Empty || (sinks && (m == M::Water || m == M::Smoke)) || (!sinks && m == M::Smoke);
    }

    // How far straight down a falling cell goes this step: up to 8 cells, while the way is open (faster than one a
    // step, and no gaps between the grains of a stream). Never more than a chunk's width: chunks stepped at once stay apart.
    u32 fall(u32 x, u32 y, bool sinks) const {
        u32 d = 1;
        while (d < 8 && open(x, static_cast<i64>(y) - static_cast<i64>(d) - 1, sinks)) ++d;
        return d;
    }

    void cell(u32 x, u32 y) {
        const u32 i = index(x, y);
        if (w.stamps[i] == stamp) return; // moved here this step
        const M m = static_cast<M>(w.cells[i]);
        const u32 r = hash3(x, y, w.tick);
        const i32 side = (r & 1) ? 1 : -1;
        switch (m) {
        case M::Sand: {
            if (open(x, static_cast<i64>(y) - 1, true)) return swap(x, y, x, y - fall(x, y, true));
            for (const i32 d : {side, -side})
                if (open(static_cast<i64>(x) + d, static_cast<i64>(y) - 1, true)) return swap(x, y, static_cast<u32>(static_cast<i32>(x) + d), y - 1);
            return;
        }
        case M::Water: {
            // Below emptied just now, as a pool's column settles: out to the side first, if that was empty already. Else
            // every cell of a standing pool would follow the one below it down, and only its bottom row would ever spread.
            const bool below = open(x, static_cast<i64>(y) - 1, false);
            const bool settling = below && w.stamps[index(x, y - 1)] == stamp;
            if (below && !settling) return swap(x, y, x, y - fall(x, y, false));
            for (const i32 d : {side, -side}) {
                const i64 nx = static_cast<i64>(x) + d;
                if (open(nx, static_cast<i64>(y) - 1, false) && w.stamps[index(static_cast<u32>(nx), y - 1)] != stamp)
                    return swap(x, y, static_cast<u32>(nx), y - 1);
            }
            if (settling) return swap(x, y, x, y - 1);
            for (const i32 d : {side, -side})
                if (open(static_cast<i64>(x) + d, static_cast<i64>(y) - 1, false)) return swap(x, y, static_cast<u32>(static_cast<i32>(x) + d), y - 1);
            // Spread: as far as 4 cells along, while it's empty.
            for (const i32 d : {side, -side}) {
                i32 far = 0;
                while (far < 4 && open(static_cast<i64>(x) + d * (far + 1), y, false)) ++far;
                if (far > 0) return swap(x, y, static_cast<u32>(static_cast<i32>(x) + d * far), y);
            }
            return;
        }
        case M::Fire: {
            // Out in water; catches on wood around; burns down into smoke.
            bool drowned = false;
            for (const auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                const i64 nx = static_cast<i64>(x) + dx, ny = static_cast<i64>(y) + dy;
                if (!inside(nx, ny)) continue;
                const M n = at(static_cast<u32>(nx), static_cast<u32>(ny));
                if (n == M::Water) drowned = true;
                if (n == M::Wood && unit(hash3(static_cast<u32>(nx), static_cast<u32>(ny), w.tick * 3 + 1)) < w.fireSpread)
                    set(static_cast<u32>(nx), static_cast<u32>(ny), M::Fire, static_cast<u8>(60 + (r >> 8) % 80));
            }
            const u8 left = w.life[i];
            if (drowned || left <= 1) return set(x, y, unit(r >> 4) < 0.6f ? M::Smoke : M::Empty, static_cast<u8>(40 + (r >> 12) % 40));
            w.life[i] = static_cast<u8>(left - 1);
            changed(x, y, false); // it flickers
            if (open(x, static_cast<i64>(y) + 1, false) && unit(r >> 16) < 0.3f) set(x, y + 1, M::Fire, static_cast<u8>(left / 3)); // flames lick up
            return;
        }
        case M::Smoke: {
            const u8 left = w.life[i];
            if (left <= 1) return set(x, y, M::Empty, 0);
            w.life[i] = static_cast<u8>(left - 1);
            const auto rises = [&](i64 nx, i64 ny) { return inside(nx, ny) && at(static_cast<u32>(nx), static_cast<u32>(ny)) == M::Empty; };
            if (rises(x, static_cast<i64>(y) + 1)) return swap(x, y, x, y + 1);
            for (const i32 d : {side, -side})
                if (rises(static_cast<i64>(x) + d, static_cast<i64>(y) + 1)) return swap(x, y, static_cast<u32>(static_cast<i32>(x) + d), y + 1);
            changed(x, y, false); // thinning
            return;
        }
        default: return; // empty, stone and wood stay
        }
    }

    void chunk(u32 cx, u32 cy) {
        const u32 x0 = cx * kPixelChunk, y0 = cy * kPixelChunk;
        const u32 x1 = std::min(x0 + kPixelChunk, width), y1 = std::min(y0 + kPixelChunk, height);
        for (u32 y = y0; y < y1; ++y) { // from the bottom: what falls lands on what's already been stepped
            const bool right = ((y + w.tick) & 1) != 0;
            for (u32 k = x0; k < x1; ++k) cell(right ? k : x1 - 1 - (k - x0), y);
        }
    }
};

// Value noise along a line, smooth between whole numbers.
float noise1(float x, u32 seed) {
    const float f = x - std::floor(x);
    const auto at = [&](float i) { return unit(hash3(static_cast<u32>(static_cast<i32>(i)), seed, 11)); };
    const float s = f * f * (3.0f - 2.0f * f);
    return at(std::floor(x)) + (at(std::floor(x) + 1.0f) - at(std::floor(x))) * s;
}

void generate(PixelWorld& w) {
    const u32 W = w.width, H = w.height;
    std::fill(w.cells.begin(), w.cells.end(), static_cast<u8>(M::Empty));
    if (w.terrain == PixelTerrain::Empty) return;
    const auto put = [&](i64 x, i64 y, M m) {
        if (x >= 0 && y >= 0 && x < W && y < H) w.cells[static_cast<usize>(y) * W + static_cast<usize>(x)] = static_cast<u8>(m);
    };
    const float fw = static_cast<float>(W), fh = static_cast<float>(H);
    const u32 lake0 = W * 55 / 100, lake1 = W * 75 / 100;
    for (u32 x = 0; x < W; ++x) {
        const float u = static_cast<float>(x) / fw;
        float stone = fh * 0.22f + fh * 0.12f * (noise1(u * 5.0f, w.seed) - 0.5f) * 2.0f + fh * 0.04f * (noise1(u * 23.0f, w.seed + 1) - 0.5f);
        if (x > lake0 && x < lake1) { // the lake's bed: a dip
            const float t = static_cast<float>(x - lake0) / static_cast<float>(lake1 - lake0);
            stone -= fh * 0.09f * std::sin(t * kPi);
        }
        const float dunes = std::max(0.0f, fh * 0.07f * (noise1(u * 8.0f, w.seed + 2) - 0.35f)) + 3.0f;
        for (u32 y = 0; y < H; ++y) {
            const float fy = static_cast<float>(y);
            if (fy < stone) put(x, y, M::Stone);
            else if (fy < stone + dunes && (x <= lake0 || x >= lake1)) put(x, y, M::Sand);
        }
    }
    // The lake, filled up to its rim.
    const float level = fh * 0.22f;
    for (u32 x = lake0; x < lake1; ++x)
        for (u32 y = 0; y < static_cast<u32>(level); ++y)
            if (w.cells[static_cast<usize>(y) * W + x] == static_cast<u8>(M::Empty)) put(x, y, M::Water);
    // Trees of wood on the dunes: a trunk and a round crown.
    const u32 trees = std::max(3u, W / 90);
    for (u32 t = 0; t < trees; ++t) {
        const u32 x = static_cast<u32>(unit(hash3(t, w.seed, 21)) * fw);
        if (x < 20 || x + 20 > W || (x > lake0 - 20 && x < lake1 + 20)) continue;
        u32 ground = 0;
        for (u32 y = H; y-- > 0;)
            if (w.cells[static_cast<usize>(y) * W + x] != static_cast<u8>(M::Empty)) {
                ground = y;
                break;
            }
        const u32 tall = 30 + static_cast<u32>(unit(hash3(t, w.seed, 22)) * 40.0f);
        for (u32 y = ground; y < ground + tall; ++y)
            for (i32 dx = -2; dx <= 2; ++dx) put(static_cast<i64>(x) + dx, y, M::Wood);
        const i32 crown = 10 + static_cast<i32>(unit(hash3(t, w.seed, 23)) * 8.0f);
        for (i32 dy = -crown; dy <= crown; ++dy)
            for (i32 dx = -crown; dx <= crown; ++dx)
                if (dx * dx + dy * dy <= crown * crown) put(static_cast<i64>(x) + dx, static_cast<i64>(ground + tall) + dy, M::Wood);
    }
}

u32 nearCells(PixelWorld& w, const mat4& world, vec2 point, float radius, const std::function<bool(u32 x, u32 y)>& f) {
    const mat4 toLocal = inverse(world);
    const vec3 local = transformPoint(toLocal, {point.x, point.y, 0.0f});
    const float cell = std::max(w.cellSize, 1e-4f), r = radius / cell;
    const float cx = local.x / cell, cy = local.y / cell;
    u32 n = 0;
    for (i64 y = static_cast<i64>(std::floor(cy - r)); y <= static_cast<i64>(std::ceil(cy + r)); ++y)
        for (i64 x = static_cast<i64>(std::floor(cx - r)); x <= static_cast<i64>(std::ceil(cx + r)); ++x) {
            if (x < 0 || y < 0 || x >= w.width || y >= w.height) continue;
            const float dx = static_cast<float>(x) + 0.5f - cx, dy = static_cast<float>(y) + 0.5f - cy;
            if (dx * dx + dy * dy > r * r) continue;
            if (f(static_cast<u32>(x), static_cast<u32>(y))) ++n;
        }
    return n;
}

} // namespace

bool pixelSolid(PixelMaterial m) { return m == M::Stone || m == M::Wood || m == M::Sand; }

std::string_view pixelMaterialName(PixelMaterial m) {
    constexpr std::string_view names[] = {"empty", "stone", "sand", "water", "wood", "fire", "smoke"};
    return names[static_cast<usize>(m)];
}

bool pixelMaterialNamed(std::string_view name, PixelMaterial& m) {
    for (u8 i = 0; i <= static_cast<u8>(M::Smoke); ++i)
        if (pixelMaterialName(static_cast<M>(i)) == name) {
            m = static_cast<M>(i);
            return true;
        }
    return false;
}

void preparePixelWorld(PixelWorld& w) {
    const u64 want = settingsHash(w);
    const usize count = usize{w.width} * w.height;
    if (w.madeFor == want && w.cells.size() == count) return;
    w.madeFor = want;
    ++w.generation;
    w.cells.assign(count, 0);
    w.life.assign(count, 0);
    w.stamps.assign(count, 0);
    w.pixels.assign(count, 0);
    const u32 cx = (w.width + kPixelChunk - 1) / kPixelChunk, cy = (w.height + kPixelChunk - 1) / kPixelChunk;
    w.drawn.assign(usize{cx} * cy, 1);
    w.solids.assign(usize{cx} * cy, 1);
    w.awake.assign(usize{cx} * cy, 1);
    w.tick = 0;
    w.carry = 0.0f;
    generate(w);
    for (u32 y = 0; y < w.height; ++y)
        for (u32 x = 0; x < w.width; ++x) {
            const usize i = usize{y} * w.width + x;
            w.pixels[usize{w.height - 1 - y} * w.width + x] = colorOf(static_cast<M>(w.cells[i]), x, y, w.life[i], 0);
        }
}

void stepPixelWorld(PixelWorld& w) {
    if (w.cells.empty()) return;
    ++w.tick;
    const u32 cx = (w.width + kPixelChunk - 1) / kPixelChunk, cy = (w.height + kPixelChunk - 1) / kPixelChunk;
    std::vector<u8> next(usize{cx} * cy, 0);
    Stepper s{w, w.width, w.height, cx, cy, static_cast<u8>(w.tick % 251 + 1), next};
    // Row by row from the bottom, so that what's below has always moved first (else a stream would stall where a chunk
    // row stepped first sits on one stepped after); in each row the even chunks, then the odd ones, each set at once:
    // none of them neighbors, so cells moving next door never meet another thread's.
    std::vector<u32> due;
    for (u32 y = 0; y < cy; ++y)
        for (u32 parity = 0; parity < 2; ++parity) {
            due.clear();
            for (u32 x = parity; x < cx; x += 2)
                if (w.awake[usize{y} * cx + x]) due.push_back(y * cx + x);
            if (due.empty()) continue;
            if (due.size() == 1) {
                s.chunk(due[0] % cx, due[0] / cx);
                continue;
            }
            workers().parallelFor(static_cast<u32>(due.size()), 1, [&](u32 begin, u32 end) {
                for (u32 k = begin; k < end; ++k) s.chunk(due[k] % cx, due[k] / cx);
            });
        }
    // A chunk where fire burns or smoke thins stays awake.
    w.awake = std::move(next);
}

i64 pixelCellAt(const PixelWorld& w, const mat4& world, vec2 point) {
    const vec3 local = transformPoint(inverse(world), {point.x, point.y, 0.0f});
    const float cell = std::max(w.cellSize, 1e-4f);
    const auto x = static_cast<i64>(std::floor(local.x / cell)), y = static_cast<i64>(std::floor(local.y / cell));
    if (x < 0 || y < 0 || x >= w.width || y >= w.height || w.cells.empty()) return -1;
    return y * static_cast<i64>(w.width) + x;
}

u32 paintPixels(PixelWorld& w, const mat4& world, vec2 point, float radius, PixelMaterial material) {
    if (w.cells.empty()) return 0;
    const u32 cx = (w.width + kPixelChunk - 1) / kPixelChunk, cy = (w.height + kPixelChunk - 1) / kPixelChunk;
    Stepper s{w, w.width, w.height, cx, cy, 0, w.awake};
    return nearCells(w, world, point, std::max(radius, w.cellSize * 0.5f), [&](u32 x, u32 y) {
        if (static_cast<M>(w.cells[s.index(x, y)]) == material) return false;
        s.set(x, y, material, material == M::Fire ? static_cast<u8>(70 + hash3(x, y, w.tick) % 80) : material == M::Smoke ? u8{80} : u8{0});
        return true;
    });
}

u32 crumblePixels(PixelWorld& w, const mat4& world, vec2 point, float radius) {
    if (w.cells.empty()) return 0;
    const u32 cx = (w.width + kPixelChunk - 1) / kPixelChunk, cy = (w.height + kPixelChunk - 1) / kPixelChunk;
    Stepper s{w, w.width, w.height, cx, cy, 0, w.awake};
    return nearCells(w, world, point, radius, [&](u32 x, u32 y) {
        const M m = static_cast<M>(w.cells[s.index(x, y)]);
        if (m != M::Stone && m != M::Wood) return false;
        s.set(x, y, M::Sand, 0);
        return true;
    });
}

} // namespace ayana::scene
