#include "InspectorFields.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/render/Styles.h>
#include <ayana/render/ModelCache.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <format>
#include <limits>
#include <new>
#include <unordered_map>

namespace ayana::editor::inspector {

using reflect::FieldInfo;
using reflect::Kind;
using reflect::TypeDesc;
using reflect::TypeInfo;

void sectionDivider() {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    ImGui::GetWindowDrawList()->AddLine({w->Pos.x, p.y}, {w->Pos.x + w->Size.x, p.y}, colors().borderPanel.u32());
    ImGui::Dummy({0, 6.0f});
}

namespace {

// The rectangle behind what's under an open header: its height is known only at the section's end, so its corners are
// moved down then.
struct SectionBody {
    ImDrawList* list = nullptr;
    int vertex = -1;
} g_body;

void closeBody(float bottom) {
    if (g_body.vertex >= 0 && g_body.list == ImGui::GetWindowDrawList() && g_body.vertex + 4 <= g_body.list->VtxBuffer.Size)
        for (const int corner : {2, 3}) g_body.list->VtxBuffer[g_body.vertex + corner].pos.y = bottom; // PrimRect: the lower two
    g_body.vertex = -1;
}

} // namespace

bool componentHeader(const char* id, bool& open, bool* enabled, const char* glyph, ImU32 iconColor, const char* title,
                     const char* badge, ImU32 badgeColor, const char* trailingIcon,
                     const std::function<void()>& menuItems,
                     const std::function<void()>& onTitle, std::string_view help) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x; // the whole width of the panel
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = m.componentRow;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cy = IM_ROUND(pos.y + h * 0.5f);
    float x = pos.x;
    const bool over = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect({left, pos.y}, {right, pos.y + h});
    dl->AddRectFilled({left, pos.y}, {right, pos.y + h}, (over ? c.sectionHeaderHover : c.sectionHeader).u32());
    dl->AddRectFilled({left, pos.y}, {right, pos.y + 1.0f}, c.sectionLine.u32());

    ImGui::SetCursorScreenPos({x, pos.y});
    if (ImGui::InvisibleButton("##chev", {16.0f, h})) open = !open;
    ui::rowChevron(dl, {x + 5.0f, cy}, open);
    x += 16.0f;
    if (glyph) {
        ui::drawIcon(dl, glyph, {x + m.iconSize * 0.5f, cy}, m.iconSize, iconColor);
        x += m.iconSize + 7.0f;
    }
    if (enabled) {
        ImGui::SetCursorScreenPos({x, IM_ROUND(cy - m.checkboxSize * 0.5f)});
        ui::checkbox("##enabled", *enabled);
        ui::debugRect("header.check");
        x += m.checkboxSize + 7.0f;
    }
    const ImVec2 ts = ui::textSize(fonts().semibold, m.fontUi, title);
    ui::drawText(dl, fonts().semibold, m.fontUi, {x, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), title);
    if (badge) {
        const ImVec2 bs = ui::textSize(fonts().monoMedium, m.fontMono - 1.0f, badge);
        ui::drawText(dl, fonts().monoMedium, m.fontMono - 1.0f, {x + ts.x + 8.0f, IM_ROUND(cy - bs.y * 0.5f)}, badgeColor, badge);
    }
    // Rest of the row toggles too.
    ImGui::SetCursorScreenPos({x, pos.y});
    if (ImGui::InvisibleButton("##title", {ImMax(1.0f, w - (x - pos.x) - m.iconButton - 2.0f - (help.empty() ? 0.0f : h)), h})) open = !open;
    ui::debugRect(std::string("header.") + id);
    if (onTitle) onTitle();
    if (menuItems && over && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) ImGui::OpenPopup("##componentMenu");
    if (!help.empty()) { // what the component is for, in a sentence or two (D-396)
        const ImVec2 at{pos.x + w - ImMin(m.iconButton, h - 2.0f) - h, pos.y};
        ImGui::SetCursorScreenPos(at);
        ImGui::InvisibleButton("##help", {h, h});
        const bool hovered = ImGui::IsItemHovered();
        ui::drawIcon(dl, icons::kCircleHelp, {at.x + h * 0.5f, cy}, m.iconSize - 2.0f, (hovered ? c.textPrimary : c.textMuted).u32());
        ui::debugRect(std::string("help.") + id);
        if (hovered && !ui::anyPopupOpen()) ui::helpTooltip(help);
    }
    if (trailingIcon) {
        const float size = ImMin(m.iconButton, h - 2.0f);
        ImGui::SetCursorScreenPos({pos.x + w - size, pos.y + 1.0f + (h - 1.0f - size) * 0.5f});
        if (ui::iconButton("##more", trailingIcon, size, "More")) ui::openMenu("##componentMenu");
        ui::debugRect("header.more");
        if (ui::beginPopup("##componentMenu")) {
            if (menuItems) menuItems();
            ui::endPopup();
        }
    }
    // The next section starts right under a closed one; what an open one shows is on its own background.
    const float gap = open ? 6.0f : 0.0f;
    ImGui::SetCursorScreenPos({pos.x, pos.y + h + gap - ImGui::GetStyle().ItemSpacing.y});
    ImGui::Dummy({0, 0});
    if (open) {
        g_body = {dl, dl->VtxBuffer.Size};
        dl->AddRectFilled({left, pos.y + h}, {right, pos.y + h + 1.0f}, c.sectionBody.u32());
        if (dl->VtxBuffer.Size != g_body.vertex + 4) g_body.vertex = -1;
    }
    ImGui::PopID();
    return open;
}

void endSection() {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImGuiWindow* w = ImGui::GetCurrentWindow();
    closeBody(p.y);
    ImGui::GetWindowDrawList()->AddRectFilled({w->InnerRect.Min.x, p.y}, {w->InnerRect.Max.x, p.y + 1.0f}, colors().sectionLine.u32());
}

