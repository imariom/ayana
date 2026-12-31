#pragma once

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/reflect/Annotations.h"

#include <string>
#include <string_view>
#include <vector>

namespace ayana::assets {
class AssetDatabase;
}

namespace ayana::render {

AYANA_ENUM()
enum class MaterialBlend : u32 {
    Opaque = 0,
    Cutout = 1,      // holes where the opacity is below the cutoff: leaves, fences
    Transparent = 2, // mixed with what's behind: glass
    Additive = 3,    // adds its light to what's behind: glows
};

// What a .material file holds (TODO 0.9, D-238): how a mesh's surface looks. A text file, a `key = value` line each:
//   base_color = 0.8 0.2 0.1
//   normal_texture = @<its id> Textures/bricks_n.png
// Textures are multiplied by the numbers beside them.
// A value for a setting of the material's shader (D-354): numbers, or a texture's path.
struct MaterialSetting {
    std::string name;
    math::vec4 value{};
    std::string texture;

    bool operator==(const MaterialSetting&) const = default;
};

AYANA_STRUCT()
struct MaterialAsset {
    AYANA_FIELD(Color)
    math::vec3 baseColor{1.0f, 1.0f, 1.0f};
    AYANA_FIELD(DisplayName = "Color Texture", Asset = Texture, Tooltip = "Its color, and its alpha as opacity")
    std::string baseColorTexture;
    AYANA_FIELD(Min = 0, Max = 1)
    float metallic = 0.0f;
    AYANA_FIELD(Min = 0, Max = 1)
    float roughness = 0.5f;
    AYANA_FIELD(DisplayName = "Metal/Rough Map", Asset = Texture, Tooltip = "Roughness in green, metallic in blue, as glTF has them")
    std::string metallicRoughnessTexture;
    AYANA_FIELD(DisplayName = "Normal Map", Asset = Texture, Tooltip = "Bumps and dents: a tangent space normal map with green up")
    std::string normalTexture;
    AYANA_FIELD(Min = 0, Max = 2, Tooltip = "How deep the normal map looks")
    float normalStrength = 1.0f;
    AYANA_FIELD(DisplayName = "Occlusion Map", Asset = Texture, Tooltip = "Corners that light from around doesn't reach: dark in red, as glTF has it")
    std::string occlusionTexture;
    AYANA_FIELD(DisplayName = "Occlusion", Min = 0, Max = 1, Tooltip = "How dark the occlusion map makes them")
    float occlusionStrength = 1.0f;
    AYANA_FIELD(Color, Tooltip = "Light the surface gives off")
    math::vec3 emissive{0.0f, 0.0f, 0.0f};
    AYANA_FIELD(Min = 0, Max = 20, Step = 0.05, Tooltip = "Above 1 it can bloom")
    float emissiveStrength = 1.0f;
    AYANA_FIELD(DisplayName = "Emissive Map", Asset = Texture)
    std::string emissiveTexture;
    // Not with a project's shader (D-361).
    AYANA_FIELD(Min = 0, Max = 1, DisplayName = "Clear Coat", Tooltip = "Lacquer over it: car paint, varnished wood, a wet stone")
    float clearCoat = 0.0f;
    AYANA_FIELD(Min = 0, Max = 1, DisplayName = "Coat Roughness")
    float coatRoughness = 0.05f;
    AYANA_FIELD(Color, Tooltip = "A soft glow of light along its edges, as from fibers: velvet, cotton, dust. Black: none")
    math::vec3 sheen{0.0f, 0.0f, 0.0f};
    AYANA_FIELD(Min = 0, Max = 1, DisplayName = "Sheen Roughness", Tooltip = "Lower keeps it nearer the edges")
    float sheenRoughness = 0.5f;
    AYANA_FIELD(Min = 0, Max = 1, DisplayName = "Light Through", Tooltip = "How much of the light passes into it and out elsewhere: leaves, skin, wax, paper")
    float lightThrough = 0.0f;
    AYANA_FIELD(Color, DisplayName = "Through Color", Tooltip = "What the inside makes of that light, times its own color: reddish for skin, yellowish for leaves")
    math::vec3 throughColor{1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Min = 0, Step = 0.01, DisplayName = "Through Depth", Tooltip = "World units after which a third of the light is left. Shadows tell how thick a thing is, so the light must cast them")
    float throughDepth = 0.1f;
    AYANA_FIELD(Min = 0, Max = 1, DisplayName = "Rain Drops", Tooltip = "How many drops hang on it and run down when Weather and Time makes it rain: for windows and other steep, smooth surfaces under the open sky")
    float rainDrops = 0.0f; // D-446
    AYANA_FIELD(Step = 0.05, Tooltip = "How often the textures repeat")
    math::vec2 tiling{1.0f, 1.0f};
    AYANA_FIELD(DisplayName = "Blend Mode")
    MaterialBlend blend = MaterialBlend::Opaque;
    AYANA_FIELD(Min = 0, Max = 1, Tooltip = "For Transparent, Additive and Cutout")
    float opacity = 1.0f;
    AYANA_FIELD(Min = 0, Max = 1, Tooltip = "Cutout: less opaque than this isn't drawn")
    float cutoff = 0.5f;
    AYANA_FIELD(Tooltip = "Draws the back of faces too: cloth, leaves, paper")
    bool doubleSided = false;
    AYANA_FIELD(Asset = Shader, Tooltip = "Slang code of the project's that says how it looks, on sprites and meshes. None: the engine's own")
    std::string shader;
    bool rich() const { return clearCoat > 0.0f || lightThrough > 0.0f || rainDrops > 0.0f || sheen.x > 0.0f || sheen.y > 0.0f || sheen.z > 0.0f; }
    AYANA_IGNORE()
    std::vector<MaterialSetting> settings; // the shader's that aren't as it has them: `set.<name> = ...` in the file

    bool operator==(const MaterialAsset&) const = default;
};

// What's wrong goes in `errors`; the rest is still used. Textures are found by their id first, so they can be moved.
// `assets` may be null.
MaterialAsset parseMaterial(std::string_view text, const assets::AssetDatabase* assets, std::vector<std::string>& errors);
std::string writeMaterial(const MaterialAsset& material, const assets::AssetDatabase* assets);

} // namespace ayana::render
