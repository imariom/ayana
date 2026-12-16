#pragma once

#include "EditorContext.h"

#include <imgui.h>

#include <span>

namespace ayana::editor {

class Panel;

struct DockChromeResult {
    bool addTabClicked = false; // "+" after a node's tabs was clicked
    const Panel* menu = nullptr; // its tab was right-clicked
};

// Draws the STYLE.md panel chrome for every visible dock node: rounded card,
// 40 pt header, tabs (grip, type icon, title, close) and header actions.
// Nodes of the main dockspace are drawn behind all windows; floating dock
// nodes are drawn into their host window. Call after DockSpace() and after
// all panels have begun (so floating hosts exist this frame).
DockChromeResult drawDockChrome(ImGuiID dockspaceId, std::span<Panel* const> panels, EditorContext& ctx);

} // namespace ayana::editor