bool partHeader(const char* title, bool& open, bool* enabled, std::string_view note) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::PushID(title);
    const ImVec2 at = ImGui::GetCursorScreenPos(), pos{at.x, at.y + 2.0f}; // a little air under the field before it
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x;
    const float h = m.componentRow - 1.0f, cy = IM_ROUND(pos.y + h * 0.5f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool over = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect({left, pos.y}, {right, pos.y + h});
    dl->AddRectFilled({left, pos.y}, {right, pos.y + h}, (over ? c.sectionHeader : c.sectionPart).u32());
    dl->AddRectFilled({left, pos.y}, {right, pos.y + 1.0f}, c.sectionLine.u32());
    ui::rowChevron(dl, {pos.x + 5.0f, cy}, open);
    float x = pos.x + 16.0f;
    if (enabled) {
        ImGui::SetCursorScreenPos({x, IM_ROUND(cy - m.checkboxSize * 0.5f)});
        ui::checkbox("##enabled", *enabled);
        x += m.checkboxSize + 7.0f;
    }
    const ImVec2 ts = ui::textSize(fonts().semibold, m.fontUi, title);
    ui::drawText(dl, fonts().semibold, m.fontUi, {x, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), title);
    if (!note.empty()) {
        const ImVec2 ns = ui::textSize(fonts().regular, m.fontCaption, note);
        ui::drawText(dl, fonts().regular, m.fontCaption, {IM_ROUND(right - 10.0f - ns.x), IM_ROUND(cy - ns.y * 0.5f)}, c.textMuted.u32(), note);
    }
    ImGui::SetCursorScreenPos({x, pos.y});
    if (ImGui::InvisibleButton("##part", {ImMax(1.0f, ImGui::GetContentRegionAvail().x), h})) open = !open;
    ui::debugRect(std::string("part.") + title);
    ImGui::SetCursorScreenPos(pos);
    if (ImGui::InvisibleButton("##chev", {14.0f, h})) open = !open;
    ImGui::SetCursorScreenPos({pos.x, pos.y + h + (open ? 6.0f : 0.0f) - ImGui::GetStyle().ItemSpacing.y});
    ImGui::Dummy({0, 0});
    ImGui::PopID();
    return open;
}

std::shared_ptr<void> copyOf(const TypeInfo& type, const void* object) {
    void* memory = ::operator new(type.size, std::align_val_t(type.align));
    type.construct(memory);
    type.copy(memory, object);
    return {memory, [destruct = type.destruct, align = type.align](void* p) {
                destruct(p);
                ::operator delete(p, std::align_val_t(align));
            }};
}

void propertyMenu(ImVec2 row, const std::function<void()>& items) {
    if (ImGui::IsMouseHoveringRect(row, {row.x + kLabelWidth - 4.0f, row.y + metrics().inputHeight}) && ImGui::IsWindowHovered() &&
        ImGui::IsMouseReleased(ImGuiMouseButton_Right))
        ImGui::OpenPopup("##property");
    if (!ui::beginPopup("##property")) return;
    items();
    ui::endPopup();
}

namespace {

// Copy, Paste, Reset and the path of one property (D-315). True when it changed.
void resetField(const TypeInfo& type, const FieldInfo& f, void* object) {
    const std::shared_ptr<void> fresh = copyOf(type, object);
    type.destruct(fresh.get());
    type.construct(fresh.get());
    reflect::copyValue(*f.type, f.get(object), f.get(fresh.get()));
}

bool fieldMenu(EditorContext& ctx, const TypeInfo& type, const FieldInfo& f, void* object, ImVec2 row) {
    bool changed = false;
    ImGui::PushID(&f);
    propertyMenu(row, [&] {
        const bool readOnly = f.attributes.flag("ReadOnly");
        if (ui::menuItem("Copy")) ctx.fieldClip = {&type, &f, copyOf(type, object)};
        const EditorContext::ComponentClip& clip = ctx.fieldClip;
        const auto same = [](const TypeDesc& a, const TypeDesc& b) { return a.kind == b.kind && a.type == b.type && a.size == b.size; };
        const bool fits = clip.field && same(*clip.field->type, *f.type) &&
                          (f.type->kind != Kind::Vector || same(*clip.field->type->element, *f.type->element));
        if (ui::menuItem("Paste", nullptr, false, fits && !readOnly)) {
            reflect::copyValue(*f.type, f.get(object), clip.field->get(clip.value.get()));
            changed = true;
        }
        ui::menuSeparator();
        if (ui::menuItem("Reset", nullptr, false, !readOnly)) {
            resetField(type, f, object);
            changed = true;
        }
        ui::menuSeparator();
        if (ui::menuItem("Copy Property Path")) ImGui::SetClipboardText((std::string(type.name) + "." + std::string(f.name)).c_str());
    });
    ImGui::PopID();
    if (changed) ctx.commands->markEdit();
    return changed;
}

} // namespace

namespace {
struct Drawn { // what Others says
    const TypeInfo* type = nullptr;
    const void* first = nullptr;
    std::vector<const void*> others;
};
std::vector<Drawn> g_drawn;
u32 g_mixedAxes = 0;   // of the row being drawn, whose values differ
u32 g_touchedAxes = 0; // and that were given one
int g_axis = 0;        // the vector's axis that a row of one number stands for
bool g_ownValue = false; // the row's value isn't the default: its label is brighter

std::array<float, 4> axesOf(const TypeDesc& t, const void* value) {
    std::array<float, 4> out{};
    if (t.kind == Kind::Quat) {
        const math::vec3 e = math::toEuler(*static_cast<const math::quat*>(value));
        out = {e.x, e.y, e.z, 0.0f};
    } else {
        std::memcpy(out.data(), value, static_cast<usize>(t.kind == Kind::Vec2 ? 2 : t.kind == Kind::Vec3 ? 3 : 4) * sizeof(float));
    }
    return out;
}
bool hasAxes(const FieldInfo& f, const TypeDesc& t) {
    return !f.attributes.flag("Color") && (t.kind == Kind::Vec2 || t.kind == Kind::Vec3 || t.kind == Kind::Vec4 || t.kind == Kind::Quat);
}

// The axes (or all bits) where the objects' values of a field differ; `value` is the first object's.
u32 mixedAxesOf(const FieldInfo& f, const void* value) {
    if (g_drawn.empty() || g_drawn.back().others.empty() || f.get(const_cast<void*>(g_drawn.back().first)) != value) return 0;
    u32 out = 0;
    for (const void* o : g_drawn.back().others) {
        const void* other = f.get(const_cast<void*>(o));
        if (!hasAxes(f, *f.type)) {
            if (!reflect::valuesEqual(*f.type, value, other)) return ~0u;
            continue;
        }
        const auto a = axesOf(*f.type, value), b = axesOf(*f.type, other);
        const float least = f.type->kind == Kind::Quat ? 1e-4f : 0.0f; // angles come back from a quaternion a little off
        for (usize i = 0; i < a.size(); ++i) out |= std::fabs(a[i] - b[i]) > least ? 1u << i : 0u;
    }
    return out;
}

// One number, combo or checkbox of a row.
struct Cell {
    explicit Cell(int axis) : bit(1u << (g_axis + axis)), look((g_mixedAxes & bit) != 0) {}
    bool done(bool changed) const { // whether it was given a value
        changed |= look.chosen();
        if (changed) g_touchedAxes |= bit;
        return changed;
    }
    u32 bit;
    ui::Mixed look;
};
} // namespace

