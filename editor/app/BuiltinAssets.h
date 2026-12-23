#pragma once

#include <ayana/render/RenderWorld.h>

#include <span>
#include <string>
#include <string_view>

// What comes with the engine, shown in the Assets panel's Engine folder. Meshes and the material drag into a scene like the
// project's own (D-327); the shaders are listed so people know what draws their game.

namespace ayana::editor {

struct BuiltinAsset {
    enum class Kind { Mesh, Material, Style, Shader };
    const char* name;
    Kind kind;
    render::MeshId mesh;
    const char* about; // for its tooltip and the Inspector
};

std::span<const BuiltinAsset> builtinAssets();
const BuiltinAsset* findBuiltin(std::string_view name);
std::string builtinMaterial(std::string_view name); // what an object it's dropped on has as its material: "engine:Outline", or ""
const char* builtinKindName(BuiltinAsset::Kind kind);

inline constexpr const char* kPayloadBuiltin = "AYANA_BUILTIN"; // its name (chars, no terminator)

} // namespace ayana::editor
