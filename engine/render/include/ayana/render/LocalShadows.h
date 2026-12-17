#pragma once

#include "ayana/render/RenderWorld.h"

#include <array>
#include <span>
#include <vector>

namespace ayana::render {

// Which point and spot lights have shadow maps, and which ones (TODO 3.2, D-260). There's a fixed number of maps, all of one size: a spot
// takes one, a point light six, one for each side of a cube around it. The lights nearest to the camera come first.
class LocalShadows {
public:
    static constexpr u32 kMaps = 32, kSize = 512; // 32 MB
    static constexpr u32 kNone = ~0u;

    struct Lit {
        u32 first = kNone; // its first map
        u32 maps = 0;
        float texel = 0.0f; // how large one of their pixels is, one unit away from the light
    };
    // Shares the maps out between these lights. A light keeps the ones it had.
    void share(std::span<const LocalLight> lights, math::vec3 eye);

    std::span<const Lit> lights() const { return m_lit; } // as they were given
    const math::mat4& viewProj(u32 map) const { return m_maps[map].viewProj; } // reverse-Z
    // Whether the map has to be drawn again: what's in it isn't `content` as this light sees it. It counts as drawn from then on.
    bool stale(u32 map, u64 content);
    void forget(); // the maps' texture is a new one: nothing is drawn in it

    // The projection of one of a light's maps.
    static math::mat4 look(const LocalLight& light, u32 side);
    static u32 mapsFor(const LocalLight& light); // 6: also for a cone too wide for one
    static float spread(const LocalLight& light); // the tangent of half a map's angle

private:
    struct Map {
        u64 owner = 0;
        math::mat4 viewProj;
        u64 drawn = 0; // a hash of what's in it; 0: nothing that counts
    };
    std::array<Map, kMaps> m_maps;
    std::vector<Lit> m_lit;
};

// Adds bytes to a hash (FNV-1a, 64 bits, eight bytes at a time).
u64 mixHash(u64 hash, const void* data, usize bytes);

} // namespace ayana::render