Others::Others(const TypeInfo& type, const void* first, std::vector<const void*> others) { g_drawn.push_back({&type, first, std::move(others)}); }
Others::~Others() { g_drawn.pop_back(); }
bool differs(std::string_view field) {
    if (g_drawn.empty()) return false;
    const FieldInfo* f = g_drawn.back().type->field(field);
    return f && mixedAxesOf(*f, f->get(const_cast<void*>(g_drawn.back().first))) != 0;
}
u32 touchedAxes() { return g_touchedAxes; }

void propertyLabel(const char* label, std::string_view tooltip) {
    const ThemeMetrics& m = metrics();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, label);
    ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi,
                 {pos.x, IM_ROUND(pos.y + (m.inputHeight - ts.y) * 0.5f)}, (g_ownValue ? colors().textPrimary : colors().textSecondary).u32(), label);
    if (!tooltip.empty() && ImGui::IsMouseHoveringRect(pos, {pos.x + kLabelWidth - 4.0f, pos.y + m.inputHeight}))
        ImGui::SetTooltip("%.*s", static_cast<int>(tooltip.size()), tooltip.data());
    ImGui::SetCursorScreenPos({pos.x + kLabelWidth, pos.y});
}

FieldStyle::FieldStyle() {
    const ThemeMetrics& m = metrics();
    ImGui::PushFont(fonts().mono, m.fontMono);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.0f, (m.inputHeight - (m.fontMono)) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m.radiusInput);
    ImGui::PushStyleColor(ImGuiCol_Border, colors().borderControl.u32());
}

FieldStyle::~FieldStyle() {
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
}

bool vectorRow(const char* label, float* v, int count, float speed, const char* fmt, std::string_view tooltip) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::PushID(label);
    propertyLabel(label, tooltip);
    const float avail = ImGui::GetContentRegionAvail().x;
    const float letterW = 16.0f;
    const float gap = 6.0f;
    const float n = static_cast<float>(count);
    const float fieldW = (avail - n * letterW - (n - 1.0f) * gap) / n;
    const char* letters[4] = {"X", "Y", "Z", "W"};
    const ImU32 cols[4] = {c.fieldX.u32(), c.fieldY.u32(), c.fieldZ.u32(), c.textSecondary.u32()};
    bool changed = false;
    for (int i = 0; i < count; ++i) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 ts = ui::textSize(fonts().monoMedium, m.fontMono, letters[i]);
        ui::drawText(ImGui::GetWindowDrawList(), fonts().monoMedium, m.fontMono,
                     {p.x + 2.0f, IM_ROUND(p.y + (m.inputHeight - ts.y) * 0.5f)}, cols[i], letters[i]);
        ImGui::SetCursorScreenPos({p.x + letterW, p.y});
        ImGui::SetNextItemWidth(fieldW);
        FieldStyle fs;
        ImGui::PushID(i);
        const Cell cell(i);
        changed |= cell.done(ui::dragFloat("##v", &v[i], speed, 0.0f, 0.0f, fmt));
        ImGui::PopID();
        if (i < count - 1) ImGui::SameLine(0.0f, gap);
    }
    ImGui::PopID();
    return changed;
}

bool isSliderRange(double lo, double hi, double step) {
    const double range = hi - lo;
    return range > 0.0 && (range <= 20.0 || (range <= 720.0 && (step == 0.0 || step >= 1.0)));
}

bool numberField(float& v, float speed, double lo, double hi, double step, const char* fmt, float width) {
    constexpr float kBox = 58.0f, kGap = 8.0f, kShortest = 48.0f;
    bool changed = false;
    if (isSliderRange(lo, hi, step) && width >= kBox + kGap + kShortest) {
        // Without a step it stops at tenths, hundredths, ...: at least a hundred of them, and values that can be read.
        const double stop = step > 0.0 ? step : std::pow(10.0, std::floor(std::log10((hi - lo) / 100.0)));
        changed = ui::slider("##slide", v, static_cast<float>(lo), static_cast<float>(hi), static_cast<float>(stop), width - kBox - kGap);
        ImGui::SameLine(0.0f, kGap);
        width = kBox;
    }
    ImGui::SetNextItemWidth(width);
    FieldStyle fs;
    return ui::dragFloat("##f", &v, speed, static_cast<float>(lo), static_cast<float>(hi), fmt, lo < hi ? ImGuiSliderFlags_AlwaysClamp : 0) || changed;
}

bool floatRow(const char* label, float& v, float speed, float lo, float hi, const char* fmt, std::string_view tooltip) {
    ImGui::PushID(label);
    propertyLabel(label, tooltip);
    const Cell cell(0);
    const bool changed = cell.done(numberField(v, speed, lo, hi, 0.0, fmt, ImGui::GetContentRegionAvail().x));
    ImGui::PopID();
    return changed;
}

bool colorRow(const char* label, math::vec3& col) {
    ImGui::PushID(label);
    propertyLabel(label);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    FieldStyle fs;
    const bool changed = ImGui::ColorEdit3("##c", &col.x, ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoLabel);
    ui::mixedCover(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::PopID();
    return changed;
}

void readonlyRow(const char* label, const char* glyph, const char* value) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    propertyLabel(label);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, {pos.x + w, pos.y + m.inputHeight}, c.bgInput.u32(), m.radiusInput);
    dl->AddRect(pos, {pos.x + w, pos.y + m.inputHeight}, c.borderControl.u32(), m.radiusInput);
    float x = pos.x + 8.0f;
    if (glyph) {
        ui::drawIcon(dl, glyph, {x + 7.0f, pos.y + m.inputHeight * 0.5f}, m.iconSize, c.iconDefault.u32());
        x += 22.0f;
    }
    const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, value);
    ui::drawText(dl, fonts().regular, m.fontUi, {x, IM_ROUND(pos.y + (m.inputHeight - ts.y) * 0.5f)},
                 c.textPrimary.u32(), value);
    ImGui::Dummy({w, m.inputHeight});
}

bool choiceRow(const char* label, int& value, std::initializer_list<const char*> names, const char* tip) {
    ImGui::PushID(label);
    propertyLabel(label);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    ComboStyle cs;
    const char* current = value >= 0 && value < static_cast<int>(names.size()) ? names.begin()[value] : "?";
    bool changed = false;
    if (ui::beginCombo("##c", current)) {
        int i = 0;
        for (const char* n : names) {
            if (ui::comboItem(n, i == value) && i != value) {
                value = i;
                changed = true;
            }
            ++i;
        }
        ui::endCombo();
    } else if (tip && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tip);
    }
    ImGui::PopID();
    return changed;
}

bool textRow(const char* label, std::string& value, std::string_view tooltip) {
    ImGui::PushID(label);
    propertyLabel(label, tooltip);
    char buf[512];
    std::snprintf(buf, sizeof(buf), "%s", value.c_str());
    ComboStyle cs;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    static std::string typed; // what's in the field being typed in: the value changes at its end
    if (ImGui::InputText("##s", buf, sizeof(buf))) typed = buf;
    if (ImGui::IsItemActivated()) typed = value;
    const bool changed = ImGui::IsItemDeactivatedAfterEdit() && typed != value;
    if (changed) value = typed;
    ImGui::PopID();
    return changed;
}

