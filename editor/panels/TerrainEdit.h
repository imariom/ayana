#pragma once

#include "../app/EditorContext.h"

#include <ayana/scene/Components.h>

#include <imgui.h>

// Shaping and painting a Terrain's ground (TODO 5.16, D-367).
namespace ayana::editor {

// The brushes in the 3D Scene view, on the selected Terrain. Every frame; true while the mouse is theirs. What a stroke does shows at once, and
// the file is written when it ends, as one step to undo.
bool handleGroundTool(EditorContext& ctx, ImVec2 min, ImVec2 max);
// The Inspector's rows above a Terrain's fields: the brushes and their settings, Make Hills, a height map, and how fine the ground is.
void drawTerrainExtras(EditorContext& ctx, scene::EntityId id, const scene::Terrain3D& t);
// And above a Foliage's (D-368): the brush that grows and clears its plants.
void drawFoliageExtras(EditorContext& ctx, scene::EntityId id, const scene::Foliage& f);

} // namespace ayana::editor
