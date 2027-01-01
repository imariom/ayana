#include "ayana/assets/Terrain.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

#include <stb_image.h> // its zlib, which PNG files use too

extern "C" unsigned char* stbi_zlib_compress(unsigned char* data, int size, int* out, int quality); // stb_image_write.h has it, but doesn't say so

namespace ayana::assets {

using math::vec2;

namespace {
constexpr char kMagic[8] = {'A', 'Y', 'T', 'E', 'R', 'R', '1', '\n'}, kNewer[8] = {'A', 'Y', 'T', 'E', 'R', 'R', '2', '\n'};

u16 packed(float h) { return static_cast<u16>(std::lround(std::clamp(h, 0.0f, 1.0f) * 65535.0f)); }
float smooth(float t) { return t * t * (3.0f - 2.0f * t); }

// Puts a layer's part at `to`, and the others share what's left as they did.
void setLayer(TerrainData::Weights& w, usize layer, float to) {
    const i32 mine = static_cast<i32>(std::lround(std::clamp(to, 0.0f, 1.0f) * 255.0f)), left = 255 - mine;
    i32 others = 0;
    for (usize i = 0; i < w.size(); ++i)
        if (i != layer) others += w[i];
    i32 given = 0;
    usize most = layer == 0 ? 1 : 0;
    for (usize i = 0; i < w.size(); ++i) {
        if (i == layer) continue;
        w[i] = static_cast<u8>(others > 0 ? w[i] * left / others : 0);
        given += w[i];
        if (w[i] > w[most]) most = i;
    }
    w[layer] = static_cast<u8>(mine);
    w[most] = static_cast<u8>(w[most] + (left - given)); // what rounding lost
}

float random(u32 x, u32 y, u32 seed) {
    u32 h = x * 374761393u + y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFFu) / 16777215.0f;
}
float noise(float x, float y, u32 seed) {
    const float fx = std::floor(x), fy = std::floor(y);
    const auto i = static_cast<u32>(static_cast<i32>(fx)), j = static_cast<u32>(static_cast<i32>(fy));
    const float u = x - fx, v = y - fy, a = u * u * u * (u * (u * 6.0f - 15.0f) + 10.0f), b = v * v * v * (v * (v * 6.0f - 15.0f) + 10.0f);
    const float low = std::lerp(random(i, j, seed), random(i + 1, j, seed), a), high = std::lerp(random(i, j + 1, seed), random(i + 1, j + 1, seed), a);
    return std::lerp(low, high, b);
}
} // namespace

void TerrainArea::add(const TerrainArea& o) {
    if (o.empty()) return;
    if (empty()) {
        *this = o;
        return;
    }
    x0 = std::min(x0, o.x0), z0 = std::min(z0, o.z0), x1 = std::max(x1, o.x1), z1 = std::max(z1, o.z1);
}

TerrainData TerrainData::flat(u32 chunks, float height) {
    TerrainData t;
    t.chunks = std::clamp(chunks, 1u, kMost);
    const usize n = static_cast<usize>(t.points()) * t.points();
    t.heights.assign(n, packed(height));
    t.layers.assign(n, Weights{255});
    return t;
}

float TerrainData::heightAt(vec2 place) const {
    const float most = static_cast<float>(points() - 1);
    const float x = std::isfinite(place.x) ? std::clamp(place.x, 0.0f, 1.0f) * most : 0.0f, z = std::isfinite(place.y) ? std::clamp(place.y, 0.0f, 1.0f) * most : 0.0f;
    const u32 i = std::min(static_cast<u32>(x), points() - 2), j = std::min(static_cast<u32>(z), points() - 2);
    const float u = x - static_cast<float>(i), v = z - static_cast<float>(j);
    const float a = height(i, j), b = height(i + 1, j), c = height(i, j + 1), d = height(i + 1, j + 1);
    // Each square is two triangles, split from its first corner to the opposite one, as Jolt's height field has them.
    return u > v ? a + (b - a) * u + (d - b) * v : a + (d - c) * u + (c - a) * v;
}