bool modelPartField(EditorContext& ctx, const std::string& model, std::string& part) {
    if (!ctx.models) return false;
    ImGui::PushID("modelPart");
    propertyLabel("Part", "All of the model, or one part of it by itself");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    const ComboStyle style;
    bool changed = false;
    if (ui::beginCombo("##c", part.empty() ? "All" : part.c_str())) {
        const auto choose = [&](const std::string& name, const char* label) {
            if (!ui::comboItem(label, part == name) || part == name) return;
            part = name;
            changed = true;
        };
        choose({}, "All");
        for (const assets::ModelNode& n : ctx.models->parts(model))
            if (ctx.models->get(model, n.name)) choose(n.name, n.name.c_str()); // one without a mesh shows nothing
        ui::endCombo();
    }
    ImGui::PopID();
    return changed;
}

// A bone of the selected object's Sprite Skin, by its name (D-378).
static bool boneNameCombo(EditorContext& ctx, std::string& name) {
    const scene::SpriteSkin* skin = ctx.scene->exists(ctx.selected) ? ctx.scene->get<scene::SpriteSkin>(ctx.selected) : nullptr;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    const ComboStyle style;
    bool changed = false, known = name.empty();
    if (skin)
        for (const scene::SpriteBone& b : skin->bones) known |= b.name == name;
    if (ui::beginCombo("##bone", name.empty() ? "None" : name.c_str())) {
        if (ui::comboItem("None", name.empty()) && !name.empty()) {
            name.clear();
            changed = true;
        }
        if (skin)
            for (const scene::SpriteBone& b : skin->bones)
                if (ui::comboItem(b.name.c_str(), b.name == name) && b.name != name) {
                    name = b.name;
                    changed = true;
                    break;
                }
        ui::endCombo();
    }
    if (!known) ImGui::TextColored(colors().statusError.vec4(), "The Sprite Skin has no such bone.");
    return changed;
}

// One of the names in the animated model that the selected object shows, or that's above it: its clips or its joints (D-261).
static bool modelNameCombo(EditorContext& ctx, std::string& name, bool clips) {
    const render::CachedModel* model = nullptr;
    for (scene::EntityId e = ctx.selected; ctx.models && ctx.scene->exists(e) && !model; e = ctx.scene->parent(e))
        if (const scene::MeshRenderer* m = ctx.scene->get<scene::MeshRenderer>(e); m && ctx.scene->has<scene::Animator3D>(e)) model = ctx.models->animated(m->model);
    std::vector<std::string> names;
    if (model && clips) names = model->clips;
    if (model && !clips)
        for (const assets::ModelNode& n : model->nodes) names.push_back(n.name);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    const ComboStyle style;
    const char* none = clips ? "First" : "None";
    bool changed = false;
    if (ui::beginCombo("##name", name.empty() ? none : name.c_str())) {
        if (ui::comboItem(none, name.empty()) && !name.empty()) {
            name.clear();
            changed = true;
        }
        for (const std::string& n : names)
            if (ui::comboItem(n.c_str(), n == name) && n != name) {
                name = n;
                changed = true;
            }
        ui::endCombo();
    }
    if (!name.empty() && std::ranges::find(names, name) == names.end())
        ImGui::TextColored(colors().statusError.vec4(), "%s", model ? (clips ? "The model has no such animation." : "The model has no such joint.") : "There's no animated model here.");
    return changed;
}

// A part of the selected Cloth's model, or of the animated character it's under (D-462).
static bool clothPartCombo(EditorContext& ctx, std::string& name) {
    const scene::Cloth* cloth = ctx.scene->exists(ctx.selected) ? ctx.scene->get<scene::Cloth>(ctx.selected) : nullptr;
    std::string model = cloth ? cloth->model : std::string{};
    const bool own = !model.empty();
    for (scene::EntityId e = ctx.selected; ctx.scene->exists(e) && model.empty(); e = ctx.scene->parent(e))
        if (const scene::MeshRenderer* m = ctx.scene->get<scene::MeshRenderer>(e); m && ctx.scene->has<scene::Animator3D>(e)) model = m->model;
    std::vector<std::string> names;
    if (ctx.models && !model.empty())
        for (const assets::ModelNode& n : ctx.models->parts(model))
            if (ctx.models->get(model, n.name)) names.push_back(n.name); // one without a mesh can't hang
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    const ComboStyle style;
    const char* none = own ? "All" : "None";
    bool changed = false;
    if (ui::beginCombo("##part", name.empty() ? none : name.c_str())) {
        if (ui::comboItem(none, name.empty()) && !name.empty()) {
            name.clear();
            changed = true;
        }
        for (const std::string& n : names)
            if (ui::comboItem(n.c_str(), n == name) && n != name) {
                name = n;
                changed = true;
            }
        ui::endCombo();
    }
    if (!name.empty() && std::ranges::find(names, name) == names.end())
        ImGui::TextColored(colors().statusError.vec4(), "%s", model.empty() ? "There's no animated model here." : "The model has no such part.");
    return changed;
}

// Script asset fields are Lua scripts; C# classes are picked by name (D-057).
static bool assetMatches(const assets::AssetInfo& a, assets::AssetType type) {
    if (type == assets::AssetType::Animator && a.type == assets::AssetType::Prefab && a.extension == "json") return true; // Spine's (D-378)
    if (a.type != type) return false;
    return type != assets::AssetType::Script || a.extension == "lua" || a.extension == "luau";
}

