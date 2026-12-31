#pragma once

#include <ayana/scene/Scene.h>

#include <string>
#include <vector>

// Which objects of a scene use an asset or point to another object: the menus' Find References In Scene (D-315). It looks
// through every component's reflected fields, so a new component is covered without anything here.

namespace ayana::editor {

struct EditorContext;

// In the open scene. Objects run a graph's script (D-426), and name the class of a C# or C++ one, not its file.
std::vector<scene::EntityId> objectsUsing(const EditorContext& ctx, const std::string& assetPath);
std::vector<scene::EntityId> objectsPointingTo(scene::Scene& scene, scene::EntityId target); // not its parent or children

} // namespace ayana::editor