u32 TerrainData::layerAt(vec2 place) const {
    const float most = static_cast<float>(points() - 1);
    const u32 i = static_cast<u32>(std::lround(std::clamp(place.x, 0.0f, 1.0f) * most)), j = static_cast<u32>(std::lround(std::clamp(place.y, 0.0f, 1.0f) * most));
    const Weights& w = layers[at(i, j)];
    return static_cast<u32>(std::max_element(w.begin(), w.end()) - w.begin());
}

TerrainArea dab(TerrainData& t, const TerrainBrush& b) {
    if (!std::isfinite(b.place.x) || !std::isfinite(b.place.y) || !(b.radius > 0.0f) || !(b.stretch > 0.0f)) return {};
    const u32 n = t.points();
    const float most = static_cast<float>(n - 1), r = b.radius * most, rz = r * b.stretch, cx = b.place.x * most, cz = b.place.y * most;
    const auto low = [&](float c, float by) { return static_cast<u32>(std::clamp(std::floor(c - by), 0.0f, most)); };
    const auto high = [&](float c, float by) { return static_cast<u32>(std::clamp(std::ceil(c + by) + 1.0f, 0.0f, most + 1.0f)); };
    TerrainArea area{low(cx, r), low(cz, rz), high(cx, r), high(cz, rz)};
    if (cx + r < 0.0f || cz + rz < 0.0f || cx - r > most || cz - rz > most) return {};
    using Kind = TerrainBrush::Kind;
    std::vector<u16> before; // smoothing reads its neighbors as they were
    const u32 w = area.x1 - area.x0;
    if (b.kind == Kind::Smooth) {
        before.resize(static_cast<usize>(w) * (area.z1 - area.z0));
        for (u32 z = area.z0; z < area.z1; ++z) std::copy_n(t.heights.begin() + static_cast<std::ptrdiff_t>(t.at(area.x0, z)), w, before.begin() + static_cast<std::ptrdiff_t>(static_cast<usize>(z - area.z0) * w));
    }
    if ((b.kind == Kind::Plant || b.kind == Kind::Clear) && t.plants.empty()) t.plants.assign(t.heights.size(), {128, 128, 128, 128});
    const bool hole = b.kind == Kind::Hole || b.kind == Kind::Close;
    if (b.kind == Kind::Hole && t.holes.empty()) t.holes.assign(t.heights.size(), 0);
    if (b.kind == Kind::Close && t.holes.empty()) return {};
    const float hard = 1.0f - std::clamp(b.soft, 0.0f, 1.0f);
    for (u32 z = area.z0; z < area.z1; ++z)
        for (u32 x = area.x0; x < area.x1; ++x) {
            const float dx = (static_cast<float>(x) - cx) / r, dz = (static_cast<float>(z) - cz) / rz, away = std::sqrt(dx * dx + dz * dz);
            if (away >= 1.0f) continue;
            const float part = away <= hard ? 1.0f : smooth((1.0f - away) / (1.0f - hard));
            if (hole) {
                t.holes[t.at(x, z)] = b.kind == Kind::Hole ? 1 : 0;
                continue;
            }
            u16& h = t.heights[t.at(x, z)];
            const float now = static_cast<float>(h) / 65535.0f;
            switch (b.kind) {
            case Kind::Hole:
            case Kind::Close: break; // above
            case Kind::Raise: h = packed(now + b.amount * part); break;
            case Kind::Lower: h = packed(now - b.amount * part); break;
            case Kind::Flatten: h = packed(now + (b.goal - now) * std::clamp(b.amount * part, 0.0f, 1.0f)); break;
            case Kind::Smooth: {
                float sum = 0.0f, count = 0.0f;
                for (i32 k = -1; k <= 1; ++k)
                    for (i32 i = -1; i <= 1; ++i) {
                        const i32 px = static_cast<i32>(x) + i, pz = static_cast<i32>(z) + k;
                        if (px < static_cast<i32>(area.x0) || pz < static_cast<i32>(area.z0) || px >= static_cast<i32>(area.x1) || pz >= static_cast<i32>(area.z1)) continue;
                        sum += static_cast<float>(before[static_cast<usize>(static_cast<u32>(pz) - area.z0) * w + (static_cast<u32>(px) - area.x0)]);
                        count += 1.0f;
                    }
                h = packed(now + (sum / count / 65535.0f - now) * std::clamp(b.amount * part, 0.0f, 1.0f));
                break;
            }
            case Kind::Paint: {
                TerrainData::Weights& mine = t.layers[t.at(x, z)];
                const usize layer = std::min<usize>(b.layer, TerrainData::kLayers - 1);
                const float is = static_cast<float>(mine[layer]) / 255.0f, step = std::clamp(b.amount * part, 0.0f, 1.0f);
                if (is < 1.0f && step > 0.0f) setLayer(mine, layer, std::max(is + (1.0f - is) * step, is + 1.0f / 255.0f)); // gets there in the end
                break;
            }
            case Kind::Plant:
            case Kind::Clear: {
                u8& mine = t.plants[t.at(x, z)][std::min<usize>(b.layer, TerrainData::kPlants - 1)];
                const float goal = b.kind == Kind::Plant ? 255.0f : 0.0f, is = static_cast<float>(mine), step = std::clamp(b.amount * part, 0.0f, 1.0f);
                if (step <= 0.0f || is == goal) break;
                const float to = is + (goal - is) * step;
                mine = static_cast<u8>(goal > is ? std::ceil(to) : std::floor(to)); // gets there in the end
                break;
            }
            }
        }
    if (b.kind == Kind::Close && std::ranges::all_of(t.holes, [](u8 h) { return h == 0; })) t.holes.clear();
    return area;
}

