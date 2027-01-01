#pragma once

// What a cloth is made of when it isn't a plain sheet (TODO 9.14, D-462): a modeled cape, or a sheet that has been torn. Physics moves its
// points; the corners that are drawn say which point they're at.

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Model.h"
#include "ayana/math/Math.h"

#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ayana::render {

struct ClothMesh {
    struct Corner {
        u32 point = 0;
        u32 smooth = 0; // corners with the same number share their normal: two at one point don't when there's a hard edge, or a front and a back
        math::vec2 uv{};
    };
    struct Look { // what has one material
        u32 material = 0; // of the model's
        u32 first = 0, count = 0; // in `indices`
    };
    std::vector<math::vec3> rest;  // where its points are as it was made, in the object's own space, or the character's
    std::vector<bool> black;       // whether the model's maker painted them black
    std::vector<assets::SkinVertex> skin; // which of the character's joints each point follows; empty when it isn't a character's
    std::vector<math::mat4> restJoints; // the character's, as it stands at rest: what moves the points (Skinning::joints)
    std::vector<Corner> corners;
    std::vector<u32> indices;      // of corners, three for each triangle
    std::vector<Look> looks;
    u32 smooths = 0;
    std::set<std::pair<u32, u32>> opened; // sides that are cut, by their points, the lower one first: the next cut goes on from where the last one ended
    std::vector<assets::ModelMaterial> materials; // the model's; empty for a sheet
    u64 revision = 0;              // another for each one that's made: what's drawn is made again

    u32 pointAt(usize index) const { return corners[indices[index]].point; }
};
u64 nextClothRevision();

// At most this many points are simulated.
inline constexpr usize kMostClothPoints = 4096;

// From a model that's loaded already. Corners at the same place are one point.
std::shared_ptr<const ClothMesh> clothMeshOf(const assets::ModelData& model);
// A model, one of its parts (`part`), or a part of an animated one as it was made, following its joints (`worn`). Null, and why in `error`, when there's
// none, or it has too many points.
std::shared_ptr<const ClothMesh> loadClothMesh(const assets::AssetDatabase& database, std::string_view path, std::string_view part, bool worn, std::string* error = nullptr);

} // namespace ayana::render