bool assetField(EditorContext& ctx, const char* label, std::string& path, assets::AssetType type,
                std::string_view tooltip, std::optional<render::ShaderUse> use) {
    ImGui::PushID(label);
    propertyLabel(label, tooltip);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    bool changed = false;
    {
        ComboStyle cs;
        if (ui::beginCombo("##asset", path.empty() ? "None" : path.c_str(), ImGuiComboFlags_HeightLarge)) {
            if (ui::comboItem("None", path.empty()) && !path.empty()) {
                path.clear();
                changed = true;
            }
            if (ctx.assets)
                for (const assets::AssetInfo* a : ctx.assets->all()) {
                    if (!assetMatches(*a, type)) continue;
                    if (ui::comboItem(a->path.c_str(), a->path == path) && a->path != path) {
                        path = a->path;
                        changed = true;
                    }
                }
            if (type == assets::AssetType::Material || type == assets::AssetType::Shader) // the engine's styles do for both (D-355)
                for (const render::Style& s : render::styles()) {
                    if (use && !(*use == render::ShaderUse::Sprite ? s.sprite : s.mesh)) continue;
                    if (ui::comboItem(std::string(s.path).c_str(), s.path == path) && s.path != path) {
                        path = s.path;
                        changed = true;
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", std::string(s.about).c_str());
                }
            ui::endCombo();
        }
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadAsset)) {
            const std::string dropped(static_cast<const char*>(p->Data), static_cast<usize>(p->DataSize));
            const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(dropped) : nullptr;
            if (a && assetMatches(*a, type) && dropped != path) {
                path = dropped;
                changed = true;
            }
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::PopID();
    if (changed) ctx.commands->markEdit();
    return changed;
}

const char* iconByName(std::string_view name) {
    static constexpr std::pair<std::string_view, const char*> kIcons[] = {
        {"box", icons::kBox},         {"sun", icons::kSun},           {"video", icons::kVideo}, {"lightbulb", icons::kLightbulb}, {"sparkles", icons::kSparkles},
        {"square", icons::kImage},   {"activity", icons::kActivity}, {"shield", icons::kShield},
        {"volume", icons::kVolume},   {"file-code", icons::kFileCode}, {"grid-2x2", icons::kGrid2x2}, {"map", icons::kMap},
        {"move", icons::kMove},       {"rotate-cw", icons::kRotateCw}, {"camera", icons::kCamera},
        {"circle", icons::kCircle},   {"hexagon", icons::kHexagon},   {"layers", icons::kLayers},
        {"sparkles", icons::kSparkles}, {"gamepad", icons::kGamepad}, {"user", icons::kUser}, {"eye", icons::kEye}, {"eye-off", icons::kEyeOff}, {"network", icons::kNetwork},
        {"type", icons::kType},       {"image", icons::kImage},       {"frame", icons::kFrame},
        {"app-window", icons::kAppWindow}, {"pointer-click", icons::kMousePointerClick},
        {"rectangle", icons::kRectangleHorizontal}, {"toggle", icons::kToggleLeft},
        {"sliders", icons::kSlidersHorizontal}, {"text-input", icons::kTextCursorInput},
        {"scroll", icons::kScrollText}, {"columns", icons::kColumns3}, {"rows", icons::kRows2},
        {"gauge", icons::kGauge}, {"film", icons::kFilm}, {"waves", icons::kWaves}, {"play", icons::kPlay},     {"layout", icons::kLayoutTemplate}, {"component", icons::kComponent},
    };
    for (const auto& [n, glyph] : kIcons)
        if (n == name) return glyph;
    return nullptr;
}

assets::AssetType assetTypeByName(std::string_view name) {
    if (name == "Texture") return assets::AssetType::Texture;
    if (name == "Model") return assets::AssetType::Model;
    if (name == "Audio") return assets::AssetType::Audio;
    if (name == "Script") return assets::AssetType::Script;
    if (name == "Scene") return assets::AssetType::Scene;
    if (name == "Prefab") return assets::AssetType::Prefab;
    if (name == "Font") return assets::AssetType::Font;
    if (name == "Ui") return assets::AssetType::Ui;
    if (name == "Animation") return assets::AssetType::Animation;
    if (name == "Animator") return assets::AssetType::Animator;
    if (name == "Material") return assets::AssetType::Material;
    if (name == "Shader") return assets::AssetType::Shader;
    if (name == "Sky") return assets::AssetType::Sky;
    if (name == "NavMesh") return assets::AssetType::NavMesh;
    if (name == "Timeline") return assets::AssetType::Timeline;
    if (name == "Behavior") return assets::AssetType::Behavior;
    if (name == "Terrain") return assets::AssetType::Terrain;
    return assets::AssetType::Unknown;
}

// --- Reflection-driven -----------------------------------------------------------------------

namespace {

float fieldSpeed(const FieldInfo& f, float fallback) {
    if (const auto step = f.attributes.number("Step")) return static_cast<float>(*step);
    const auto lo = f.attributes.number("Min"), hi = f.attributes.number("Max");
    if (lo && hi) return static_cast<float>(std::max(0.001, (*hi - *lo) / 200.0));
    return fallback;
}

bool intField(const FieldInfo& f, const TypeDesc& t, void* value) {
    i64 v = reflect::readInt(t, value);
    // The member type's range, narrowed by Min / Max.
    i64 lo = t.isSigned ? -(i64{1} << (t.size * 8 - 1)) : 0;
    i64 hi = t.size >= 8 ? std::numeric_limits<i64>::max()
                         : (t.isSigned ? (i64{1} << (t.size * 8 - 1)) - 1 : (i64{1} << (t.size * 8)) - 1);
    if (const auto m = f.attributes.number("Min")) lo = std::max(lo, static_cast<i64>(*m));
    if (const auto m = f.attributes.number("Max")) hi = std::min(hi, static_cast<i64>(*m));
    // Edited through a float so it looks and drags like the other number fields (left-aligned).
    float fv = static_cast<float>(v);
    if (!numberField(fv, fieldSpeed(f, 0.1f), static_cast<double>(lo), static_cast<double>(hi), 1.0, "%.0f", ImGui::GetContentRegionAvail().x))
        return false;
    v = std::clamp(static_cast<i64>(std::llround(fv)), lo, hi);
    reflect::writeInt(t, value, v);
    return true;
}

bool stringField(EditorContext& ctx, const FieldInfo& f, std::string& s, const char* label) {
    const std::string_view tooltip = f.attributes.text("Tooltip");
    if (f.attributes.has("Asset")) {
        ImGui::PopID(); // assetField pushes the label itself
        const bool changed = assetField(ctx, label, s, assetTypeByName(f.attributes.text("Asset")), tooltip,
                                        f.attributes.flag("SpriteStyles") ? std::optional(render::ShaderUse::Sprite) : std::nullopt);
        ImGui::PushID(label);
        return changed;
    }
    const ThemeMetrics& m = metrics();
    propertyLabel(label, tooltip);
    if (f.attributes.flag("SortingLayer")) return sortingLayerCombo(ctx, s);
    if (f.attributes.flag("CollisionLayer")) return collisionLayerCombo(ctx, s);
    if (f.attributes.flag("ModelClip") || f.attributes.flag("ModelJoint")) return modelNameCombo(ctx, s, f.attributes.flag("ModelClip"));
    if (f.attributes.flag("SpriteBone")) return boneNameCombo(ctx, s);
    if (f.attributes.flag("ClothPart")) return clothPartCombo(ctx, s);
    if (f.attributes.flag("PhysicsMaterial")) { // a project physics material by name (D-187)
        const ThemeColors& c = colors();
        static constexpr const char* kNone = "(none: these values)";
        bool known = s.empty();
        if (ctx.project)
            for (const assets::PhysicsMaterialSetting& mat : ctx.project->physicsMaterials) known |= mat.name == s;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ComboStyle cs;
        bool picked = false;
        if (ui::beginCombo("##mat", s.empty() ? kNone : s.c_str())) {
            if (ui::comboItem(kNone, s.empty()) && !s.empty()) {
                s.clear();
                picked = true;
            }
            if (ctx.project)
                for (const assets::PhysicsMaterialSetting& mat : ctx.project->physicsMaterials)
                    if (ui::comboItem(mat.name.c_str(), mat.name == s) && mat.name != s) {
                        s = mat.name;
                        picked = true;
                    }
            ui::menuSeparator();
            if (ui::comboItem("Edit Materials...") && ctx.openProjectSettings) ctx.openProjectSettings(ProjectPage::Materials);
            ui::endCombo();
        }
        if (!known) ImGui::TextColored(c.statusError.vec4(), "No physics material '%s' (Project Settings > Physics)", s.c_str());
        return picked;
    }
    char buf[4096]; // game UI text can be a paragraph
    std::snprintf(buf, sizeof(buf), "%s", s.c_str());
    ComboStyle cs;
    bool changed = false;
    if (f.attributes.flag("Multiline")) {
        changed = ImGui::InputTextMultiline("##s", buf, sizeof(buf), {ImGui::GetContentRegionAvail().x, m.inputHeight * 3.0f});
    } else {
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        changed = ImGui::InputText("##s", buf, sizeof(buf));
    }
    ui::mixedCover();
    if (changed) s = buf;
    return changed;
}

bool enumField(const TypeDesc& t, void* value) {
    const reflect::EnumInfo* info = reflect::registry().findEnum(t.type);
    const i64 current = reflect::readInt(t, value);
    const std::string_view name = info ? info->nameOf(current) : std::string_view{};
    const std::string shown = name.empty() ? std::to_string(current) : std::string(name);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    ComboStyle cs;
    bool changed = false;
    if (ui::beginCombo("##e", shown.c_str())) {
        if (info)
            for (const auto& [n, v] : info->values) {
                const std::string item(n);
                if (ui::comboItem(item.c_str(), v == current) && v != current) {
                    reflect::writeInt(t, value, v);
                    changed = true;
                }
            }
        ui::endCombo();
    }
    return changed;
}

bool entityField(EditorContext& ctx, scene::EntityId& e) {
    scene::Scene& s = *ctx.scene;
    const std::string shown = s.exists(e) ? s.name(e) : std::string("None");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    bool changed = false;
    {
        ComboStyle cs;
        if (ui::beginCombo("##ent", shown.c_str(), ImGuiComboFlags_HeightLarge)) {
            if (ui::comboItem("None", !s.exists(e)) && s.exists(e)) {
                e = scene::kNoEntity;
                changed = true;
            }
            for (const scene::EntityId id : s.all()) {
                ImGui::PushID(static_cast<int>(id.index));
                if (ui::comboItem(s.name(id).c_str(), id == e) && id != e) {
                    e = id;
                    changed = true;
                }
                ImGui::PopID();
            }
            ui::endCombo();
        }
    }
    if (ImGui::BeginDragDropTarget()) { // an object dragged from the Hierarchy
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadEntity)) {
            scene::EntityId dropped;
            std::memcpy(&dropped, p->Data, sizeof(dropped));
            if (s.exists(dropped) && dropped != e) {
                e = dropped;
                changed = true;
            }
        }
        ImGui::EndDragDropTarget();
    }
    return changed;
}

