#include "ayana/render/ClothMesh.h"

#include "ayana/assets/Import.h"

#include <atomic>
#include <cmath>
#include <format>
#include <map>
#include <tuple>

namespace ayana::render {

using math::vec3;

u64 nextClothRevision() {
    static std::atomic<u64> last{0};
    return ++last;
}

std::shared_ptr<const ClothMesh> clothMeshOf(const assets::ModelData& model) {
    auto out = std::make_shared<ClothMesh>();
    std::map<std::tuple<float, float, float>, u32> points;
    struct Group {
        vec3 normal;
        u32 number;
    };
    std::vector<std::vector<Group>> groups; // of each point
    for (const assets::ModelMesh& m : model.meshes) {
        if (m.indices.size() < 3) continue;
        const auto base = static_cast<u32>(out->corners.size());
        for (usize i = 0; i < m.vertices.size(); ++i) {
            const assets::ModelVertex& v = m.vertices[i];
            const auto [it, isNew] = points.try_emplace({v.position.x + 0.0f, v.position.y + 0.0f, v.position.z + 0.0f}, static_cast<u32>(out->rest.size()));
            if (isNew) {
                out->rest.push_back(v.position);
                out->black.push_back(false);
                groups.emplace_back();
                if (i < m.skin.size()) out->skin.push_back(m.skin[i]);
            }
            if (i < m.colors.size() && m.colors[i][0] < 32768 && m.colors[i][1] < 32768 && m.colors[i][2] < 32768) out->black[it->second] = true;
            std::vector<Group>& mine = groups[it->second];
            u32 smooth = out->smooths;
            for (const Group& g : mine)
                if (math::dot(g.normal, v.normal) > 0.7f) smooth = g.number;
            if (smooth == out->smooths) mine.push_back({v.normal, out->smooths++});
            out->corners.push_back({.point = it->second, .smooth = smooth, .uv = v.uv});
        }
        ClothMesh::Look look{.material = m.material, .first = static_cast<u32>(out->indices.size()), .count = 0};
        for (usize i = 0; i + 2 < m.indices.size(); i += 3) {
            const u32 a = base + m.indices[i], b = base + m.indices[i + 1], c = base + m.indices[i + 2];
            const u32 pa = out->corners[a].point, pb = out->corners[b].point, pc = out->corners[c].point;
            if (pa == pb || pb == pc || pc == pa) continue;
            out->indices.insert(out->indices.end(), {a, b, c});
        }
        look.count = static_cast<u32>(out->indices.size()) - look.first;
        if (look.count > 0) out->looks.push_back(look);
    }
    if (out->skin.size() != out->rest.size()) out->skin.clear();
    std::vector<math::mat4> places;
    for (const assets::ModelNode& n : model.nodes) {
        const math::mat4 local = math::trs(n.position, n.rotation, n.scale);
        places.push_back(n.parent >= 0 ? places[static_cast<usize>(n.parent)] * local : local);
    }
    if (!out->skin.empty())
        for (const assets::ModelJoint& j : model.joints) out->restJoints.push_back(places[j.node] * j.toJoint);
    out->materials = model.materials;
    out->revision = nextClothRevision();
    return out;
}

std::shared_ptr<const ClothMesh> loadClothMesh(const assets::AssetDatabase& database, std::string_view path, std::string_view part, bool worn, std::string* error) {
    std::string why;
    const auto fail = [&](std::string what) -> std::shared_ptr<const ClothMesh> {
        if (error) *error = std::move(what);
        return nullptr;
    };
    const assets::AssetInfo* a = database.find(path);
    if (!a || a->type != assets::AssetType::Model) return fail("it isn't a model in the project");
    assets::ModelImport settings = assets::ModelImport::from(a->settings);
    settings.levels = settings.clusters = false; // as it is, however far away
    const assets::ModelForm form = worn ? assets::ModelForm::Animated : part.empty() ? assets::ModelForm::Whole : assets::ModelForm::Parts;
    assets::ModelPick pick;
    if (!part.empty()) pick.names.emplace_back(part);
    const auto model = assets::importModel(database.absolutePath(a->path), settings, database.cacheFolder(), &why, form, pick);
    if (!model) return fail(why);
    auto made = clothMeshOf(*model);
    if (made->indices.empty()) return fail("it has no triangles");
    for (const vec3 p : made->rest)
        if (!std::isfinite(p.x + p.y + p.z)) return fail("its points aren't numbers");
    if (made->rest.size() > kMostClothPoints) return fail(std::format("it has {} points, and cloth can have {}: use a simpler model", made->rest.size(), kMostClothPoints));
    return made;
}

} // namespace ayana::render