void makeHills(TerrainData& t, const TerrainHills& hills) {
    const u32 n = t.points();
    const float most = static_cast<float>(n - 1), first = 1.0f / std::max(hills.size, 0.01f), keep = std::lerp(0.3f, 0.55f, std::clamp(hills.rough, 0.0f, 1.0f));
    std::vector<float> h(t.heights.size());
    float low = 1e9f, high = -1e9f;
    for (u32 z = 0; z < n; ++z)
        for (u32 x = 0; x < n; ++x) {
            float px = static_cast<float>(x) / most * first, pz = static_cast<float>(z) / most * first, part = 1.0f, sum = 0.0f, before = 1.0f;
            // The large forms bend the smaller ones, so that valleys wind.
            const float bend = 0.35f;
            const float bx = noise(px + 5.2f, pz + 1.3f, hills.seed + 90) - 0.5f, bz = noise(px + 9.7f, pz + 8.1f, hills.seed + 91) - 0.5f;
            px += bx * bend * 2.0f, pz += bz * bend * 2.0f;
            for (u32 o = 0; o < 8; ++o) {
                if (px * 0.0f != 0.0f || first * static_cast<float>(1u << o) > most * 0.5f) break; // finer than its points
                const float v = noise(px, pz, hills.seed + o), ridge = 1.0f - std::abs(v * 2.0f - 1.0f);
                const float mix = std::lerp(v, ridge * ridge * before, std::clamp(hills.ridges, 0.0f, 1.0f));
                before = std::clamp(ridge * 1.4f, 0.0f, 1.0f); // fine ridges where there are large ones, and smooth valleys
                sum += mix * part;
                part *= keep;
                px = px * 2.0f + 19.1f, pz = pz * 2.0f + 7.7f;
            }
            h[t.at(x, z)] = sum;
            low = std::min(low, sum), high = std::max(high, sum);
        }
    const float by = high > low ? hills.height / (high - low) : 0.0f;
    for (usize i = 0; i < h.size(); ++i) t.heights[i] = packed(hills.floor + (h[i] - low) * by);
}

