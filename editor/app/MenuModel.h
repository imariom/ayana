#pragma once

#include <ayana/platform/Platform.h>

#include <vector>

namespace ayana::editor {

// Draws menu model items with ImGui (inside BeginMenu / BeginPopup), as the
// in-window menu bar does. Used for context menus that share the model.
void drawMenuItems(const std::vector<platform::MenuItem>& items);

} // namespace ayana::editor
