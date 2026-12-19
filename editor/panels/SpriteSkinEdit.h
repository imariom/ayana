#pragma once

// Sprite mesh deformation in the editor (TODO 4.24, D-299): making a Sprite Skin's mesh from its picture's outline, the
// Scene view's Bones and Weights tools, and the Inspector's part. Every change is a scene edit, so one undo step each.

#include "../app/EditorContext.h"

#include <ayana/scene/Components.h>

#include <imgui.h>

#include <optional>
#include <string>

namespace ayana::editor {

// Where an object's Sprite Skin lies in the world: its picture's middle, its scale, flip and turn.
struct SkinPlace {
    math::vec2 center{}, scale{1.0f, 1.0f};
    float cos = 1.0f, sin = 0.0f;
    bool flip = false;
    math::vec2 toWorld(math::vec2 p) const;
    math::vec2 toLocal(math::vec2 w) const;
};
std::optional<SkinPlace> skinPlace(const EditorContext& ctx, scene::EntityId id);

// Makes the mesh from the outline of the Sprite Renderer's picture (its frame showing now), with weights for the bones
// it has. An error to show, or empty.
std::string makeSkinMesh(EditorContext& ctx, scene::EntityId id);

// The selected object's bones (and with a tool on, its mesh) over the Scene view, and the tool's dragging. True while
// the tool has the mouse.
bool handleSkinTool(EditorContext& ctx, ImVec2 min, ImVec2 max);

// The Inspector's part of a Sprite Skin: Make Mesh, Auto Weights, the tools, and its bones.
void drawSkinExtras(EditorContext& ctx, scene::EntityId id, scene::SpriteSkin& skin);

} // namespace ayana::editor
