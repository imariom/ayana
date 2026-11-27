#pragma once

#include "EditorContext.h"

#include <imgui.h>

#include <span>

namespace ayana::editor {

class Panel;

// Draws the STYLE.md panel chrome for every visible node of a dockspace:
// rounded card, 40 pt header, tabs (grip, type icon, title) and header
// actions. Must be called right after ImGui::DockSpace() each frame.
void drawDockChrome(ImGuiID dockspaceId, std::span<Panel* const> panels, EditorContext& ctx);

} // namespace ayana::editor
