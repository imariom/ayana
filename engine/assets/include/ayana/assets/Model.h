#pragma once

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// glTF 2.0 import (.gltf with embedded or external buffers, and .glb) via cgltf.

namespace ayana::assets {

struct ModelVertex {
    math::vec3 position;
    math::vec3 normal;
    math::vec2 uv;
};

struct ModelMaterial {
    std::string name;
    math::vec4 baseColor{1, 1, 1, 1}; // linear RGBA (glTF baseColorFactor)
    float metallic = 0.0f;
    float roughness = 0.5f;
    std::string baseColorTexture;     // image URI, if any (not rendered yet: textured meshes arrive in M4)
};

// All triangles that share a material, with node transforms baked in (static mesh).
struct ModelMesh {
    std::vector<ModelVertex> vertices;
    std::vector<u32> indices; // triangle list, counter-clockwise front faces
    u32 material = 0;
};

struct ModelData {
    std::vector<ModelMesh> meshes;
    std::vector<ModelMaterial> materials;
    math::vec3 boundsMin{};
    math::vec3 boundsMax{};
    std::vector<std::string> bufferFiles; // the other files a .gltf keeps its geometry in, relative to it
    usize triangleCount() const;
};

// Loads the default scene of a glTF file. On failure returns nullopt and sets `error`.
std::optional<ModelData> loadModel(const std::filesystem::path& path, std::string* error = nullptr);

} // namespace ayana::assets
