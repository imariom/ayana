#include "ayana/scene/FarCells.h"

#include <algorithm>
#include <atomic>

namespace ayana::scene {

FarCell farCellOf(const Scene& cell) {
    static std::atomic<u32> numbers{0};
    FarCell out;
    const auto next = [] { return EntityId{0x40000000u | (numbers++ & 0x3fffffffu), 0}; }; // far above any object's
    for (const EntityId e : cell.all()) {
        const MeshRenderer* m = cell.get<MeshRenderer>(e);
        const Terrain3D* t = cell.get<Terrain3D>(e);
        if ((!m && !t) || !cell.isActiveInHierarchy(e)) continue;
        const math::mat4 place = cell.worldMatrix(e);
        const Breakable* b = cell.get<Breakable>(e);
        if (m && m->enabled && !cell.get<Animator3D>(e) && !(b && b->broken))
            out.models.push_back({*m, place, std::max({length(place.cols[0].xyz()), length(place.cols[1].xyz()), length(place.cols[2].xyz())}), next()});
        if (t && t->enabled && !t->asset.empty()) out.grounds.push_back({*t, place, next()});
    }
    return out;
}

} // namespace ayana::scene
