#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Terrain.h"
#include "ayana/render/TerrainCache.h"
#include "ayana/scene/Components.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Landscapes in a scene (TODO 5.16, D-367). Terrain.h is about something else: tiles that choose themselves.
namespace ayana::scene {

class Scene;

render::TerrainShape terrainShape(const Terrain3D& t);
render::TerrainLook terrainLook(const Terrain3D& t);
u32 wallsOf(const Terrain3D& t); // the layer its caves show
std::vector<assets::PlantRule> plantRules(const Foliage& f, const Terrain3D& t); // D-368

// The ground as games ask about it: read when first needed, and again when its file changes.
class Grounds {
public:
    void init(const assets::AssetDatabase* database);
    const assets::TerrainData* get(const std::string& path); // null: there's none, or it can't be read

private:
    struct Entry {
        u64 revision = 0;
        std::optional<assets::TerrainData> data;
    };
    const assets::AssetDatabase* m_database = nullptr;
    std::map<std::string, Entry> m_entries;
};

// Where on the ground a point in the world is, 0 to 1 along each side; none beside it.
std::optional<math::vec2> placeOn(const math::mat4& world, const Terrain3D& t, math::vec3 point);
// The ground above or below a point, in the world: right for a ground that isn't tilted. In a cave its floor; none in a hole.
std::optional<math::vec3> groundAt(const math::mat4& world, const Terrain3D& t, const assets::TerrainData& data, math::vec3 point);
// The first place where a ray meets the ground, as a distance along it, and which way it faces there. `normal` may be null.
std::optional<float> hitGround(const math::mat4& world, const Terrain3D& t, const assets::TerrainData& data, math::vec3 origin, math::vec3 dir, math::vec3* normal);

} // namespace ayana::scene