bool vectorField(EditorContext& ctx, const FieldInfo& f, const TypeDesc& t, void* vec, const char* label) {
    const ThemeMetrics& m = metrics();
    const usize n = t.vector.size(vec);
    const std::string title = std::string(label) + " (" + std::to_string(n) + ")";
    propertyLabel(title.c_str(), f.attributes.text("Tooltip"));
    bool changed = false;
    if (ui::secondaryButton("##add", icons::kPlus, "Add", {0.0f, m.inputHeight})) {
        t.vector.resize(vec, n + 1);
        changed = true;
    }
    usize removeAt = n;
    ImGui::Indent(12.0f);
    for (usize i = 0; i < t.vector.size(vec); ++i) {
        ImGui::PushID(static_cast<int>(i));
        const std::string itemLabel = "[" + std::to_string(i) + "]";
        changed |= drawField(ctx, f, *t.element, t.vector.at(vec, i), itemLabel.c_str());
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##rm", icons::kX, m.inputHeight, "Remove", false, true)) removeAt = i;
        ImGui::PopID();
    }
    ImGui::Unindent(12.0f);
    if (removeAt < t.vector.size(vec)) {
        // Shift the later elements down through the type's copy, then shrink.
        const usize count = t.vector.size(vec);
        if (t.element->kind == Kind::Struct) {
            if (const TypeInfo* st = reflect::registry().find(t.element->type))
                for (usize i = removeAt; i + 1 < count; ++i) st->copy(t.vector.at(vec, i), t.vector.at(vec, i + 1));
        } else {
            // Scalars: copy byte-wise through a temporary vector of the same type isn't possible
            // generically, so swap values via the element kind.
            for (usize i = removeAt; i + 1 < count; ++i) {
                void* a = t.vector.at(vec, i);
                void* b = t.vector.at(vec, i + 1);
                switch (t.element->kind) {
                case Kind::String: *static_cast<std::string*>(a) = *static_cast<std::string*>(b); break;
                case Kind::Int:
                case Kind::Enum:
                case Kind::Bool: reflect::writeInt(*t.element, a, reflect::readInt(*t.element, b)); break;
                case Kind::Float: reflect::writeFloat(*t.element, a, reflect::readFloat(*t.element, b)); break;
                case Kind::Vec2: *static_cast<math::vec2*>(a) = *static_cast<math::vec2*>(b); break;
                case Kind::Vec3: *static_cast<math::vec3*>(a) = *static_cast<math::vec3*>(b); break;
                case Kind::Vec4: *static_cast<math::vec4*>(a) = *static_cast<math::vec4*>(b); break;
                case Kind::Quat: *static_cast<math::quat*>(a) = *static_cast<math::quat*>(b); break;
                case Kind::Guid: *static_cast<Guid*>(a) = *static_cast<Guid*>(b); break;
                case Kind::Entity: *static_cast<scene::EntityId*>(a) = *static_cast<scene::EntityId*>(b); break;
                case Kind::Struct:
                case Kind::Vector: break; // nested vectors aren't supported here
                }
            }
        }
        t.vector.resize(vec, count - 1);
        changed = true;
    }
    return changed;
}

} // namespace