void layersByShape(TerrainData& t, float aspect) {
    const u32 n = t.points();
    const auto [least, highest] = std::minmax_element(t.heights.begin(), t.heights.end());
    const float low = static_cast<float>(*least) / 65535.0f, span = std::max(static_cast<float>(*highest) / 65535.0f - low, 1e-5f);
    const float slope = aspect * static_cast<float>(n - 1) * 0.5f;
    for (u32 z = 0; z < n; ++z)
        for (u32 x = 0; x < n; ++x) {
            const float dx = (t.height(std::min(x + 1, n - 1), z) - t.height(x > 0 ? x - 1 : 0, z)) * slope, dz = (t.height(x, std::min(z + 1, n - 1)) - t.height(x, z > 0 ? z - 1 : 0)) * slope;
            const float steep = std::sqrt(dx * dx + dz * dz), up = (t.height(x, z) - low) / span, uneven = (noise(static_cast<float>(x) * 0.07f, static_cast<float>(z) * 0.07f, 4) - 0.5f) * 0.16f;
            const auto step = [](float a, float b, float v) { return smooth(std::clamp((v - a) / (b - a), 0.0f, 1.0f)); };
            const float rock = step(0.5f, 0.85f, steep + uneven), peak = step(0.68f, 0.8f, up + uneven), shore = 1.0f - step(0.05f, 0.12f, up + uneven * 0.4f);
            TerrainData::Weights& w = t.layers[t.at(x, z)] = {255};
            if (shore > 0.0f) setLayer(w, 3, shore);
            if (peak > 0.0f) setLayer(w, 2, peak);
            if (rock > 0.0f) setLayer(w, 1, rock);
        }
}

void heightsFrom(TerrainData& t, std::span<const float> grey, u32 width, u32 height) {
    if (width == 0 || height == 0 || grey.size() < static_cast<usize>(width) * height) return;
    const u32 n = t.points();
    const auto pixel = [&](u32 x, u32 y) { return grey[static_cast<usize>(std::min(y, height - 1)) * width + std::min(x, width - 1)]; };
    for (u32 z = 0; z < n; ++z)
        for (u32 x = 0; x < n; ++x) {
            const float px = static_cast<float>(x) / static_cast<float>(n - 1) * static_cast<float>(width - 1), py = static_cast<float>(z) / static_cast<float>(n - 1) * static_cast<float>(height - 1);
            const u32 i = static_cast<u32>(px), j = static_cast<u32>(py);
            const float u = px - static_cast<float>(i), v = py - static_cast<float>(j);
            t.heights[t.at(x, z)] = packed(std::lerp(std::lerp(pixel(i, j), pixel(i + 1, j), u), std::lerp(pixel(i, j + 1), pixel(i + 1, j + 1), u), v));
        }
}

bool heightsFromPicture(TerrainData& t, std::string_view file) {
    int w = 0, h = 0, channels = 0;
    stbi_us* const p = stbi_load_16_from_memory(reinterpret_cast<const stbi_uc*>(file.data()), static_cast<int>(file.size()), &w, &h, &channels, 1);
    if (!p) return false;
    std::vector<float> grey(static_cast<usize>(w) * static_cast<usize>(h));
    for (usize i = 0; i < grey.size(); ++i) grey[i] = static_cast<float>(p[i]) / 65535.0f;
    stbi_image_free(p);
    heightsFrom(t, grey, static_cast<u32>(w), static_cast<u32>(h));
    return true;
}

TerrainData resized(const TerrainData& t, u32 chunks) {
    TerrainData out = TerrainData::flat(chunks, 0.0f);
    out.plants.resize(t.plants.empty() ? 0 : out.heights.size());
    out.holes.resize(t.holes.empty() ? 0 : out.heights.size());
    const float most = static_cast<float>(out.points() - 1);
    for (u32 z = 0; z < out.points(); ++z)
        for (u32 x = 0; x < out.points(); ++x) {
            const vec2 place{static_cast<float>(x) / most, static_cast<float>(z) / most};
            const float last = static_cast<float>(t.points() - 1);
            out.heights[out.at(x, z)] = packed(t.heightAt(place));
            const usize from = t.at(static_cast<u32>(std::lround(place.x * last)), static_cast<u32>(std::lround(place.y * last)));
            out.layers[out.at(x, z)] = t.layers[from];
            if (!t.plants.empty()) out.plants[out.at(x, z)] = t.plants[from];
            if (!t.holes.empty()) out.holes[out.at(x, z)] = t.holes[from];
        }
    if (!t.caves.empty()) { // as many steps upwards for each along it
        const float by = most / static_cast<float>(t.points() - 1), back = 1.0f / by;
        out.caves.levels = std::max(static_cast<u32>(std::lround(static_cast<float>(t.caves.levels) * by)), 1u);
        constexpr i32 kBlock = TerrainData::Caves::kBlock;
        std::set<std::array<u16, 3>> near; // the blocks that the old ones reach into
        for (const auto& [at, block] : t.caves.blocks) {
            const auto first = [&](u16 b) { return std::max(static_cast<i32>(std::floor((static_cast<float>(b * kBlock) - 2.0f) * by)) / kBlock, 0); };
            const auto last = [&](u16 b) { return static_cast<i32>(std::ceil((static_cast<float>((b + 1) * kBlock) + 2.0f) * by)) / kBlock; };
            for (i32 x = first(at[0]); x <= last(at[0]); ++x)
                for (i32 y = first(at[1]); y <= last(at[1]); ++y)
                    for (i32 z = first(at[2]); z <= last(at[2]); ++z) near.insert({static_cast<u16>(x), static_cast<u16>(y), static_cast<u16>(z)});
        }
        for (const auto& at : near) {
            TerrainData::Caves::Block block;
            bool any = false;
            for (usize i = 0; i < block.size(); ++i) {
                const math::vec3 p{static_cast<float>(at[0] * kBlock + static_cast<i32>(i % kBlock)), static_cast<float>(at[1] * kBlock + static_cast<i32>(i / (kBlock * kBlock))), static_cast<float>(at[2] * kBlock + static_cast<i32>(i / kBlock % kBlock))};
                block[i] = caveByte(t.caves.between(p * back) * by);
                any |= block[i] < 255;
            }
            if (any) out.caves.blocks.emplace(at, block);
        }
    }
    return out;
}

