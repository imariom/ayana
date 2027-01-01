#pragma once

#include "ayana/scene/Components.h"
#include "ayana/scene/Scene.h"

#include <vector>

namespace ayana::scene {

// What's seen of a cell that isn't loaded (TODO 9.15, D-467): its models and terrains where they stand, and nothing that runs.
struct FarCell {
    struct Model {
        MeshRenderer look;
        math::mat4 place;
        float scale = 1.0f; // its largest
        EntityId id;        // no object's: what tells its draws from others'
    };
    struct Ground {
        Terrain3D look;
        math::mat4 place;
        EntityId id;
    };
    std::vector<Model> models;
    std::vector<Ground> grounds;
};
// Any thread. Characters are left out, as nobody moves them, and so is what has broken.
FarCell farCellOf(const Scene& cell);

} // namespace ayana::scene
