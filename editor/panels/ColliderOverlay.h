#pragma once

#include "ColliderEdit.h"

#include <ayana/render/Camera2D.h>
#include <ayana/scene/Scene.h>

#include <imgui.h>

#include <functional>

namespace ayana::editor {

// Every active collider's outline (triggers in another color, one-way platforms with an arrow pointing up through
// them), as the Scene view and the Game view draw them. `selected` objects are drawn brighter; with `onlySelected`
// they're the only ones drawn. `hidden` ones aren't.
void drawColliderOutlines(const scene::Scene& scene, ImDrawList* dl, const render::Camera2D& camera, ImVec2 min,
                          ImVec2 max, float framebufferScale, const std::function<bool(scene::EntityId)>& selected,
                          bool onlySelected = false, const std::function<bool(scene::EntityId)>& hidden = {});

} // namespace ayana::editor
