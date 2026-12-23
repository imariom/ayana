#include "BuiltinAssets.h"

#include <algorithm>
#include <array>

namespace ayana::editor {

std::span<const BuiltinAsset> builtinAssets() {
    using enum BuiltinAsset::Kind;
    static constexpr const char* kStyle = "A style: drop it on a sprite or a mesh, or choose it as its Material. It goes on top of the object's own look.";
    static constexpr const char* kSpriteStyle = "A style for sprites: drop it on one, or choose it as its Material.";
    static constexpr const char* kMeshStyle = "A style for meshes: drop it on one, or choose it as its Material. It goes on top of the object's own look.";
    static constexpr std::array kAssets{
        BuiltinAsset{"Plane", Mesh, render::MeshId::Plane, "A floor of one unit, seen from above. Drag it into the scene or onto an object in the Hierarchy."},
        BuiltinAsset{"Cube", Mesh, render::MeshId::Cube, "One unit on each side. Drag it into the scene or onto an object in the Hierarchy."},
        BuiltinAsset{"Sphere", Mesh, render::MeshId::Sphere, "One unit across. Drag it into the scene or onto an object in the Hierarchy."},
        BuiltinAsset{"Capsule", Mesh, render::MeshId::Capsule, "Two units high, one across: the size of a person's collider. Drag it into the scene or onto an object in the Hierarchy."},
        BuiltinAsset{"Cylinder", Mesh, render::MeshId::Cylinder, "One unit high and across. Drag it into the scene or onto an object in the Hierarchy."},
        BuiltinAsset{"Cone", Mesh, render::MeshId::Cone, "One unit high and across. Drag it into the scene or onto an object in the Hierarchy."},
        BuiltinAsset{"Rock", Mesh, render::MeshId::Rock, "1.3 million triangles, drawn with only the detail that can be seen. Drag it into the scene or onto an object in the Hierarchy."},
        BuiltinAsset{"Default", Material, render::MeshId::None, "What a new object looks like. Drop it on an object to go back to it from a material file."},
        BuiltinAsset{"Outline", Style, render::MeshId::None, kStyle}, // render::styles() (D-355)
        BuiltinAsset{"Glow", Style, render::MeshId::None, kSpriteStyle},
        BuiltinAsset{"Dissolve", Style, render::MeshId::None, kStyle},
        BuiltinAsset{"Flash", Style, render::MeshId::None, kStyle},
        BuiltinAsset{"Palette Swap", Style, render::MeshId::None, kSpriteStyle},
        BuiltinAsset{"Toon", Style, render::MeshId::None, kMeshStyle},
        BuiltinAsset{"Rim Light", Style, render::MeshId::None, kMeshStyle},
        BuiltinAsset{"mesh_pbr", Shader, render::MeshId::None, "Draws meshes: materials, lights and shadows. The engine uses it on its own."},
        BuiltinAsset{"grid", Shader, render::MeshId::None, "Draws the 3D Scene view's grid. The engine uses it on its own."},
        BuiltinAsset{"sky", Shader, render::MeshId::None, "Draws the sky. Set it with a Sky and Fog object."},
        BuiltinAsset{"tonemap", Shader, render::MeshId::None, "Turns bright light into colors a screen can show. Set it with a Post Processing object."},
    };
    return kAssets;
}

const BuiltinAsset* findBuiltin(std::string_view name) {
    const std::span<const BuiltinAsset> all = builtinAssets();
    const auto it = std::ranges::find_if(all, [&](const BuiltinAsset& b) { return b.name == name; });
    return it == all.end() ? nullptr : &*it;
}

std::string builtinMaterial(std::string_view name) {
    const BuiltinAsset* b = findBuiltin(name);
    return b && b->kind == BuiltinAsset::Kind::Style ? "engine:" + std::string(name) : std::string();
}

const char* builtinKindName(BuiltinAsset::Kind kind) {
    switch (kind) {
    case BuiltinAsset::Kind::Mesh: return "Mesh";
    case BuiltinAsset::Kind::Material: return "Material";
    case BuiltinAsset::Kind::Style: return "Style";
    case BuiltinAsset::Kind::Shader: return "Shader";
    }
    return "";
}

} // namespace ayana::editor
