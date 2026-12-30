#pragma once

// What the panels that show a file as a graph have in common: Material Graph (D-374) and Behavior (D-412).

#include "AnimatorFields.h"
#include "InspectorFields.h"

#include "../app/EditorContext.h"
#include "../app/Fonts.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include <ayana/assets/AssetDatabase.h>

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace ayana::editor {

inline u64 revisionOf(EditorContext& ctx, const std::string& path) {
    const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(path) : nullptr;
    return a ? a->revision : 0;
}

inline std::string lower(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

inline void heading(const char* text) {
    ImGui::Dummy({0.0f, 6.0f});
    ui::text(text, fonts().semibold, metrics().fontUi, colors().textPrimary.u32());
    ImGui::Dummy({0.0f, 2.0f});
}
inline void wrapped(const std::string& text, const Color& color) {
    ImGui::PushStyleColor(ImGuiCol_Text, color.vec4());
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}
// A text row; true when it's done.
inline bool textRow(const char* label, std::string& value, const char* hint, std::string_view tooltip = {}) {
    ImGui::PushID(label);
    inspector::propertyLabel(label, tooltip);
    const bool done = textField("##text", value, ImGui::GetContentRegionAvail().x, hint);
    ImGui::PopID();
    return done;
}
inline bool switchRow(const char* label, bool& value, std::string_view tooltip = {}) {
    ImGui::PushID(label);
    inspector::propertyLabel(label, tooltip);
    const bool changed = ui::checkboxField("##on", value);
    ImGui::PopID();
    return changed;
}

} // namespace ayana::editor
