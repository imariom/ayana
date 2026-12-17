#include "ayana/assets/Sky.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace ayana::assets {

using math::vec3;

u16 toHalf(float v) {
    v = std::clamp(std::isfinite(v) ? v : 0.0f, -65504.0f, 65504.0f);
    const u32 bits = std::bit_cast<u32>(v), sign = bits >> 16 & 0x8000u;
    const float size = std::abs(v);
    if (size < 6.103515625e-5f) return static_cast<u16>(sign | static_cast<u32>(std::lround(size * 16777216.0f))); // below its normal numbers
    const u32 rounded = (bits & 0x7FFFFFFFu) + 0x1000u;
    return static_cast<u16>(sign | std::min((rounded - 0x38000000u) >> 13, 0x7BFFu));
}

float fromHalf(u16 h) {
    const u32 exponent = h >> 10 & 31u, part = h & 1023u;
    const float size = exponent == 0 ? static_cast<float>(part) / 16777216.0f : std::ldexp(1.0f + static_cast<float>(part) / 1024.0f, static_cast<int>(exponent) - 15);
    return h & 0x8000u ? -size : size;
}

vec3 cubeDirection(u32 face, float u, float v) {
    const float s = u * 2.0f - 1.0f, t = v * 2.0f - 1.0f;
    switch (face) {
    case 0: return math::normalize({1, -t, -s});
    case 1: return math::normalize({-1, -t, s});
    case 2: return math::normalize({s, 1, t});
    case 3: return math::normalize({s, -1, -t});
    case 4: return math::normalize({s, -t, 1});
    default: return math::normalize({-s, -t, -1});
    }
}

namespace {

vec3 sampleBetween(const vec3* pixels, u32 width, u32 height, float x, float y, bool round) { // x, y in pixels, from the first one's corner
    x -= 0.5f;
    y = std::clamp(y - 0.5f, 0.0f, static_cast<float>(height - 1));
    if (!round) x = std::clamp(x, 0.0f, static_cast<float>(width - 1));
    const float fx = std::floor(x), fy = std::floor(y), a = x - fx, b = y - fy;
    const i32 w = static_cast<i32>(width);
    const auto column = [&](i32 c) { return static_cast<usize>(round ? ((c % w) + w) % w : std::min(c, w - 1)); };
    const usize x0 = column(static_cast<i32>(fx)), x1 = column(static_cast<i32>(fx) + 1);
    const usize y0 = static_cast<usize>(fy), y1 = std::min<usize>(y0 + 1, height - 1);
    const auto at = [&](usize cx, usize cy) { return pixels[cy * width + cx]; };
    return (at(x0, y0) * (1 - a) + at(x1, y0) * a) * (1 - b) + (at(x0, y1) * (1 - a) + at(x1, y1) * a) * b;
}

// A cube in floats, one size.
struct Cube {
    u32 size;
    std::vector<vec3> pixels; // face by face
    explicit Cube(u32 s) : size(s), pixels(usize{6} * s * s) {}
    vec3& at(u32 face, u32 x, u32 y) { return pixels[(usize{face} * size + y) * size + x]; }
    vec3 sample(vec3 d) const {
        const float ax = std::abs(d.x), ay = std::abs(d.y), az = std::abs(d.z);
        u32 face;
        float s, t, m;
        if (ax >= ay && ax >= az) { face = d.x > 0 ? 0u : 1u; s = d.x > 0 ? -d.z : d.z; t = -d.y; m = ax; }
        else if (ay >= az) { face = d.y > 0 ? 2u : 3u; s = d.x; t = d.y > 0 ? d.z : -d.z; m = ay; }
        else { face = d.z > 0 ? 4u : 5u; s = d.z > 0 ? d.x : -d.x; t = -d.y; m = az; }
        const float half = static_cast<float>(size) * 0.5f;
        return sampleBetween(&pixels[usize{face} * size * size], size, size, (s / m + 1.0f) * half, (t / m + 1.0f) * half, false);
    }
    Cube halved() const {
        Cube out(size / 2);
        for (u32 f = 0; f < 6; ++f)
            for (u32 y = 0; y < out.size; ++y)
                for (u32 x = 0; x < out.size; ++x) {
                    const vec3* p = &pixels[(usize{f} * size + y * 2) * size + x * 2];
                    out.at(f, x, y) = (p[0] + p[1] + p[size] + p[size + 1]) * 0.25f;
                }
        return out;
    }
};

// The nine functions that `around` is in.
std::array<float, 9> harmonics(vec3 d) {
    return {0.282095f, 0.488603f * d.y, 0.488603f * d.z, 0.488603f * d.x, 1.092548f * d.x * d.y, 1.092548f * d.y * d.z,
            0.315392f * (3.0f * d.z * d.z - 1.0f), 1.092548f * d.x * d.z, 0.546274f * (d.x * d.x - d.y * d.y)};
}

} // namespace

