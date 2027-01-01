#include "ayana/assets/Terrain.h"

#include <functional>
#include <tuple>

// Caves in a landscape (TODO 9.16, D-468). What's rock is where both the hills and the caves say so: the smaller of how far below the ground a place is, and how far from
// a cave. Its surface is found in tetrahedra, six to a cube, in which both are flat. They're split as the ground's squares are, along which the hills are flat, so what it gives for the hills are
// the ground's own triangles, and the two fit without a gap.
namespace ayana::assets {

using math::vec2;
using math::vec3;
using Caves = TerrainData::Caves;

namespace {
constexpr i32 kBlock = static_cast<i32>(Caves::kBlock);
constexpr float kFar = Caves::kReach - 0.02f; // less: a cave is near

float stepsOf(u8 b) { return b == 255 ? Caves::kReach : (static_cast<float>(b) - 128.0f) * (Caves::kReach / 127.0f); }
usize inBlock(i32 x, i32 up, i32 z) { return static_cast<usize>((up % kBlock) * kBlock * kBlock + (z % kBlock) * kBlock + x % kBlock); }

// Neighbors are mostly in the same block.
struct Reader {
    const Caves& caves;
    std::array<u16, 3> last{0xFFFF, 0xFFFF, 0xFFFF};
    const Caves::Block* block = nullptr;
    float operator()(i32 x, i32 up, i32 z) {
        if (x < 0 || up < 0 || z < 0) return Caves::kReach;
        const std::array<u16, 3> at{static_cast<u16>(x / kBlock), static_cast<u16>(up / kBlock), static_cast<u16>(z / kBlock)};
        if (at != last) {
            const auto it = caves.blocks.find(at);
            block = it == caves.blocks.end() ? nullptr : &it->second;
            last = at;
        }
        return block ? stepsOf((*block)[inBlock(x, up, z)]) : Caves::kReach;
    }
};

float random(i32 x, i32 y, i32 z) {
    u32 h = static_cast<u32>(x) * 374761393u + static_cast<u32>(y) * 668265263u + static_cast<u32>(z) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFFu) / 16777215.0f;
}
float noise(vec3 p) { // 0 to 1, about one bump a unit
    const vec3 low{std::floor(p.x), std::floor(p.y), std::floor(p.z)}, f = p - low;
    const i32 x = static_cast<i32>(low.x), y = static_cast<i32>(low.y), z = static_cast<i32>(low.z);
    const auto ease = [](float t) { return t * t * (3.0f - 2.0f * t); };
    const float u = ease(f.x), v = ease(f.y), w = ease(f.z);
    const auto flat = [&](i32 k) { return std::lerp(std::lerp(random(x, y, k), random(x + 1, y, k), u), std::lerp(random(x, y + 1, k), random(x + 1, y + 1, k), u), v); };
    return std::lerp(flat(z), flat(z + 1), w);
}

// For the points from..to, both counted: 1, a square around it is Cut; 2, it's a hole.
std::vector<u8> leftOut(const TerrainData& t, u32 x0, u32 z0, u32 x1, u32 z1) {
    if (t.holes.empty() && t.caves.empty()) return {};
    const u32 wide = x1 - x0 + 1, most = t.points() - 1;
    std::vector<u8> out(static_cast<usize>(wide) * (z1 - z0 + 1), 0);
    bool any = false;
    if (!t.holes.empty())
        for (u32 z = z0; z <= z1; ++z)
            for (u32 x = x0; x <= x1; ++x)
                if (t.holes[t.at(x, z)]) out[(z - z0) * wide + x - x0] = 2, any = true;
    if (!t.caves.empty()) {
        // Only squares by a block can be near a cave.
        const u32 across = most / Caves::kBlock + 1;
        std::vector<bool> has(static_cast<usize>(across) * across, false);
        for (const auto& [at, block] : t.caves.blocks)
            if (at[0] < across && at[2] < across) has[static_cast<usize>(at[2]) * across + at[0]] = true;
        Reader cave{t.caves};
        const float levels = static_cast<float>(t.caves.levels);
        for (u32 z = z0 > 0 ? z0 - 1 : 0; z <= std::min(z1, most - 1); ++z)
            for (u32 x = x0 > 0 ? x0 - 1 : 0; x <= std::min(x1, most - 1); ++x) {
                const u32 bx = x / Caves::kBlock, bz = z / Caves::kBlock, cx = (x + 1) / Caves::kBlock, cz = (z + 1) / Caves::kBlock;
                if (!has[static_cast<usize>(bz) * across + bx] && !has[static_cast<usize>(bz) * across + cx] && !has[static_cast<usize>(cz) * across + bx] && !has[static_cast<usize>(cz) * across + cx]) continue;
                const float h[] = {t.height(x, z), t.height(x + 1, z), t.height(x, z + 1), t.height(x + 1, z + 1)};
                const auto [low, high] = std::minmax_element(std::begin(h), std::end(h));
                bool near = false;
                for (i32 k = static_cast<i32>(std::floor(*low * levels)); k <= static_cast<i32>(std::floor(*high * levels)) + 1 && !near; ++k)
                    for (i32 i = 0; i < 4; ++i) near |= cave(static_cast<i32>(x) + (i & 1), k, static_cast<i32>(z) + (i >> 1)) < kFar;
                if (!near) continue;
                any = true;
                for (u32 i = 0; i < 4; ++i)
                    if (const u32 px = x + (i & 1), pz = z + (i >> 1); px >= x0 && px <= x1 && pz >= z0 && pz <= z1) out[(pz - z0) * wide + px - x0] |= 1;
            }
    }
    if (!any) out.clear();
    return out;
}

bool inHole(const TerrainData& t, float x, float z) { // in squares: a triangle with one of a hole's points
    if (t.holes.empty()) return false;
    const u32 i = std::min(static_cast<u32>(x), t.points() - 2), j = std::min(static_cast<u32>(z), t.points() - 2);
    const bool right = x - static_cast<float>(i) > z - static_cast<float>(j);
    return t.holes[t.at(i, j)] || t.holes[t.at(i + 1, j + 1)] || t.holes[right ? t.at(i + 1, j) : t.at(i, j + 1)];
}
} // namespace

