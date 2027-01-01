#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Import.h"
#include "ayana/render/BackgroundImports.h"
#include "ayana/render/MaterialAsset.h"
#include "ayana/render/ShaderAsset.h"
#include "ayana/render/SkyCache.h"
#include "ayana/rhi/Device.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ayana::render {

// A material as the renderer takes it: its settings, and its textures on the GPU (null: it has none there).
struct GpuMaterial {
    MaterialAsset asset;
    rhi::TextureHandle baseColor, metallicRoughness, normal, emissive, occlusion;
    bool bare = false; // a style on its own (Styles.h): what it's put on keeps its settings
    enum class Sampling : u8 { Repeat, SpritePixelated, SpriteSmooth } sampling = Sampling::Repeat; // lit sprites' clamp (D-280)
    // The project's shader that draws it (D-354), null for the engine's; its settings' numbers and its textures, in its order.
    std::shared_ptr<const GpuShader> shader;
    std::array<math::vec4, ShaderAsset::kMaxValues> values{};
    std::array<rhi::TextureHandle, ShaderAsset::kMaxTextures> textures{};
    // The shader when it draws those, else null.
    const GpuShader* shaderFor(ShaderUse use) const { return shader && shader->draws(use) ? shader.get() : nullptr; }
    // The numbers as the shader reads them, with an object's own in place of the material's.
    std::array<math::vec4, ShaderAsset::kMaxValues + 1> block(std::span<const MaterialSetting> own, float time, math::vec2 textureSize = {}) const;
};

// The project's material assets (D-238), loaded on first use and again when a file changes. Their textures are its own, not
// TextureCache's: those are made for sprites, while these repeat, have mip levels, and aren't all colors.
class MaterialCache {
public:
    MaterialCache();
    ~MaterialCache();
    // `pictures`: where the pictures are that cameras draw into (D-451), which a material can show.
    void init(rhi::Device& device, const assets::AssetDatabase& database, class TextureCache* pictures = nullptr);
    void picturesChanged() { m_materials.clear(); } // some have another texture now
    void shutdown();

    // Loads on demand. Nullptr if `path` is not a material asset. Good until the next call that isn't get().
    const GpuMaterial* get(std::string_view path);
    // `of` with a style's shader. Kept as `name`, which starts with that of `of`.
    const GpuMaterial* styled(const GpuMaterial& of, const GpuMaterial& style, const std::string& name);
    // A shader on its own, with its settings as they usually are: for a preview (D-374).
    const GpuMaterial* ofShader(const std::string& shader, bool seeThrough);
    // The look a model file gives part of itself (D-242): its material number `index`, kept under "Models/robot.glb#0".
    const GpuMaterial* ofModel(const std::string& model, u32 index, const assets::ModelMaterial& material);
    // A landscape's (D-367): its layers' textures and settings, from its look.
    void terrain(struct CachedTerrain& t);
    // Shows other settings than the file's, while they're being edited; nullptr ends it.
    void preview(const std::string& path, const MaterialAsset* asset);

    // As TextureCache's (D-206): a material's textures load on worker threads.
    void preload(const std::string& path, JobSystem& jobs);
    void preloadModel(const std::string& model, u32 index, const assets::ModelMaterial& material, JobSystem& jobs);
    bool loadingModel(const std::string& model, const assets::ModelMaterial& material);
    bool loading(const std::string& path);
    void update();
    void onAssetsChanged(std::span<const assets::AssetChange> changes);

    // What's made of textures, for who prepares a project's (packaging): a texture's path and what it's used for, those of a material, and the
    // settings of a model's own.
    using Key = std::pair<std::string, assets::TextureUse>;
    static std::vector<Key> texturesOf(const MaterialAsset& m, const ShaderAsset* shader); // the first five: the engine's own
    static MaterialAsset settingsOf(const std::string& model, const assets::ModelMaterial& material);

    ShaderCache shaders; // the materials' own (D-354)
    SkyCache skies; // the same files' life, so whoever has materials has these
    std::unique_ptr<class TerrainCache> terrains; // and landscapes (D-367)

private:
    using Imports = BackgroundImports<assets::PackedTexture>;
    static std::string taskName(const Key& key) { return key.first + (key.second == assets::TextureUse::Color ? "|color" : key.second == assets::TextureUse::Normal ? "|normal" : "|data"); }
    // Reads a texture: an image file, or one inside a model ("Models/robot.glb#2"). Null if there's neither.
    using Reader = std::function<std::optional<assets::PackedTexture>(std::string& error)>;
    Reader readerOf(const Key& key) const;
    void preloadTextures(const MaterialAsset& material, JobSystem& jobs);
    bool loadingTextures(const MaterialAsset& material);
    MaterialAsset parse(const std::string& path) const;
    void resolve(GpuMaterial& m);
    rhi::TextureHandle texture(const Key& key);
    void forgetTextures(const std::function<bool(const std::string&)>& which);
    void finish(const Key& key, Imports::Result result);

    class TextureCache* m_pictures = nullptr;
    rhi::Device* m_device = nullptr;
    const assets::AssetDatabase* m_database = nullptr;
    std::map<std::string, std::unique_ptr<GpuMaterial>, std::less<>> m_materials;
    std::map<Key, rhi::TextureHandle> m_textures; // null: it can't be loaded, which was reported
    Imports m_imports;
    std::map<std::string, Key> m_tasks; // what each import is for
};

} // namespace ayana::render