// The magic, the chunks along a side, then packed with zlib: each height less the one before it, its low bytes and then its high ones, and the layers one after
// the other; then the plants the same way, if any were painted. Neighbors are alike, so that packs well. What only newer ones have (D-468) makes it a second
// kind of file, with which parts it has and how large it is unpacked before those; one without them is written as it always was.
std::string writeTerrain(const TerrainData& t) {
    const usize n = t.heights.size();
    const bool plants = t.plants.size() == n, holes = t.holes.size() == n && std::ranges::any_of(t.holes, [](u8 h) { return h != 0; });
    const bool more = std::ranges::any_of(t.layers, [](const TerrainData::Weights& w) { return (w[4] | w[5] | w[6] | w[7]) != 0; });
    const bool newer = more || holes || !t.caves.empty();
    const usize layers = more ? TerrainData::kLayers : 4;
    std::vector<u8> plain(n * 2);
    u16 before = 0;
    for (usize i = 0; i < n; ++i) {
        const u16 step = static_cast<u16>(t.heights[i] - before);
        before = t.heights[i];
        plain[i] = static_cast<u8>(step & 0xFF);
        plain[n + i] = static_cast<u8>(step >> 8);
    }
    plain.reserve(n * (2 + layers + (plants ? 4 : 0) + (holes ? 1 : 0)) + 8 + t.caves.blocks.size() * (6 + sizeof(TerrainData::Caves::Block)));
    for (usize l = 0; l < layers; ++l)
        for (usize i = 0; i < n; ++i) plain.push_back(t.layers[i][l]);
    for (usize l = 0; plants && l < TerrainData::kPlants; ++l)
        for (usize i = 0; i < n; ++i) plain.push_back(t.plants[i][l]);
    if (holes) plain.insert(plain.end(), t.holes.begin(), t.holes.end());
    const auto number = [](auto& to, u32 v, int bytes) {
        for (int k = 0; k < bytes; ++k) to.push_back(static_cast<typename std::remove_reference_t<decltype(to)>::value_type>(v >> (8 * k)));
    };
    if (!t.caves.empty()) {
        number(plain, t.caves.levels, 4);
        number(plain, static_cast<u32>(t.caves.blocks.size()), 4);
        for (const auto& [at, block] : t.caves.blocks) {
            for (const u16 c : at) number(plain, c, 2);
            plain.insert(plain.end(), block.begin(), block.end());
        }
    }
    int size = 0;
    unsigned char* z = stbi_zlib_compress(plain.data(), static_cast<int>(plain.size()), &size, 6);
    std::string out(newer ? kNewer : kMagic, sizeof(kMagic));
    number(out, t.chunks, 4);
    if (newer) {
        number(out, (more ? 1u : 0u) | (plants ? 2u : 0u) | (holes ? 4u : 0u) | (t.caves.empty() ? 0u : 8u), 4);
        number(out, static_cast<u32>(plain.size()), 4);
    }
    if (z) out.append(reinterpret_cast<const char*>(z), static_cast<usize>(size));
    std::free(z);
    return out;
}