float Caves::at(i32 x, i32 up, i32 z) const { return Reader{*this}(x, up, z); }

float Caves::between(vec3 p) const {
    Reader cave{*this};
    const i32 x = static_cast<i32>(std::floor(p.x)), y = static_cast<i32>(std::floor(p.y)), z = static_cast<i32>(std::floor(p.z));
    const float u = p.x - std::floor(p.x), v = p.y - std::floor(p.y), w = p.z - std::floor(p.z);
    // As caveMesh() has it: from the cube's first corner to its last, along the longest way first.
    std::array<std::pair<float, i32>, 3> ways{{{u, 0}, {v, 1}, {w, 2}}};
    std::ranges::sort(ways, std::greater{});
    i32 at[3] = {x, y, z};
    float before = 1.0f, sum = 0.0f;
    for (const auto& [part, axis] : ways) {
        sum += cave(at[0], at[1], at[2]) * (before - part);
        before = part;
        ++at[axis];
    }
    return sum + cave(at[0], at[1], at[2]) * before;
}

bool TerrainData::openAt(vec2 place) const {
    const float most = static_cast<float>(points() - 1), x = std::clamp(place.x, 0.0f, 1.0f) * most, z = std::clamp(place.y, 0.0f, 1.0f) * most;
    if (inHole(*this, x, z)) return true;
    return !caves.empty() && caves.between({x, heightAt(place) * static_cast<float>(caves.levels), z}) < 0.0f;
}

