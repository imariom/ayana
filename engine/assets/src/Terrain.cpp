#include "ayana/assets/Terrain.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <stb_image.h> // its zlib, which PNG files use too

extern "C" unsigned char* stbi_zlib_compress(unsigned char* data, int size, int* out, int quality); // stb_image_write.h has it, but doesn't say so

namespace ayana::assets {

using math::vec2;

namespace {
constexpr char kMagic[8] = {'A', 'Y', 'T', 'E', 'R', 'R', '1', '\n'};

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
    t.layers.assign(n, Weights{255, 0, 0, 0});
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
    const float hard = 1.0f - std::clamp(b.soft, 0.0f, 1.0f);
    for (u32 z = area.z0; z < area.z1; ++z)
        for (u32 x = area.x0; x < area.x1; ++x) {
            const float dx = (static_cast<float>(x) - cx) / r, dz = (static_cast<float>(z) - cz) / rz, away = std::sqrt(dx * dx + dz * dz);
            if (away >= 1.0f) continue;
            const float part = away <= hard ? 1.0f : smooth((1.0f - away) / (1.0f - hard));
            u16& h = t.heights[t.at(x, z)];
            const float now = static_cast<float>(h) / 65535.0f;
            switch (b.kind) {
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
                u8& mine = t.plants[t.at(x, z)][std::min<usize>(b.layer, TerrainData::kLayers - 1)];
                const float goal = b.kind == Kind::Plant ? 255.0f : 0.0f, is = static_cast<float>(mine), step = std::clamp(b.amount * part, 0.0f, 1.0f);
                if (step <= 0.0f || is == goal) break;
                const float to = is + (goal - is) * step;
                mine = static_cast<u8>(goal > is ? std::ceil(to) : std::floor(to)); // gets there in the end
                break;
            }
            }
        }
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
            TerrainData::Weights& w = t.layers[t.at(x, z)] = {255, 0, 0, 0};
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
    const float most = static_cast<float>(out.points() - 1);
    for (u32 z = 0; z < out.points(); ++z)
        for (u32 x = 0; x < out.points(); ++x) {
            const vec2 place{static_cast<float>(x) / most, static_cast<float>(z) / most};
            const float last = static_cast<float>(t.points() - 1);
            out.heights[out.at(x, z)] = packed(t.heightAt(place));
            const usize from = t.at(static_cast<u32>(std::lround(place.x * last)), static_cast<u32>(std::lround(place.y * last)));
            out.layers[out.at(x, z)] = t.layers[from];
            if (!t.plants.empty()) out.plants[out.at(x, z)] = t.plants[from];
        }
    return out;
}

// The magic, the chunks along a side, then packed with zlib: each height less the one before it, its low bytes and then its high ones, and the layers one after
// the other; then the plants the same way, if any were painted. Neighbors are alike, so that packs well.
std::string writeTerrain(const TerrainData& t) {
    const usize n = t.heights.size();
    std::vector<u8> plain(n * (t.plants.size() == n ? 10 : 6));
    u16 before = 0;
    for (usize i = 0; i < n; ++i) {
        const u16 step = static_cast<u16>(t.heights[i] - before);
        before = t.heights[i];
        plain[i] = static_cast<u8>(step & 0xFF);
        plain[n + i] = static_cast<u8>(step >> 8);
        for (usize l = 0; l < TerrainData::kLayers; ++l) plain[n * (2 + l) + i] = t.layers[i][l];
    }
    if (plain.size() == n * 10)
        for (usize i = 0; i < n; ++i)
            for (usize l = 0; l < TerrainData::kLayers; ++l) plain[n * (6 + l) + i] = t.plants[i][l];
    int size = 0;
    unsigned char* z = stbi_zlib_compress(plain.data(), static_cast<int>(plain.size()), &size, 6);
    std::string out(kMagic, sizeof(kMagic));
    for (int k = 0; k < 4; ++k) out.push_back(static_cast<char>(t.chunks >> (8 * k)));
    if (z) out.append(reinterpret_cast<const char*>(z), static_cast<usize>(size));
    std::free(z);
    return out;
}

std::optional<TerrainData> readTerrain(std::string_view file, std::string& error) {
    constexpr usize kHead = sizeof(kMagic) + 4;
    if (file.size() < kHead || std::memcmp(file.data(), kMagic, sizeof(kMagic)) != 0) return error = "it isn't a terrain file, or one of a newer Ayana", std::nullopt;
    u32 chunks = 0;
    for (usize k = 0; k < 4; ++k) chunks |= static_cast<u32>(static_cast<u8>(file[sizeof(kMagic) + k])) << (8 * k);
    if (chunks == 0 || chunks > TerrainData::kMost) return error = "its size is out of range", std::nullopt;
    TerrainData t;
    t.chunks = chunks;
    const usize n = static_cast<usize>(t.points()) * t.points();
    std::vector<u8> plain(n * 10);
    const int size = stbi_zlib_decode_buffer(reinterpret_cast<char*>(plain.data()), static_cast<int>(plain.size()), file.data() + kHead, static_cast<int>(file.size() - kHead));
    if (size != static_cast<int>(n * 6) && size != static_cast<int>(n * 10))
        return error = "it's damaged", std::nullopt;
    t.heights.resize(n);
    t.layers.resize(n);
    u16 before = 0;
    for (usize i = 0; i < n; ++i) {
        before = static_cast<u16>(before + (plain[i] | plain[n + i] << 8));
        t.heights[i] = before;
        for (usize l = 0; l < TerrainData::kLayers; ++l) t.layers[i][l] = plain[n * (2 + l) + i];
    }
    if (size == static_cast<int>(n * 10)) {
        t.plants.resize(n);
        for (usize i = 0; i < n; ++i)
            for (usize l = 0; l < TerrainData::kLayers; ++l) t.plants[i][l] = plain[n * (6 + l) + i];
    }
    return t;
}

} // namespace ayana::assets
