#pragma once

// Cloth (TODO 4.17, D-292): where a cloth's points are as it hangs at rest, and which are pinned to its object; and tearing (TODO 9.14, D-462).

#include "ayana/render/ClothMesh.h"
#include "ayana/scene/Scene.h"

#include <span>
#include <utility>
#include <vector>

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
    case Cloth::Pin::Painted: return false;
    }
    return false;
}

inline bool clothFits(const Cloth& c) { return c.columns >= 2 && c.rows >= 2 && c.columns <= 48 && c.rows <= 48; }

// Whether it's a model, or a part of the character it's under, and not a sheet.
inline bool clothModeled(const Cloth& c) { return !c.model.empty() || !c.part.empty(); }
// Which model, and whether it's worn by a character: then `character` has it, and doesn't draw that part itself.
struct ClothSource {
    std::string model;
    EntityId character = kNoEntity; // none: it's a model of its own
};
ClothSource clothSource(const Scene& scene, EntityId id, const Cloth& c);

// The sheet as a mesh, for when it's torn.
render::ClothMesh clothSheet(const Cloth& c);
// Which points of a mesh stay where they are.
std::vector<bool> clothPins(const render::ClothMesh& mesh, const Cloth& c);
// Where a character's joints have put the points, in its own space.
std::vector<math::vec3> clothWorn(const render::ClothMesh& mesh, std::span<const math::mat4> joints);

// Which points still hang together with a pinned one.
std::vector<bool> clothHeld(const render::ClothMesh& mesh, const std::vector<bool>& pinned);

// --- Tearing. `points`: where its points are now. What's torn gets points of its own, after the others; `from` says for each of those which one it was. ---

// Cuts it along the line between two points near it, edge by edge of its triangles. False when nothing comes apart; a cut too short for that is still
// remembered in `opened`, for the next one to go on from.
bool cutCloth(render::ClothMesh& mesh, std::span<const math::vec3> points, math::vec3 from, math::vec3 to, std::vector<u32>& copies);
// Whether any edge is: a look before tearing, which changes a copy.
bool clothStrained(const render::ClothMesh& mesh, std::span<const math::vec3> points, const std::vector<bool>& pinned, float scale, float most);
// Tears it where its edges are more than `most` times as long as they were made, at most `places` of them, the worst first. `scale`: how much larger the
// object is than its mesh. A tear goes across the edge, from an end of it that isn't pinned.
bool tearCloth(render::ClothMesh& mesh, std::span<const math::vec3> points, const std::vector<bool>& pinned, float scale, float most, int places, std::vector<u32>& copies);

} // namespace ayana::scene