bool TerrainData::solidAt(vec2 place, float up) const {
    if (up > heightAt(place)) return false;
    if (holes.empty() && caves.empty()) return true;
    const float most = static_cast<float>(points() - 1), x = std::clamp(place.x, 0.0f, 1.0f) * most, z = std::clamp(place.y, 0.0f, 1.0f) * most;
    if (!caves.empty() && caves.between({x, up * static_cast<float>(caves.levels), z}) < 0.0f) return false;
    return !inHole(*this, x, z);
}

TerrainArea dig(TerrainData& t, const TerrainDig& ball, float aspect) {
    const vec3 p = ball.place;
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) || !(ball.radius > 0.0f)) return {};
    if (ball.fill && t.caves.empty()) return {};
    const float most = static_cast<float>(t.points() - 1);
    if (t.caves.empty()) t.caves.levels = static_cast<u32>(std::clamp(std::isfinite(aspect) ? aspect * most : 1.0f, 4.0f, static_cast<float>(Caves::kMostLevels)));
    const float r = std::clamp(ball.radius, 0.75f, 48.0f), rough = std::clamp(ball.rough, 0.0f, 1.0f), reach = r * (1.0f + rough) + Caves::kReach;
    const vec3 middle{p.x * most, p.y * static_cast<float>(t.caves.levels), p.z * most};
    // The ground's sides and its lowest places stay closed: there's nothing behind them.
    const auto low = [&](float c, i32 least) { return std::max(static_cast<i32>(std::floor(c - reach)), least); };
    const auto high = [&](float c, i32 last) { return std::min(static_cast<i32>(std::ceil(c + reach)), last); };
    const i32 end = static_cast<i32>(t.points()) - 2, x0 = low(middle.x, 1), x1 = high(middle.x, end), z0 = low(middle.z, 1), z1 = high(middle.z, end), y0 = low(middle.y, 2), y1 = high(middle.y, static_cast<i32>(t.caves.levels) + 2);
    if (x0 > x1 || z0 > z1 || y0 > y1) return {};
    for (i32 by = y0 / kBlock; by <= y1 / kBlock; ++by)
        for (i32 bz = z0 / kBlock; bz <= z1 / kBlock; ++bz)
            for (i32 bx = x0 / kBlock; bx <= x1 / kBlock; ++bx) {
                const std::array<u16, 3> key{static_cast<u16>(bx), static_cast<u16>(by), static_cast<u16>(bz)};
                auto it = t.caves.blocks.find(key);
                if (it == t.caves.blocks.end() && ball.fill) continue;
                Caves::Block block;
                if (it == t.caves.blocks.end()) block.fill(255);
                else block = it->second;
                for (i32 y = std::max(y0, by * kBlock); y <= std::min(y1, by * kBlock + kBlock - 1); ++y)
                    for (i32 z = std::max(z0, bz * kBlock); z <= std::min(z1, bz * kBlock + kBlock - 1); ++z)
                        for (i32 x = std::max(x0, bx * kBlock); x <= std::min(x1, bx * kBlock + kBlock - 1); ++x) {
                            const vec3 at{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
                            const float uneven = rough > 0.0f ? (noise(at * 0.37f) * 0.65f + noise(at * 0.9f) * 0.35f - 0.5f) * 2.0f * rough : 0.0f;
                            const u8 away = caveByte(math::length(at - middle) - r * (1.0f + uneven));
                            u8& now = block[inBlock(x, y, z)];
                            now = ball.fill ? std::max(now, static_cast<u8>(away == 0 ? 255 : 256 - away)) : std::min(now, away);
                        }
                const bool any = std::ranges::any_of(block, [](u8 b) { return b < 255; });
                if (any) t.caves.blocks[key] = block;
                else if (it != t.caves.blocks.end()) t.caves.blocks.erase(it);
            }
    if (t.caves.empty()) t.caves.levels = 0;
    return {static_cast<u32>(x0), static_cast<u32>(z0), static_cast<u32>(x1 + 1), static_cast<u32>(z1 + 1)};
}

