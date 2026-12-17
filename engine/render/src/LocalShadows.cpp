#include "ayana/render/LocalShadows.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ayana::render {

using namespace math;

u64 mixHash(u64 hash, const void* data, usize bytes) {
    const auto* p = static_cast<const u8*>(data);
    for (usize i = 0; i < bytes; i += 8) {
        u64 word = 0;
        std::memcpy(&word, p + i, std::min<usize>(8, bytes - i));
        hash = (hash ^ word) * 0x100000001B3ull;
        hash ^= hash >> 32;
    }
    return hash;
}

u32 LocalShadows::mapsFor(const LocalLight& light) { return light.cosOuter > 0.26f ? 1 : 6; } // a cone of up to 150 degrees

float LocalShadows::spread(const LocalLight& light) {
    const float edge = 1.0f + 8.0f / static_cast<float>(kSize); // a few pixels more than needed, for the soft edge and the step off the surface
    if (mapsFor(light) == 6) return edge;
    const float c = light.cosOuter;
    return std::sqrt(std::max(0.0f, 1.0f - c * c)) / c * edge;
}

mat4 LocalShadows::look(const LocalLight& light, u32 side) {
    static constexpr vec3 kWays[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    const vec3 ahead = mapsFor(light) == 6 ? kWays[side] : light.direction;
    const vec3 up = std::abs(ahead.y) > 0.9f ? vec3{0, 0, 1} : vec3{0, 1, 0};
    const float start = std::clamp(light.shadowStart, 0.005f, light.range * 0.5f);
    return perspectiveReverseZ(2.0f * std::atan(spread(light)), 1.0f, start, light.range) * lookAt(light.position, light.position + ahead, up);
}

void LocalShadows::forget() {
    for (Map& m : m_maps) m.drawn = 0;
}

bool LocalShadows::stale(u32 map, u64 content) {
    content = mixHash(content, &m_maps[map].viewProj, sizeof(mat4)) | 1;
    if (m_maps[map].drawn == content) return false;
    m_maps[map].drawn = content;
    return true;
}

void LocalShadows::share(std::span<const LocalLight> lights, vec3 eye) {
    m_lit.assign(lights.size(), {});
    struct Wish {
        u32 light;
        float away;
        u64 owner;
    };
    std::vector<Wish> wishes;
    for (u32 i = 0; i < lights.size(); ++i) {
        const LocalLight& l = lights[i];
        if (!l.shadows || l.shadowStrength <= 0.0f || l.range <= 0.0f) continue;
        const u64 owner = l.id ? l.id : ~u64{i};
        // The ones that have maps stay a little longer, so that two at the same distance don't take them from each other every frame.
        const bool has = std::ranges::any_of(m_maps, [&](const Map& m) { return m.owner == owner; });
        wishes.push_back({i, (length(l.position - eye) - l.range) - (has ? 0.1f * l.range + 0.5f : 0.0f), owner});
    }
    std::ranges::stable_sort(wishes, {}, &Wish::away);
    u32 left = kMaps;
    std::erase_if(wishes, [&](const Wish& w) {
        const u32 maps = mapsFor(lights[w.light]);
        if (maps > left) return true; // a smaller one further off may still fit
        left -= maps;
        return false;
    });
    for (Map& m : m_maps)
        if (std::ranges::none_of(wishes, [&](const Wish& w) { return w.owner == m.owner; })) m = {};
    const auto run = [&](u64 owner, u32 count, bool fromEnd) -> u32 { // where `count` maps in a row are this owner's
        for (u32 k = 0; k + count <= kMaps; ++k) {
            const u32 at = fromEnd ? kMaps - count - k : k;
            if (std::all_of(m_maps.begin() + at, m_maps.begin() + at + count, [&](const Map& m) { return m.owner == owner; })) return at;
        }
        return kNone;
    };
    // Those that have their maps first; then the others, in what's free. Point lights fill from the front and spots from the end, so the
    // gaps stay whole sixes most of the time.
    for (const bool settled : {true, false})
        for (const Wish& w : wishes) {
            const LocalLight& light = lights[w.light];
            const u32 maps = mapsFor(light);
            if (m_lit[w.light].first != kNone) continue;
            u32 first = run(w.owner, maps, maps == 1);
            if (!settled && first == kNone) {
                for (Map& m : m_maps)
                    if (m.owner == w.owner) m = {}; // it was a spot and is a point light now, or the other way round
                first = run(0, maps, maps == 1);
                if (first == kNone) continue; // only gaps too small: without, until some are given back
            }
            if (first == kNone) continue;
            m_lit[w.light] = {first, maps, 2.0f * spread(light) / static_cast<float>(kSize)};
            for (u32 i = 0; i < kMaps; ++i)
                if (m_maps[i].owner == w.owner && (i < first || i >= first + maps)) m_maps[i] = {};
            for (u32 s = 0; s < maps; ++s) {
                m_maps[first + s].owner = w.owner;
                m_maps[first + s].viewProj = look(light, s);
            }
        }
}

} // namespace ayana::render
