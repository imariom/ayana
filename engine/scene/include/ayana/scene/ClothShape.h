#pragma once

// Cloth (TODO 4.17, D-292): where a cloth's points are as it hangs at rest, and which are pinned to its object.

#include "ayana/scene/Components.h"

namespace ayana::scene {

// A point of the grid on its object, before the object's placing: across X, hanging down -Y. Row by row from the top.
inline math::vec3 clothRestPoint(const Cloth& c, u32 column, u32 row) {
    const float u = static_cast<float>(column) / static_cast<float>(c.columns - 1), v = static_cast<float>(row) / static_cast<float>(c.rows - 1);
    return {(c.pin == Cloth::Pin::LeftEdge ? u : u - 0.5f) * c.size.x, -v * c.size.y, 0.0f};
}

inline bool clothPinned(const Cloth& c, u32 column, u32 row) {
    switch (c.pin) {
    case Cloth::Pin::TopEdge: return row == 0;
    case Cloth::Pin::TopCorners: return row == 0 && (column == 0 || column == c.columns - 1);
    case Cloth::Pin::LeftEdge: return column == 0;
    }
    return false;
}

inline bool clothFits(const Cloth& c) { return c.columns >= 2 && c.rows >= 2 && c.columns <= 48 && c.rows <= 48; }

} // namespace ayana::scene