bool sortingLayerCombo(EditorContext& ctx, std::string& s) {
    static constexpr const char* kDefault = "Default";
    const ThemeColors& c = colors();
    const std::string shown = s.empty() ? kDefault : s;
    bool known = shown == kDefault, picked = false;
    if (ctx.project)
        for (const assets::SortingLayer& l : ctx.project->sortingLayers) known |= l.name == shown;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    {
        ComboStyle cs;
        if (ui::beginCombo("##sortingLayer", shown.c_str())) {
            if (ctx.project)
                for (const assets::SortingLayer& l : ctx.project->sortingLayers)
                    if (ui::comboItem(l.name.c_str(), l.name == shown) && l.name != shown) {
                        s = l.name == kDefault ? std::string() : l.name; // a name only where it says something
                        picked = true;
                    }
            ui::menuSeparator();
            if (ui::comboItem("Edit Layers...") && ctx.openProjectSettings) ctx.openProjectSettings(ProjectPage::SortingLayers);
            ui::endCombo();
        }
    }
    if (!known) ImGui::TextColored(c.statusError.vec4(), "No sorting layer '%s' (Project Settings)", s.c_str());
    return picked;
}

bool collisionLayerCombo(EditorContext& ctx, std::string& s) {
    bool known = s.empty(), picked = false;
    if (ctx.project)
        for (const std::string& n : ctx.project->layerNames) known |= n == s;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    {
        ComboStyle cs;
        if (ui::beginCombo("##collisionLayer", s.empty() ? "The object's own" : s.c_str())) {
            if (ui::comboItem("The object's own", s.empty()) && !s.empty()) {
                s.clear();
                picked = true;
            }
            if (ctx.project)
                for (const std::string& n : ctx.project->layerNames)
                    if (!n.empty() && ui::comboItem(n.c_str(), n == s) && n != s) {
                        s = n;
                        picked = true;
                    }
            ui::menuSeparator();
            if (ui::comboItem("Edit Layers...") && ctx.openProjectSettings) ctx.openProjectSettings(ProjectPage::CollisionLayers);
            ui::endCombo();
        }
    }
    if (!known) ImGui::TextColored(colors().statusError.vec4(), "No collision layer '%s' (Project Settings)", s.c_str());
    return picked;
}

bool drawField(EditorContext& ctx, const FieldInfo& f, const TypeDesc& t, void* value, const char* label) {
    const std::string_view tooltip = f.attributes.text("Tooltip");
    const bool readOnly = f.attributes.flag("ReadOnly");
    if (readOnly) ImGui::BeginDisabled();
    ImGui::PushID(label);
    bool changed = false;
    g_mixedAxes = mixedAxesOf(f, value);
    g_touchedAxes = 0;
    const bool parts = t.kind == Kind::Struct || t.kind == Kind::Vector;
    if (parts && g_mixedAxes) { // its rows are the first object's
        ImGui::PushID("differs");
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const char* note = "differs between them";
        const float w = ui::textSize(fonts().regular, metrics().fontCaption, note).x;
        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, metrics().fontCaption, {at.x + ImGui::GetContentRegionAvail().x - w, at.y + 6.0f}, colors().textMuted.u32(), note);
        ImGui::PopID();
        g_mixedAxes = 0;
    }
    const bool axes = hasAxes(f, t);
    const ui::Mixed whole(!axes && g_mixedAxes != 0);
    switch (t.kind) {
    case Kind::Bool:
        propertyLabel(label, tooltip);
        changed = ui::checkboxField("##b", *static_cast<bool*>(value));
        ui::debugRect("check." + std::string(f.name));
        if (changed) ctx.commands->markEdit(); // ui::checkbox isn't an ImGui value widget: say it edited
        break;
    case Kind::Int:
        propertyLabel(label, tooltip);
        changed = intField(f, t, value);
        break;
    case Kind::Float: {
        const auto lo = f.attributes.number("Min"), hi = f.attributes.number("Max");
        float v = static_cast<float>(reflect::readFloat(t, value));
        const float speed = fieldSpeed(f, 0.01f);
        const char* fmt = speed >= 0.5f ? "%.1f" : speed >= 0.05f ? "%.2f" : speed >= 0.001f ? "%.3f" : "%.4f";
        propertyLabel(label, tooltip);
        if (numberField(v, speed, lo.value_or(-FLT_MAX), hi.value_or(FLT_MAX), f.attributes.number("Step").value_or(0.0), fmt, ImGui::GetContentRegionAvail().x)) {
            reflect::writeFloat(t, value, v);
            changed = true;
        }
        break;
    }
    case Kind::String: changed = stringField(ctx, f, *static_cast<std::string*>(value), label); break;
    case Kind::Vec2: changed = vectorRow(label, &static_cast<math::vec2*>(value)->x, 2, fieldSpeed(f, 0.01f), "%.2f", tooltip); break;
    case Kind::Vec3:
        if (f.attributes.flag("Color")) changed = colorRow(label, *static_cast<math::vec3*>(value));
        else changed = vectorRow(label, &static_cast<math::vec3*>(value)->x, 3, fieldSpeed(f, 0.01f), "%.2f", tooltip);
        break;
    case Kind::Vec4:
        if (f.attributes.flag("Color")) {
            propertyLabel(label, tooltip);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            FieldStyle fs;
            changed = ImGui::ColorEdit4("##c", &static_cast<math::vec4*>(value)->x,
                                        ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoLabel |
                                            ImGuiColorEditFlags_AlphaBar);
            ui::mixedCover(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
        } else {
            changed = vectorRow(label, &static_cast<math::vec4*>(value)->x, 4, fieldSpeed(f, 0.01f), "%.2f", tooltip);
        }
        break;
    case Kind::Quat: { // edited as Euler angles in degrees
        math::quat& q = *static_cast<math::quat*>(value);
        const math::vec3 e = math::toEuler(q);
        math::vec3 deg{math::degrees(e.x), math::degrees(e.y), math::degrees(e.z)};
        if (vectorRow(label, &deg.x, 3, 0.5f, "%.1f", tooltip)) {
            q = math::quat::fromEuler({math::radians(deg.x), math::radians(deg.y), math::radians(deg.z)});
            changed = true;
        }
        break;
    }
    case Kind::Guid: {
        const std::string text = static_cast<const Guid*>(value)->toString();
        readonlyRow(label, nullptr, text.c_str());
        break;
    }
    case Kind::Entity:
        propertyLabel(label, tooltip);
        changed = entityField(ctx, *static_cast<scene::EntityId*>(value));
        break;
    case Kind::Enum:
        propertyLabel(label, tooltip);
        changed = enumField(t, value);
        break;
    case Kind::Struct: {
        const TypeInfo* st = reflect::registry().find(t.type);
        propertyLabel(label, tooltip);
        ImGui::NewLine();
        if (st) {
            ImGui::Indent(12.0f);
            changed = drawFields(ctx, *st, value);
            ImGui::Unindent(12.0f);
        }
        break;
    }
    case Kind::Vector: changed = vectorField(ctx, f, t, value, label); break;
    }
    if (!axes) {
        changed |= whole.chosen();
        if (changed) g_touchedAxes = ~0u;
    }
    g_mixedAxes = 0; // rows that aren't drawn from here have nothing to compare
    ImGui::PopID();
    if (readOnly) ImGui::EndDisabled();
    if (changed) ctx.commands->markEdit();
    return changed;
}

