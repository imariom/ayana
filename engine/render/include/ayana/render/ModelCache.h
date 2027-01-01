#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Import.h"
#include "ayana/render/BackgroundImports.h"
#include "ayana/render/ClothMesh.h"
#include "ayana/render/Mesh.h"
#include "ayana/render/RenderWorld.h"

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::render {

struct CachedModel {
    struct Part {
        GpuMesh mesh;
        Material material;      // the factors alone
        u32 index = 0;          // into `materials`
        std::shared_ptr<const MeshMorph> morph; // null: none of the shapes changes it
    };
    std::vector<Part> parts;    // one per material
    std::vector<assets::ModelMaterial> materials; // the file's: MaterialCache::ofModel() makes them
    math::vec3 boundsMin{}, boundsMax{};
    // With ModelCache::keepShapes: where its vertices are, and the three of each triangle.
    std::vector<math::vec3> points;
    std::vector<u32> corners;
    std::vector<assets::ModelNode> nodes;   // ModelForm::Animated only: the skeleton,
    std::vector<assets::ModelJoint> joints; // what the vertices follow,
    std::vector<std::string> clips;         // and its animations' names
    std::vector<assets::ModelShape> shapes; // its morph targets (D-454), in every form
    usize triangles = 0;
    usize virtualTriangles = 0; // of the parts drawn as virtualized geometry (D-362), in full; `triangles` has their simpler mesh's
    usize levels = 0;           // how many simpler versions it has (of the part with the most)
    u64 revision = 0;           // another one each time the file is loaded
    bool failed = false;
};

// GPU meshes for the project's model assets (glTF / GLB), loaded on first use
// and reloaded when the asset database reports a change.
class ModelCache {
public:
    void init(rhi::Device& device, const assets::AssetDatabase& database);
    void shutdown();
    bool keepShapes = false; // keep points and corners, for what's loaded from now on. The editor does; a game has no use for them

    // Loads on demand. Returns nullptr if `path` is not a model asset.
    const CachedModel* get(std::string_view path);
    // One part of it, by its name, in that part's own space (D-243); an empty name is the whole model. Nullptr if there's none.
    const CachedModel* get(std::string_view path, std::string_view part);
    // With a skin, for playing its animations on (D-261).
    const CachedModel* animated(std::string_view path);
    // The same without some of its parts, which are cloth (D-462).
    const CachedModel* animated(std::string_view path, const std::vector<std::string>& without);
    // A model or a part of it as cloth (loadClothMesh); null when it can't be.
    std::shared_ptr<const ClothMesh> cloth(const std::string& path, const std::string& part, bool worn);
    // Its parts, parents first. Loads them all: asked for only when they're used.
    std::span<const assets::ModelNode> parts(std::string_view path);

    // As TextureCache's (D-206); update() uploads one model a frame.
    void preload(const std::string& path, JobSystem& jobs, assets::ModelForm form = assets::ModelForm::Whole);
    // The materials of one that's there already, whole or in parts: never loads.
    std::span<const assets::ModelMaterial> loadedMaterials(const std::string& path) const;
    bool loading(const std::string& path) const { return m_imports.pending(path) || m_imports.pending(path + std::string(kParts)) || m_imports.pending(path + std::string(kAnimated)); }
    void update();
    void onAssetsChanged(std::span<const assets::AssetChange> changes);

private:
    using Imports = BackgroundImports<assets::ModelData>;
    static constexpr std::string_view kParts = "|parts"; // after the path: an import of that form
    static constexpr std::string_view kAnimated = "|animated";
    static std::string taskOf(const std::string& path, assets::ModelForm form);
    struct Parts {
        std::vector<assets::ModelNode> nodes;
        std::vector<assets::ModelMaterial> materials;
        std::unordered_map<std::string, CachedModel> models; // by node name, those with a mesh
    };
    const assets::AssetInfo* modelAt(std::string_view path) const;
    Parts* partsOf(std::string_view path);
    Imports::Result import(const std::string& path, assets::ModelForm form) const;
    void startImport(const std::string& path, assets::ModelForm form);
    void finish(const std::string& path, CachedModel& out, Imports::Result result);
    void finishParts(const std::string& path, Parts& out, Imports::Result result);
    void addPart(CachedModel& out, const assets::ModelData& model, const assets::ModelMesh& mesh, const std::string& path);
    void release(Parts& p);
    assets::ModelImport settingsOf(std::string_view path) const;
    void release(CachedModel& m);

    rhi::Device* m_device = nullptr;
    const assets::AssetDatabase* m_database = nullptr;
    std::unordered_map<std::string, CachedModel> m_models;
    std::unordered_map<std::string, CachedModel> m_animated;
    std::unordered_map<std::string, CachedModel> m_dressed; // by path, then the parts it's without, a line each
    std::unordered_map<std::string, std::shared_ptr<const ClothMesh>> m_cloths; // the same
    std::unordered_map<std::string, Parts> m_parts;
    Imports m_imports;
    JobSystem* m_jobs = nullptr; // as preload() was last given
    u64 m_loads = 0;
};

} // namespace ayana::render
