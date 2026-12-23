#pragma once

// Fields that the Animator's graph and its clip editor share.

#include "../app/EditorContext.h"

#include <optional>
#include <string>
#include <vector>

namespace ayana::editor {

std::optional<std::string> readAsset(EditorContext& ctx, const std::string& path);
// A text field that edits `value` and says when the edit is done (focus left or Enter).
bool textField(const char* id, std::string& value, float width, const char* hint = "");
// The project's assets of `type`, and none.
bool assetCombo(EditorContext& ctx, const char* id, std::string& path, assets::AssetType type, float width);
// One of `names`, or none when `none` says how that's called. Without names (no model to ask), a text field.
bool nameCombo(const char* id, std::string& value, const std::vector<std::string>& names, const char* none, float width);

} // namespace ayana::editor