namespace {
std::unordered_map<reflect::TypeId, bool> g_more; // which components show all their settings
bool g_moreAtFirst = false;
} // namespace

// At the end of the label while the mouse is on the row. True when it's clicked.
static bool resetButton(const std::string& name, ImVec2 row, float width) {
    const ThemeMetrics& m = metrics();
    const ImVec2 a{row.x + kLabelWidth - 24.0f, row.y}, b{a.x + 20.0f, row.y + m.inputHeight};
    ui::debugRect(name, a, b);
    if ((GImGui->CurrentItemFlags & ImGuiItemFlags_Disabled) || !ImGui::IsWindowHovered() || ImGui::IsAnyItemActive() ||
        !ImGui::IsMouseHoveringRect(row, {row.x + width, b.y}))
        return false;
    const bool over = ImGui::IsMouseHoveringRect(a, b);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, (over ? colors().bgHover : colors().bgPanel).u32(), m.radiusSmall); // over a long label
    ui::drawIcon(dl, icons::kRotateCw, {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}, 12.0f, (over ? colors().textPrimary : colors().textSecondary).u32());
    if (over) ImGui::SetTooltip("Reset to the default");
    return over && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

void setRowAxis(int axis) { g_axis = axis; }

void showMoreSettings(bool on) {
    if (on == g_moreAtFirst) return;
    g_moreAtFirst = on;
    g_more.clear();
}

bool drawFields(EditorContext& ctx, const TypeInfo& type, void* object, FieldFilter filter, const FieldChanged& onChanged,
                const FieldMarked& marked, const FieldMarked& live, const FieldRow& row, const std::function<void()>& extras) {
    bool changed = false;
    const auto shown = [&](const FieldInfo& f) {
        if (f.attributes.flag("Hidden")) return false;
        if (f.name == "enabled" && f.type->kind == Kind::Bool && type.isComponent()) return false; // in the header
        return !filter || filter(f, object);
    };
    // A material's settings are in its Mesh Renderer, but have the menu and the reset as a component's.
    const bool resets = type.isComponent() || type.id == reflect::typeId<render::Material>();
    std::shared_ptr<void> fresh; // a new one, for the defaults
    if (resets) {
        fresh = copyOf(type, object);
        type.destruct(fresh.get());
        type.construct(fresh.get());
    }
    const auto draw = [&](const FieldInfo& f) {
        const std::string label(f.displayName);
        // A value that isn't the default has a brighter label, and a button that puts it back while the mouse is on the row (D-392).
        const bool own = resets && !f.attributes.flag("ReadOnly") && (!reflect::valuesEqual(*f.type, f.get(object), f.get(fresh.get())) || mixedAxesOf(f, f.get(object)));
        if (marked && marked(f)) { // an accent bar left of the label
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddRectFilled({p.x - 6.0f, p.y + 4.0f}, {p.x - 4.0f, p.y + metrics().inputHeight - 4.0f},
                                                      colors().accent.u32(), 1.0f);
        }
        const ImVec2 rowStart = ImGui::GetCursorScreenPos();
        const float rowW = ImGui::GetContentRegionAvail().x;
        g_ownValue = own;
        g_mixedAxes = row ? mixedAxesOf(f, f.get(object)) : 0;
        g_touchedAxes = 0;
        const std::optional<bool> special = row ? row(f, f.get(object), label.c_str()) : std::nullopt;
        g_mixedAxes = 0;
        if (special && *special) ctx.commands->markEdit();
        ui::debugRect(std::format("field.{}.{}", type.name, f.name), rowStart, {rowStart.x + kLabelWidth, rowStart.y + metrics().inputHeight});
        bool edited = special ? *special : drawField(ctx, f, *f.type, f.get(object), label.c_str());
        g_ownValue = false;
        const ImVec2 fieldMax = ImGui::GetItemRectMax();
        bool whole = resets && fieldMenu(ctx, type, f, object, rowStart);
        if (own && !edited && resetButton(std::format("reset.{}.{}", type.name, f.name), rowStart, rowW)) {
            resetField(type, f, object);
            ctx.commands->markEdit("Reset " + label);
            whole = true;
        }
        if (whole) g_touchedAxes = ~0u; // of every selected object, also where the first one has the value already
        if (whole || edited) {
            changed = true;
            if (onChanged) onChanged(f);
        }
        if (live && live(f)) { // around the value, not the label
            const float bottom = std::max(fieldMax.y, rowStart.y + metrics().inputHeight);
            ImGui::GetWindowDrawList()->AddRect({rowStart.x + kLabelWidth - 3.0f, rowStart.y - 2.0f},
                                                {rowStart.x + rowW + 1.0f, bottom + 2.0f}, colors().playTint.u32(),
                                                metrics().radiusInput, 1.5f);
        }
    };
    // The settings used most come first, together; the others are under More, in their parts (D-323).
    int more = 0, set = 0; // the others, and how many of them aren't at their defaults
    if (std::ranges::any_of(type.fields, [](const FieldInfo& f) { return f.attributes.flag("Advanced"); })) {
        if (!fresh) {
            fresh = copyOf(type, object);
            type.destruct(fresh.get());
            type.construct(fresh.get());
        }
        for (const FieldInfo& f : type.fields)
            if (f.attributes.flag("Advanced") && shown(f)) {
                ++more;
                set += !reflect::valuesEqual(*f.type, f.get(object), f.get(fresh.get()));
            }
        for (const FieldInfo& f : type.fields)
            if (!f.attributes.flag("Advanced") && shown(f)) draw(f);
        if (extras) extras();
        if (more == 0) return changed;
        bool& open = g_more.try_emplace(type.id, g_moreAtFirst).first->second;
        partHeader("More", open, nullptr, !open && set > 0 ? std::format("{} changed", set) : std::string());
        if (!open) return changed;
    }
    std::string_view part, shownPart; // the fields from one with a Category on, until the next (D-317)
    bool* partOpen = nullptr;
    for (const FieldInfo& f : type.fields) {
        if (const std::string_view category = f.attributes.text("Category"); !category.empty()) part = category;
        if ((more > 0 && !f.attributes.flag("Advanced")) || !shown(f)) continue;
        if (part != shownPart) {
            const std::string title(part);
            partOpen = ImGui::GetStateStorage()->GetBoolRef(ImGui::GetID(title.c_str()), true);
            partHeader(title.c_str(), *partOpen);
            shownPart = part;
        }
        if (!partOpen || *partOpen) draw(f);
    }
    if (more == 0 && extras) extras();
    return changed;
}

} // namespace ayana::editor::inspector
