#pragma once

#include "ayana/scene/Scene.h"
#include "ayana/scene/Shadows2D.h"

#include <vector>

namespace ayana::scene {

// What keeps a 2D scene dry, seen from the side (TODO 9.3, D-447): solid colliders that can be seen, tiles on collision layers, and Shadow Casters 2D. For each
// column of the view, how high the highest of them is.
class Roofs2D {
public:
    static constexpr usize kColumns = 1024;
    void update(const Scene& scene, float dt);
    void draw(render::Weather2DDraw& out, math::vec4 seen) const; // its lean is set already

private:
    struct Roof {
        ShadowOutline outline;
        bool open = false;  // a line: its last point doesn't join the first
        bool still = true;
    };
    std::vector<Roof> m_roofs, m_tiles;
    float m_tilesIn = 0.0f; // seconds until the tiles are looked at again: they seldom change, and a large map has many
};

} // namespace ayana::scene
