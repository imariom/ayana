#pragma once

#include "ayana/scene/Scene.h"

#include <unordered_map>
#include <vector>

namespace ayana::scene {

// What walks and rolls through the snow leaves tracks (TODO 9.3, D-445). A map of the ground around the camera, seen from above, keeps for each place how high
// the lowest thing was that went over it, and when. The shader compares that with how high the ground is there, so nothing here has to know the ground.
// "When" is counted in fillings: how often the snow that fell since the start would have filled a track.
class SnowTracks {
public:
    static constexpr u32 kSide = 2048, kPerUnit = 32, kChunk = render::PixelWorldDraw::kChunk, kChunks = kSide / kChunk; // points

    // A frame of it. `depth`: how deep the snow is; `fills`: how much of a filling fell in it.
    void update(const Scene& scene, float depth, float fills);
    void draw(render::WeatherDraw& out) const;
    // What the shader makes of a place: how far something at `at` is pressed down, 0 to 1. For tests.
    float pressedAt(math::vec3 at) const;

private:
    struct Mover {
        math::vec3 at;      // where it was
        float walked = 0.0f; // since its last footprint
        bool left = false;
        u32 seen = 0;
    };
    u32 now() const; // the time as a point keeps it: 1 to 65535. 0: nothing was there
    void look(math::vec3 middle);
    void press(i64 x, i64 z, float height);
    void footprint(math::vec3 at, math::vec2 way, float size);
    void clean();

    std::vector<u32> m_points, m_changed; // height in 1/1024 units, around every 64, and above it the time; and how often each chunk changed
    std::unordered_map<u64, Mover> m_movers;
    i64 m_chunkX = 0, m_chunkZ = 0; // the map's first chunk, of the world's
    double m_filled = 0.0;
    double m_cleaned = 0.0;
    float m_depth = 0.0f;
    u32 m_frame = 0;
};

} // namespace ayana::scene
