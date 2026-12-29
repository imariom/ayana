#pragma once

// Inspector building blocks: themed rows (label + field) and the reflection-
// driven field editors the Inspector uses for every component (D-035).

#include "../app/EditorContext.h"

#include <ayana/render/ShaderAsset.h>
#include <ayana/reflect/Registry.h>

#include <imgui.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace ayana::editor::inspector {

inline constexpr float kLabelWidth = 96.0f;

void sectionDivider();

// Collapsible component header: chevron, optional enable checkbox, icon, title,
// badge, and a menu with `menuItems` (the button at the right, or a right click on the header).
// `onTitle` runs right after the title's click area, for drag and drop. `help`: what a "?" beside the menu says (D-396).
bool componentHeader(const char* id, bool& open, bool* enabled, const char* glyph, ImU32 iconColor, const char* title,
                     const char* badge, ImU32 badgeColor, const char* trailingIcon,
                     const std::function<void()>& menuItems = {},
                     const std::function<void()>& onTitle = {}, std::string_view help = {});

// After a component's header and what it shows: its background ends here (D-317).
void endSection();
// A quieter strip for a part of a component (Outline, Properties), with a switch when `enabled` is set. Its parts share
// the component's background.
// `note`: a few muted words at the right.
bool partHeader(const char* title, bool& open, bool* enabled = nullptr, std::string_view note = {});

// The left-hand label of a property row (and its tooltip on hover).
void propertyLabel(const char* label, std::string_view tooltip = {});

// Mono font, input height and radius for number fields.
struct FieldStyle {
    FieldStyle();
    ~FieldStyle();
    FieldStyle(const FieldStyle&) = delete;
    FieldStyle& operator=(const FieldStyle&) = delete;
};

// The look of a combo in a row, while it lives.
struct ComboStyle {
    ComboStyle() {
        const ThemeMetrics& m = metrics();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.0f, (m.inputHeight - m.fontUi) * 0.5f});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m.radiusInput);
        ImGui::PushStyleColor(ImGuiCol_Border, colors().borderControl.u32());
    }
    ~ComboStyle() {
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }
    ComboStyle(const ComboStyle&) = delete;
    ComboStyle& operator=(const ComboStyle&) = delete;
};

// X/Y/Z(/W) number fields with axis-colored letters.
bool vectorRow(const char* label, float* v, int count, float speed, const char* fmt, std::string_view tooltip = {});
inline bool vec3Row(const char* label, math::vec3& v, float speed, const char* fmt) {
    return vectorRow(label, &v.x, 3, speed, fmt);
}
// A sorting layer by name (D-214); true when another was picked. Goes after the row's propertyLabel.
bool sortingLayerCombo(EditorContext& ctx, std::string& layer);
// A collision layer of the project, by name (D-351); empty: the object's own. True when another was picked.
bool collisionLayerCombo(EditorContext& ctx, std::string& layer);
// Whether a range is one to slide over: not 0 to 1000000, nor one so wide for its step that a slider can't hit a value.
bool isSliderRange(double lo, double hi, double step);
// A number, `width` wide: a slider with a small box beside it when its range is one for it, or else a box (D-317).
bool numberField(float& v, float speed, double lo, double hi, double step, const char* fmt, float width);
bool floatRow(const char* label, float& v, float speed, float lo, float hi, const char* fmt, std::string_view tooltip = {});
bool colorRow(const char* label, math::vec3& col);
// A line of text; true once it's changed and left, or Return is pressed.
bool textRow(const char* label, std::string& value, std::string_view tooltip = {});
void readonlyRow(const char* label, const char* glyph, const char* value);
// A combo of names; `value` indexes them. Returns true on change.
bool choiceRow(const char* label, int& value, std::initializer_list<const char*> names, const char* tip = nullptr);
// Which part of a model an object shows ("": all of it); true when another was picked (D-243).
bool modelPartField(EditorContext& ctx, const std::string& model, std::string& part);
// An asset reference: a combo of the project's assets of `type` plus a drop target. Returns true on change.
bool assetField(EditorContext& ctx, const char* label, std::string& path, assets::AssetType type,
                std::string_view tooltip = {}, std::optional<render::ShaderUse> use = {}); // `use`: only the engine's styles for that

// A copy of a component's values, for the clipboard.
std::shared_ptr<void> copyOf(const reflect::TypeInfo& type, const void* object);
// Opens the row's menu (`items`) on a right click on its label. `row` is where the row started.
void propertyMenu(ImVec2 row, const std::function<void()>& items);

// The other selected objects' copies of what's being drawn, while it lives (D-391): a field whose values differ shows "—",
// each axis of a vector by itself.
class Others {
public:
    Others(const reflect::TypeInfo& type, const void* first, std::vector<const void*> others);
    ~Others();
    Others(const Others&) = delete;
    Others& operator=(const Others&) = delete;
};
// Whether a field of the type being drawn differs between them, for a row with a look of its own.
bool differs(std::string_view field);
// The axes given a value by the row just drawn, as bits: all of them for what isn't a vector. A value typed that the first
// object has already counts too.
u32 touchedAxes();
// The axis of the vector or rotation that a row of one number edits (a 2D object's rotation is Z), until it's set back to 0.
void setRowAxis(int axis);

// --- Reflection-driven ---

// Decides per field whether to show it (e.g. Collider2D shows `radius` only for circles).
using FieldFilter = bool (*)(const reflect::FieldInfo& field, const void* object);
// Called for each top-level field that changed (multi-selection copies it to the other objects).
using FieldChanged = std::function<void(const reflect::FieldInfo& field)>;

// One row per visible field of `object` (skips Hidden fields, and the `enabled`
// flag the component header shows). Returns true if anything changed.
// Fields for which `marked` returns true get an accent bar (prefab overrides).
using FieldMarked = std::function<bool(const reflect::FieldInfo& field)>;
// Fields for which `live` returns true get an amber outline (edited during Play, mockup 06).
// Draws some fields its own way: whether it changed, or nothing for the usual row.
using FieldRow = std::function<std::optional<bool>(const reflect::FieldInfo& field, void* value, const char* label)>;
// Fields marked Advanced come last, under a closed More (D-323); `extras` draws what a component has beside its fields,
// before it.
bool drawFields(EditorContext& ctx, const reflect::TypeInfo& type, void* object, FieldFilter filter = nullptr,
                const FieldChanged& onChanged = {}, const FieldMarked& marked = {}, const FieldMarked& live = {},
                const FieldRow& row = {}, const std::function<void()>& extras = {});
// Whether every component starts with all its settings shown (Preferences), not only the ones without Advanced.
void showMoreSettings(bool on);
// One field; `value` points at the member. Returns true on change.
bool drawField(EditorContext& ctx, const reflect::FieldInfo& field, const reflect::TypeDesc& type, void* value,
               const char* label);

// The icon glyph for an `Icon = "..."` attribute value (Lucide names); null if unknown.
const char* iconByName(std::string_view name);
// "Texture", "Model", ... from an `Asset = ...` attribute.
assets::AssetType assetTypeByName(std::string_view name);

} // namespace ayana::editor::inspector