std::optional<TerrainData> readTerrain(std::string_view file, std::string& error) {
    const bool newer = file.size() >= sizeof(kNewer) && std::memcmp(file.data(), kNewer, sizeof(kNewer)) == 0;
    const usize head = sizeof(kMagic) + (newer ? 12 : 4);
    if (file.size() < head || (!newer && std::memcmp(file.data(), kMagic, sizeof(kMagic)) != 0)) return error = "it isn't a terrain file, or one of a newer Ayana", std::nullopt;
    const auto number = [](const auto* from, usize bytes) {
        u32 v = 0;
        for (usize k = 0; k < bytes; ++k) v |= static_cast<u32>(static_cast<u8>(from[k])) << (8 * k);
        return v;
    };
    const u32 chunks = number(file.data() + sizeof(kMagic), 4);
    if (chunks == 0 || chunks > TerrainData::kMost) return error = "its size is out of range", std::nullopt;
    TerrainData t;
    t.chunks = chunks;
    const usize n = static_cast<usize>(t.points()) * t.points();
    const auto damaged = [&] { return error = "it's damaged", std::nullopt; };
    u32 parts = 0;
    usize room = n * 10;
    if (newer) {
        parts = number(file.data() + sizeof(kMagic) + 4, 4);
        room = number(file.data() + sizeof(kMagic) + 8, 4);
        if (parts > 15) return error = "it isn't a terrain file, or one of a newer Ayana", std::nullopt;
        if (room < n * 6 || room > 1u << 30) return damaged();
    }
    std::vector<u8> plain(room);
    const int got = stbi_zlib_decode_buffer(reinterpret_cast<char*>(plain.data()), static_cast<int>(plain.size()), file.data() + head, static_cast<int>(file.size() - head));
    if (newer ? got != static_cast<int>(room) : got != static_cast<int>(n * 6) && got != static_cast<int>(n * 10)) return damaged();
    if (!newer && got == static_cast<int>(n * 10)) parts = 2;
    const usize size = static_cast<usize>(got), layers = (parts & 1) ? TerrainData::kLayers : 4;
    usize at = n * (2 + layers + ((parts & 2) ? 4 : 0) + ((parts & 4) ? 1 : 0));
    if (size < at + ((parts & 8) ? 8 : 0)) return damaged();
    t.heights.resize(n);
    t.layers.resize(n);
    u16 before = 0;
    for (usize i = 0; i < n; ++i) {
        before = static_cast<u16>(before + (plain[i] | plain[n + i] << 8));
        t.heights[i] = before;
        for (usize l = 0; l < layers; ++l) t.layers[i][l] = plain[n * (2 + l) + i];
    }
    const u8* next = plain.data() + n * (2 + layers);
    if (parts & 2) {
        t.plants.resize(n);
        for (usize i = 0; i < n; ++i)
            for (usize l = 0; l < TerrainData::kPlants; ++l) t.plants[i][l] = next[n * l + i];
        next += n * 4;
    }
    if (parts & 4) t.holes.assign(next, next + n);
    if (parts & 8) {
        constexpr usize kEach = 6 + sizeof(TerrainData::Caves::Block);
        t.caves.levels = number(plain.data() + at, 4);
        const usize count = number(plain.data() + at + 4, 4);
        at += 8;
        if (t.caves.levels == 0 || t.caves.levels > TerrainData::Caves::kMostLevels || size - at != count * kEach) return damaged();
        for (usize i = 0; i < count; ++i, at += kEach) {
            const u8* b = plain.data() + at;
            const std::array<u16, 3> where{static_cast<u16>(number(b, 2)), static_cast<u16>(number(b + 2, 2)), static_cast<u16>(number(b + 4, 2))};
            std::copy_n(b + 6, sizeof(TerrainData::Caves::Block), t.caves.blocks[where].begin());
        }
    }
    return t;
}

} // namespace ayana::assets
