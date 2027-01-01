#pragma once

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"

#include <array>
#include <filesystem>
#include <memory>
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
    math::vec3 emissive{};            // linear; above 1 with KHR_materials_emissive_strength
    float normalStrength = 1.0f;
    float occlusionStrength = 1.0f;
    math::vec2 tiling{1, 1};          // the color texture's KHR_texture_transform scale
    enum class Alpha : u8 { Opaque, Mask, Blend } alpha = Alpha::Opaque;
    float cutoff = 0.5f;
    bool doubleSided = false;
    // KHR_materials_clearcoat, _sheen and _diffuse_transmission (D-361), without their textures.
    float clearCoat = 0.0f, coatRoughness = 0.0f;
    math::vec3 sheen{};
    float sheenRoughness = 0.0f, lightThrough = 0.0f;
    math::vec3 throughColor{1, 1, 1}; // times the base color
    // Images: a file relative to the model ("textures/bark.png"), or "#2" for the third image inside it. Empty: none.
    std::string baseColorTexture, metallicRoughnessTexture, normalTexture, emissiveTexture, occlusionTexture;
};

// All triangles that share a material and a skin: of the whole model, with the nodes' transforms baked in, or of one node.
// A simpler version of a mesh, for when it's small on the screen (TODO 3.10, D-267). It uses the mesh's own vertices.
struct ModelLevel {
    std::vector<u32> indices;
    float error = 0.0f; // how far its surface is from the mesh's, at most, in the mesh's units
};

struct VirtualSource; // VirtualMesh.h

// What one of the model's shapes (ModelData::shapes) does to a mesh when it's there fully: the vertices that it moves.
struct ShapeChange {
    struct Moved {
        u32 vertex = 0;
        math::vec3 position{}, normal{}; // added to the vertex's
    };
    u32 shape = 0;
    std::vector<Moved> moved;
};
static_assert(sizeof(ShapeChange::Moved) == 28);

struct ModelMesh {
    std::vector<ModelVertex> vertices;
    // The streams that not every mesh has: empty, or one for each vertex (D-237).
    std::vector<math::vec4> tangents; // xyz, and the bitangent's side: bitangent = cross(normal, xyz) * w, up the texture
    std::vector<SkinVertex> skin;
    std::vector<std::array<u16, 4>> colors; // linear RGBA, 65535 is 1: they multiply the material's color
    i32 skinIndex = -1; // which of the file's skins the joints are in
    std::vector<u32> indices; // triangle list, counter-clockwise front faces
    std::vector<ShapeChange> changes; // morph targets (D-454): at most one for each shape
    std::vector<ModelLevel> levels; // each simpler than the one before; from importModel
    // A model imported as virtual geometry (D-362): its clusters. The rest is then a simpler mesh, for what can't draw them.
    std::shared_ptr<const VirtualSource> clusters;
    u32 material = 0;
    i32 node = -1; // ModelForm::Parts: whose it is, in ModelData::nodes; its vertices are in that node's space
};

// One of the objects a model was made of.
struct ModelNode {
    std::string name; // unique in the model: "Wheel", "Wheel (1)"; "Part 3" for a nameless one
    i32 parent = -1;  // comes before it; -1: none
    math::vec3 position{};
    math::quat rotation{};
    math::vec3 scale{1, 1, 1};
};

enum class ModelForm : u8 {
    Whole, // one mesh for each material: the fewest draws
    Parts, // the nodes, each with its own meshes, so that they can move (D-243)
    Animated, // as Whole, but every vertex follows joints, for playing the file's animations (D-261)
};

// What a vertex of an Animated model can follow: a joint of one of the file's skins, or a node with a mesh of its own.
struct ModelJoint {
    u32 node = 0;       // which it moves with
    math::mat4 toJoint; // from where the mesh was made to the joint's own space (glTF's inverse bind matrix)
    math::vec3 boxMin{}, boxMax{}; // around the vertices that follow it, in that space
};

// A morph target (D-454): another shape for a part of the model, like a smile or a closed eye. Meshes with one by the same name share it.
struct ModelShape {
    std::string name;  // unique in the model: "Smile"; "Shape 2" for a nameless one
    float rest = 0.0f; // how much of it there is when nothing says otherwise
};

// One of the file's animations.
struct ModelClip {
    enum class Path : u32 { Position, Rotation, Scale };
    enum class Between : u32 { Step, Linear, Cubic }; // how it gets from one key to the next
    struct Channel {
        u32 node = 0;
        Path path = Path::Position;
        Between between = Between::Linear;
        std::vector<float> times;       // seconds, rising
        std::vector<math::vec4> values; // one for each time; Cubic: the way in, the value, the way out
    };
    std::string name;
    float seconds = 0.0f;
    std::vector<Channel> channels;
    std::vector<Channel> shapes; // how much of a morph target there is, in x: `node` is which of ModelData::shapes
};

struct ModelData {
    std::vector<ModelMesh> meshes;
    std::vector<ModelNode> nodes; // Parts and Animated only
    std::vector<ModelJoint> joints; // Animated only: what ModelMesh::skin names
    std::vector<ModelClip> clips;   // Animated only
    std::vector<ModelShape> shapes; // in every form
    std::vector<ModelMaterial> materials;
    math::vec3 boundsMin{};
    math::vec3 boundsMax{};
    std::vector<std::string> kept; // the files importModel left in its cache, relative to it: the clusters' and its own. Only with clusters
    std::vector<std::string> bufferFiles; // the other files a .gltf keeps its geometry in, relative to it
    usize triangleCount() const;
};

// Which of the file's objects a model has the triangles of: a character without its cape, and the cape alone, which is cloth (D-462). Its nodes and
// joints stay the same either way.
struct ModelPick {
    std::vector<std::string> names; // of nodes, as ModelNode::name; empty: all of them
    bool without = false;           // all but those
};

// Loads the default scene of a glTF file. On failure returns nullopt and sets `error`. `pick`: not with ModelForm::Whole, which has no nodes.
std::optional<ModelData> loadModel(const std::filesystem::path& path, std::string* error = nullptr, ModelForm form = ModelForm::Whole, const ModelPick& pick = {});

// The encoded bytes (PNG, JPEG) of an image inside a glTF file: "#2" is index 2. An external image has none here.
std::optional<std::vector<u8>> loadModelImage(const std::filesystem::path& path, usize index, std::string* error = nullptr);

// Works out the tangents of the triangles from `firstIndex` on, as MikkTSpace defines them, from positions, normals and
// UVs. A vertex whose triangles disagree is split, so `vertices` can grow; `tangents` ends up as long.
void generateTangents(ModelMesh& mesh, usize firstIndex = 0);
// Some tangent square to `normal`, where UVs give no direction.
math::vec4 anyTangent(math::vec3 normal);

} // namespace ayana::assets