std::vector<u8> pointsLeftOut(const TerrainData& t) { return leftOut(t, 0, 0, t.points() - 1, t.points() - 1); }

std::vector<TerrainSquare> squaresOf(const TerrainData& t, u32 cx, u32 cz) {
    constexpr u32 kChunk = TerrainData::kChunk, kSide = kChunk + 1;
    const std::vector<u8> points = leftOut(t, cx * kChunk, cz * kChunk, (cx + 1) * kChunk, (cz + 1) * kChunk);
    if (points.empty()) return {};
    std::vector<TerrainSquare> out(static_cast<usize>(kChunk) * kChunk);
    for (u32 z = 0; z < kChunk; ++z)
        for (u32 x = 0; x < kChunk; ++x) {
            const usize a = z * kSide + x;
            const u32 across = points[a] | points[a + kSide + 1], left = across | points[a + kSide], right = across | points[a + 1];
            out[z * kChunk + x] = !((left | right) & 2) ? ((left | right) & 1 ? TerrainSquare::Cut : TerrainSquare::Ground)
                                  : left == 0           ? TerrainSquare::Left
                                  : right == 0          ? TerrainSquare::Right
                                                        : TerrainSquare::Open;
        }
    return out;
}

CaveMesh caveMesh(const TerrainData& t, vec3 size, float lowest, u32 cx, u32 cz) {
    CaveMesh out;
    if (t.caves.empty()) return out;
    constexpr i32 kChunk = static_cast<i32>(TerrainData::kChunk);
    const std::vector<TerrainSquare> squares = squaresOf(t, cx, cz);
    const i32 x0 = static_cast<i32>(cx) * kChunk, z0 = static_cast<i32>(cz) * kChunk, last = static_cast<i32>(t.points()) - 1;
    const float most = static_cast<float>(last), levels = static_cast<float>(t.caves.levels);
    const vec3 step{size.x / most, size.y / levels, size.z / most};
    Reader cave{t.caves};
    const auto height = [&](i32 x, i32 z) { return t.height(static_cast<u32>(x), static_cast<u32>(z)) * levels; }; // in steps
    const auto pointNormal = [&](i32 x, i32 z) { // as the ground's own mesh has it
        const i32 l = std::max(x - 1, 0), r = std::min(x + 1, last), b = std::max(z - 1, 0), f = std::min(z + 1, last);
        return math::normalize(vec3{(height(l, z) - height(r, z)) * step.y / (static_cast<float>(r - l) * step.x), 1.0f, (height(x, b) - height(x, f)) * step.y / (static_cast<float>(f - b) * step.z)});
    };
    const auto wallNormal = [&](i32 x, i32 y, i32 z) { // towards the cave
        return vec3{(cave(x - 1, y, z) - cave(x + 1, y, z)) / step.x, (cave(x, y - 1, z) - cave(x, y + 1, z)) / step.y, (cave(x, y, z - 1) - cave(x, y, z + 1)) / step.z};
    };
    // The steps up where blocks are, by column.
    std::map<std::pair<i32, i32>, std::vector<i32>> columns;
    for (const auto& [at, block] : t.caves.blocks)
        if ((at[0] + 1) * kBlock >= x0 && at[0] * kBlock <= x0 + kChunk && (at[2] + 1) * kBlock >= z0 && at[2] * kBlock <= z0 + kChunk) columns[{at[0], at[2]}].push_back(at[1]);
    if (columns.empty() && std::ranges::none_of(squares, [](TerrainSquare s) { return s == TerrainSquare::Cut; })) return out;

    struct Corner {
        vec3 at;            // in steps
        float ground, cave; // how far it's below the ground, and outside a cave
    };
    // Corners are shared by where they are: two triangles side by side work out the same place to the last bit.
    std::map<std::tuple<float, float, float, bool>, u32> made;
    const auto corner = [&](vec3 p, bool wall) {
        const auto [it, isNew] = made.try_emplace({p.x, p.y, p.z, wall}, static_cast<u32>(out.corners.size()));
        if (!isNew) return it->second;
        CaveMesh::Corner v;
        v.position = {(p.x / most - 0.5f) * size.x, lowest + p.y * step.y, (p.z / most - 0.5f) * size.z};
        if (wall) {
            const i32 x = static_cast<i32>(std::floor(p.x)), y = static_cast<i32>(std::floor(p.y)), z = static_cast<i32>(std::floor(p.z));
            const float u = p.x - static_cast<float>(x), h = p.y - static_cast<float>(y), w = p.z - static_cast<float>(z);
            vec3 n{};
            for (i32 i = 0; i < 8; ++i)
                if (const float part = (i & 1 ? u : 1.0f - u) * (i & 2 ? w : 1.0f - w) * (i & 4 ? h : 1.0f - h); part > 0.0f) n = n + wallNormal(x + (i & 1), y + (i >> 2), z + (i >> 1 & 1)) * part;
            v.normal = math::length(n) > 1e-5f ? math::normalize(n) : vec3{0, 1, 0};
            const float below = (t.heightAt({p.x / most, p.z / most}) * levels - p.y) * step.y;
            v.uv = {2.0f + 1.0f - std::exp(-std::max(below - 0.5f, 0.0f) / 5.0f), 0.0f};
        } else {
            const i32 i = std::clamp(static_cast<i32>(p.x), 0, last - 1), j = std::clamp(static_cast<i32>(p.z), 0, last - 1);
            const float u = p.x - static_cast<float>(i), w = p.z - static_cast<float>(j);
            const vec3 n00 = pointNormal(i, j), n11 = pointNormal(i + 1, j + 1);
            v.normal = math::normalize(u > w ? n00 * (1.0f - u) + pointNormal(i + 1, j) * (u - w) + n11 * w : n00 * (1.0f - w) + pointNormal(i, j + 1) * (w - u) + n11 * u);
            v.uv = {p.x / most, p.z / most};
        }
        out.corners.push_back(v);
        return it->second;
    };
    // Where a value is 0 between two places: the same whichever is given first.
    const auto between = [](const Corner& one, const Corner& other, float Corner::* value) {
        const bool swap = std::tie(other.at.x, other.at.y, other.at.z) < std::tie(one.at.x, one.at.y, one.at.z);
        const Corner &a = swap ? other : one, &b = swap ? one : other;
        const float part = a.*value / (a.*value - b.*value);
        return Corner{a.at + (b.at - a.at) * part, a.ground + (b.ground - a.ground) * part, a.cave + (b.cave - a.cave) * part};
    };
    // In a tetrahedron both are flat. What shows is the hills' piece outside the caves, and the caves' below the hills: each is cut by the other, exactly.
    Corner mouth[2]; // where the two meet in this one: the hills' piece says, and the cave's takes the same points
    usize met = 0;
    const auto piece = [&](const Corner* const (&four)[4], float Corner::* of, float Corner::* by, bool wall) {
        const Corner *in[4], *air[4];
        usize solid = 0, empty = 0;
        vec3 from{}, to{};
        for (const Corner* c : four)
            if (c->*of > 0.0f) in[solid++] = c, from = from + c->at;
            else air[empty++] = c, to = to + c->at;
        if (solid == 0 || empty == 0) return;
        Corner whole[4];
        usize sides = 0;
        if (solid == 2) whole[0] = between(*in[0], *air[0], of), whole[1] = between(*in[0], *air[1], of), whole[2] = between(*in[1], *air[1], of), whole[3] = between(*in[1], *air[0], of), sides = 4;
        else
            for (usize i = 0; i < 3; ++i) whole[sides++] = solid == 1 ? between(*in[0], *air[i], of) : between(*in[i], *air[0], of);
        Corner left[8];
        usize count = 0;
        for (usize i = 0; i < sides; ++i) {
            const Corner &a = whole[i], &b = whole[(i + 1) % sides];
            if (a.*by > 0.0f) left[count++] = a;
            if ((a.*by > 0.0f) == (b.*by > 0.0f)) continue;
            Corner& edge = left[count++] = between(a, b, by);
            if (!wall) {
                if (met < 2) mouth[met++] = edge;
            } else if (met > 0) {
                edge = met > 1 && math::length(mouth[1].at - edge.at) < math::length(mouth[0].at - edge.at) ? mouth[1] : mouth[0];
            }
        }
        const vec3 outwards = (to * (1.0f / static_cast<float>(empty)) - from * (1.0f / static_cast<float>(solid))) * step;
        for (usize i = 2; i < count; ++i) {
            const vec3 across = math::cross((left[i - 1].at - left[0].at) * step, (left[i].at - left[0].at) * step);
            const bool turned = math::dot(across, outwards) < 0.0f;
            const u32 a = corner(left[0].at, wall), b = corner(left[i - 1].at, wall), c = corner(left[i].at, wall);
            if (a != b && b != c && a != c) out.indices.insert(out.indices.end(), {a, turned ? c : b, turned ? b : c});
        }
    };
    const auto cube = [&](i32 x, i32 y, i32 z) {
        Corner all[8];
        bool hills = false, sky = false, rock = false, air = false;
        for (i32 i = 0; i < 8; ++i) {
            const i32 cx = x + (i & 1), cy = y + (i >> 2), cz = z + (i >> 1 & 1);
            all[i] = {{static_cast<float>(cx), static_cast<float>(cy), static_cast<float>(cz)}, height(cx, cz) - static_cast<float>(cy), cave(cx, cy, cz)};
            (all[i].ground > 0.0f ? hills : sky) = true;
            (all[i].cave > 0.0f ? rock : air) = true;
        }
        if (!hills || !rock || (!sky && !air)) return;
        static constexpr i32 kWays[6][2] = {{1, 3}, {1, 5}, {2, 3}, {2, 6}, {4, 5}, {4, 6}}; // from the first corner to the last, by two others
        for (const auto& way : kWays) {
            const Corner* const four[4] = {&all[0], &all[way[0]], &all[way[1]], &all[7]};
            met = 0;
            if (sky) piece(four, &Corner::ground, &Corner::cave, false);
            if (air) piece(four, &Corner::cave, &Corner::ground, true);
        }
    };
    std::vector<i32> ups;
    for (i32 z = z0; z < z0 + kChunk; ++z)
        for (i32 x = x0; x < x0 + kChunk; ++x) {
            const TerrainSquare kind = squares.empty() ? TerrainSquare::Ground : squares[static_cast<usize>((z - z0) * kChunk + x - x0)];
            const float h[] = {height(x, z), height(x + 1, z), height(x, z + 1), height(x + 1, z + 1)};
            const auto [low, high] = std::minmax_element(std::begin(h), std::end(h));
            const i32 first = static_cast<i32>(std::floor(*low)), final = static_cast<i32>(std::floor(*high)); // the cubes that the ground goes through
            ups.clear();
            if (kind == TerrainSquare::Cut)
                for (i32 y = first; y <= final; ++y) ups.push_back(y);
            for (i32 i = 0; i < 4; ++i) {
                const std::pair at{(x + (i & 1)) / kBlock, (z + (i >> 1)) / kBlock};
                if ((i & 1 && at.first == x / kBlock) || (i >> 1 && at.second == z / kBlock)) continue; // the same column
                const auto it = columns.find(at);
                if (it == columns.end()) continue;
                for (const i32 block : it->second)
                    for (i32 y = std::max(block * kBlock - 1, 0); y < (block + 1) * kBlock; ++y)
                        if (y < first) ups.push_back(y); // above the ground there's nothing to see
            }
            std::ranges::sort(ups);
            ups.erase(std::unique(ups.begin(), ups.end()), ups.end());
            for (const i32 y : ups) cube(x, y, z);
        }
    return out;
}

} // namespace ayana::assets
