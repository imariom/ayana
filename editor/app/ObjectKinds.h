#pragma once

#include "Theme.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/reflect/Type.h>
#include <ayana/scene/Scene.h>

// What kind of thing an object, a component or an asset is, for its icon's color: a camera is blue in the Hierarchy, the
// Inspector, the Scene view and the palette, and a texture has the color of the sprites it's for (D-322).

namespace ayana::editor {

enum class ObjectKind : std::uint8_t { Other, Camera, Light, Sprite, Tilemap, Mesh, Effect, Audio, Ui };

ObjectKind objectKind(const scene::Scene& scene, scene::EntityId id);
ObjectKind componentKind(const reflect::TypeInfo& type);
ObjectKind assetKind(assets::AssetType type);
Color kindColor(ObjectKind kind); // Other: the neutral icon color

} // namespace ayana::editor
