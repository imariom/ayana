#pragma once

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"

#include <array>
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

// How a vertex follows the joints of a skeleton. The weights add up to 65535.
struct SkinVertex {
    std::array<u16, 4> joints{};
    std::array<u16, 4> weights{};
};
static_assert(sizeof(SkinVertex) == 16);

struct ModelMaterial {
    std::string name;
    math::vec4 baseColor{1, 1, 1, 1}; // linear RGBA (glTF baseColorFactor)
    float metallic = 0.0f;
    float roughness = 0.5f;
    std::string baseColorTexture;     // image URI, if any (not rendered yet: textured meshes arrive in M4)
};

// All triangles that share a material and a skin, with node transforms baked in (static mesh).
struct ModelMesh {
    std::vector<ModelVertex> vertices;
    // The streams that not every mesh has: empty, or one for each vertex (D-237).
    std::vector<math::vec4> tangents; // xyz, and the bitangent's side: bitangent = cross(normal, xyz) * w, up the texture
    std::vector<SkinVertex> skin;
    i32 skinIndex = -1; // which of the file's skins the joints are in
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

// Works out the tangents of the triangles from `firstIndex` on, as MikkTSpace defines them, from positions, normals and
// UVs. A vertex whose triangles disagree is split, so `vertices` can grow; `tangents` ends up as long.
void generateTangents(ModelMesh& mesh, usize firstIndex = 0);
// Some tangent square to `normal`, where UVs give no direction.
math::vec4 anyTangent(math::vec3 normal);

} // namespace ayana::assets