vec3 ImportedSky::lightOn(vec3 normal) const {
    const std::array<float, 9> h = harmonics(normal);
    vec3 sum;
    for (usize i = 0; i < 9; ++i) sum += around[i] * h[i];
    return math::max(sum, vec3{});
}

ImportedSky makeSky(const HdrImage& picture, u32 largest) {
    ImportedSky out;
    if (picture.width == 0 || picture.height == 0) return out;
    out.size = 16;
    while (out.size * 2 <= std::min(largest, 1024u) && out.size * 4 < picture.width) out.size *= 2;
    out.mips = 1;
    while (out.size >> out.mips >= 4) ++out.mips;

    // The picture on a cube, each pixel averaged from a few places when the picture is finer.
    std::vector<Cube> sharp{Cube(out.size)};
    const u32 spots = std::clamp((picture.width + out.size * 2) / (out.size * 4), 1u, 8u);
    for (u32 f = 0; f < 6; ++f)
        for (u32 y = 0; y < out.size; ++y)
            for (u32 x = 0; x < out.size; ++x) {
                vec3 sum;
                for (u32 j = 0; j < spots; ++j)
                    for (u32 i = 0; i < spots; ++i) {
                        const float n = static_cast<float>(spots), s = static_cast<float>(out.size);
                        const vec3 d = cubeDirection(f, (static_cast<float>(x) + (static_cast<float>(i) + 0.5f) / n) / s, (static_cast<float>(y) + (static_cast<float>(j) + 0.5f) / n) / s);
                        const float u = 0.5f + std::atan2(d.x, -d.z) / math::kTwoPi, v = std::acos(std::clamp(d.y, -1.0f, 1.0f)) / math::kPi;
                        sum += sampleBetween(picture.pixels.data(), picture.width, picture.height, u * static_cast<float>(picture.width), v * static_cast<float>(picture.height), true);
                    }
                sharp[0].at(f, x, y) = sum / static_cast<float>(spots * spots);
            }
    while (sharp.back().size > 1) sharp.push_back(sharp.back().halved());

    // The light from around: what arrives from each pixel, times how much of the sphere it takes.
    const Cube& coarse = sharp[static_cast<usize>(std::max(0, std::bit_width(out.size) - std::bit_width(64u)))];
    float whole = 0.0f;
    for (u32 f = 0; f < 6; ++f)
        for (u32 y = 0; y < coarse.size; ++y)
            for (u32 x = 0; x < coarse.size; ++x) {
                const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(coarse.size), v = (static_cast<float>(y) + 0.5f) / static_cast<float>(coarse.size);
                const float s = u * 2 - 1, t = v * 2 - 1, part = 1.0f / std::pow(1.0f + s * s + t * t, 1.5f);
                const std::array<float, 9> h = harmonics(cubeDirection(f, u, v));
                for (usize i = 0; i < 9; ++i) out.around[i] += coarse.pixels[(usize{f} * coarse.size + y) * coarse.size + x] * (h[i] * part);
                whole += part;
            }
    // A matte surface takes light from its whole half of the sphere, by the cosine: these are that cosine's own nine numbers, over pi.
    constexpr float kCosine[9] = {1.0f, 2.0f / 3, 2.0f / 3, 2.0f / 3, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f};
    for (usize i = 0; i < 9; ++i) out.around[i] = out.around[i] * (4.0f * math::kPi / whole * kCosine[i]);

    // Each rougher level: the average of what its microscopic mirrors (GGX) reflect, looking straight on. Every place takes samples from a
    // level of the sharp picture that's as coarse as the gaps between them, so 64 are enough.
    std::vector<Cube> levels{sharp[0]};
    struct Sample {
        vec3 to; // with the surface facing +Z
        usize level;
    };
    for (u32 m = 1; m < out.mips; ++m) {
        const float rough = static_cast<float>(m) / static_cast<float>(out.mips - 1), a = rough * rough;
        constexpr u32 kSamples = 64;
        std::vector<Sample> samples;
        float total = 0.0f;
        for (u32 i = 0; i < kSamples; ++i) {
            u32 bits = i;
            bits = (bits << 16) | (bits >> 16);
            bits = ((bits & 0x55555555u) << 1) | ((bits & 0xAAAAAAAAu) >> 1);
            bits = ((bits & 0x33333333u) << 2) | ((bits & 0xCCCCCCCCu) >> 2);
            bits = ((bits & 0x0F0F0F0Fu) << 4) | ((bits & 0xF0F0F0F0u) >> 4);
            bits = ((bits & 0x00FF00FFu) << 8) | ((bits & 0xFF00FF00u) >> 8);
            const float e1 = (static_cast<float>(i) + 0.5f) / kSamples, e2 = static_cast<float>(bits) * 2.3283064365386963e-10f;
            const float cosH = std::sqrt((1.0f - e2) / (1.0f + (a * a - 1.0f) * e2)), sinH = std::sqrt(std::max(0.0f, 1.0f - cosH * cosH)), phi = math::kTwoPi * e1;
            const vec3 h{sinH * std::cos(phi), sinH * std::sin(phi), cosH}, to = h * (2.0f * cosH) - vec3{0, 0, 1};
            if (to.z <= 0.0f) continue;
            const float d = cosH * cosH * (a * a - 1.0f) + 1.0f, chance = a * a / (math::kPi * d * d) * 0.25f;
            const float pixel = 4.0f * math::kPi / (6.0f * static_cast<float>(out.size) * static_cast<float>(out.size)), gap = 1.0f / (kSamples * chance);
            const float level = std::max(0.0f, 0.5f * std::log2(gap / pixel) + 1.0f);
            samples.push_back({to, std::min(static_cast<usize>(std::lround(level)), sharp.size() - 1)});
            total += to.z;
        }
        Cube level(out.size >> m);
        for (u32 f = 0; f < 6; ++f)
            for (u32 y = 0; y < level.size; ++y)
                for (u32 x = 0; x < level.size; ++x) {
                    const vec3 n = cubeDirection(f, (static_cast<float>(x) + 0.5f) / static_cast<float>(level.size), (static_cast<float>(y) + 0.5f) / static_cast<float>(level.size));
                    const vec3 side = math::normalize(math::cross(std::abs(n.y) < 0.99f ? vec3{0, 1, 0} : vec3{1, 0, 0}, n)), up = math::cross(n, side);
                    vec3 sum;
                    for (const Sample& s : samples) sum += sharp[s.level].sample(side * s.to.x + up * s.to.y + n * s.to.z) * s.to.z;
                    level.at(f, x, y) = sum / total;
                }
        levels.push_back(std::move(level));
    }

    for (u32 f = 0; f < 6; ++f)
        for (const Cube& level : levels)
            for (usize i = 0, n = usize{level.size} * level.size; i < n; ++i) {
                const vec3 c = level.pixels[f * n + i];
                for (const float v : {c.x, c.y, c.z, 1.0f}) out.cube.push_back(toHalf(v));
            }
    return out;
}

} // namespace ayana::assets
