// The Inspector's game UI parts (polish 3.14). See InspectorUi.h.

#include "InspectorUi.h"

#include "InspectorFields.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/ScriptMethods.h"
#include "../app/Widgets.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/render/Font.h>
#include <ayana/render/TextureCache.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Scene.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cmath>
#include <format>
#include <span>
#include <unordered_map>

namespace ayana::editor::inspector {

using math::vec2;
using math::vec4;

namespace {

// A preset's picture: the parent as a frame, the anchors as a dot, a bar or a filled frame.
void anchorGlyph(ImDrawList* dl, ImVec2 a, ImVec2 b, vec2 mn, vec2 mx, ImU32 frame, ImU32 mark) {
    dl->AddRect(a, b, frame, 2.0f);
    const float w = b.x - a.x, h = b.y - a.y;
    const ImVec2 p0{a.x + w * mn.x, a.y + h * mn.y}, p1{a.x + w * mx.x, a.y + h * mx.y};
    const bool sx = mx.x - mn.x > 1e-4f, sy = mx.y - mn.y > 1e-4f;
    if (sx && sy) dl->AddRectFilled({a.x + 2, a.y + 2}, {b.x - 2, b.y - 2}, mark, 1.0f);
    else if (sx) dl->AddRectFilled({a.x + 2, std::clamp(p0.y - 1.5f, a.y + 2, b.y - 5)}, {b.x - 2, std::clamp(p0.y + 1.5f, a.y + 5, b.y - 2)}, mark);
    else if (sy) dl->AddRectFilled({std::clamp(p0.x - 1.5f, a.x + 2, b.x - 5), a.y + 2}, {std::clamp(p0.x + 1.5f, a.x + 5, b.x - 2), b.y - 2}, mark);
    else {
        const ImVec2 c{std::clamp(p1.x, a.x + 3.5f, b.x - 3.5f), std::clamp(p1.y, a.y + 3.5f, b.y - 3.5f)};
        dl->AddRectFilled({c.x - 2.5f, c.y - 2.5f}, {c.x + 2.5f, c.y + 2.5f}, mark);
    }
}

// The 4x4 grid (mockup 11): rows top, middle, bottom then stretched vertically; columns left, center, right then
// stretched horizontally. Indexes into scene::anchorPresets().
int presetAt(int row, int col) {
    if (row < 3 && col < 3) return row * 3 + col;
    if (row < 3) return 9 + row;  // Stretch Top / Middle / Bottom
    if (col < 3) return 12 + col; // Stretch Left / Center / Right
    return 15;                    // Stretch All
}

} // namespace

void applyAnchorPreset(EditorContext& ctx, const scene::AnchorPreset& p, const std::vector<scene::EntityId>& targets, bool move,
                       bool pivot) {
    scene::Scene& s = *ctx.scene;
    for (const scene::EntityId o : targets)
        if (scene::UiRect* r = s.get<scene::UiRect>(o)) {
            scene::setAnchors(*r, scene::parentRect(s, o), p.min, p.max, pivot ? p.pivot : r->pivot);
            if (move)
                for (int axis = 0; axis < 2; ++axis) {
                    if (p.max[axis] - p.min[axis] > 1e-4f) { // stretched: filling the parent that way
                        r->position[axis] = 0.0f;
                        r->size[axis] = 0.0f;
                    } else { // against the anchor as the preset's pivot would put it, whatever its own pivot
                        r->position[axis] = (r->pivot[axis] - p.pivot[axis]) * r->size[axis];
                    }
                }
        }
    ctx.commands->markEdit(std::string("Anchor ") + p.name);
}

void uiAnchorRow(EditorContext& ctx, scene::UiRect& rect, const std::vector<scene::EntityId>& targets) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const std::span<const scene::AnchorPreset> presets = scene::anchorPresets();
    const scene::AnchorPreset* now = scene::matchingPreset(rect);
    propertyLabel("Anchor", "Where the element is pinned in its parent; the last row and column stretch with it");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = m.inputHeight;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##anchorIcon", {h, h}) || g_openAnchorPresets) ImGui::OpenPopup("##anchorPresets");
    g_openAnchorPresets = false;
    const bool hovered = ImGui::IsItemHovered();
    dl->AddRectFilled(p, {p.x + h, p.y + h}, hovered ? c.bgHover.u32() : c.bgInput.u32(), m.radiusInput);
    dl->AddRect(p, {p.x + h, p.y + h}, c.borderControl.u32(), m.radiusInput);
    anchorGlyph(dl, {p.x + 4, p.y + 4}, {p.x + h - 4, p.y + h - 4}, rect.anchorMin, rect.anchorMax, c.textMuted.u32(),
                c.textPrimary.u32());
    if (hovered && !ui::anyPopupOpen()) ImGui::SetTooltip("Anchor presets");
    ImGui::SameLine(0.0f, 6.0f);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ui::beginCombo("##anchor", now ? now->name : "Custom")) {
        for (const scene::AnchorPreset& pr : presets)
            if (ui::comboItem(pr.name, &pr == now) && &pr != now) applyAnchorPreset(ctx, pr, targets, false, true);
        ui::endCombo();
    }
    // The popover.
    ImGui::SetNextWindowPos({p.x - 220.0f, p.y + h + 4.0f}, ImGuiCond_Appearing);
    if (ui::beginPopup("##anchorPresets")) {
        ImGui::PushFont(fonts().semibold, m.fontUi);
        ImGui::TextUnformatted("Anchor preset");
        ImGui::PopFont();
        ImGui::Dummy({0, 4.0f});
        const float cell = 40.0f, gap = 6.0f;
        const ImVec2 o = ImGui::GetCursorScreenPos();
        ImDrawList* pdl = ImGui::GetWindowDrawList();
        const ImGuiIO& io = ImGui::GetIO();
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col) {
                const scene::AnchorPreset& pr = presets[static_cast<usize>(presetAt(row, col))];
                const ImVec2 a{o.x + static_cast<float>(col) * (cell + gap), o.y + static_cast<float>(row) * (cell + gap)};
                ImGui::SetCursorScreenPos(a);
                ImGui::PushID(row * 4 + col);
                const bool click = ImGui::InvisibleButton("##cell", {cell, cell});
                const bool hov = ImGui::IsItemHovered();
                if (hov) ImGui::SetTooltip("%s", pr.name);
                ImGui::PopID();
                const bool on = &pr == now;
                pdl->AddRectFilled(a, {a.x + cell, a.y + cell}, on ? c.bgSelected.u32() : hov ? c.bgHover.u32() : c.bgInput.u32(),
                                   m.radiusInput);
                pdl->AddRect(a, {a.x + cell, a.y + cell}, on ? c.accent.u32() : c.borderControl.u32(), m.radiusInput,
                             on ? 1.5f : 1.0f);
                anchorGlyph(pdl, {a.x + 9, a.y + 9}, {a.x + cell - 9, a.y + cell - 9}, pr.min, pr.max, c.textFaint.u32(),
                            on ? c.accentText.u32() : c.textPrimary.u32());
                if (click) {
                    applyAnchorPreset(ctx, pr, targets, io.KeyAlt, io.KeyShift);
                    ImGui::CloseCurrentPopup();
                }
            }
        ImGui::SetCursorScreenPos({o.x, o.y + 4.0f * (cell + gap)});
        ui::text("Last row and column stretch.", fonts().regular, m.fontCaption, c.textMuted.u32());
        ui::text("Alt: also move there", fonts().regular, m.fontCaption, c.textMuted.u32());
        ui::text("Shift: also set the pivot", fonts().regular, m.fontCaption, c.textMuted.u32());
        ui::endPopup();
    }
}

bool uiRectFieldVisible(const reflect::FieldInfo& f, const void* object) {
    const auto& r = *static_cast<const scene::UiRect*>(object);
    if (f.name == "anchorMin" || f.name == "anchorMax") return scene::matchingPreset(r) == nullptr;
    return true;
}

bool uiImageFieldVisible(const reflect::FieldInfo& f, const void* object) {
    const auto& i = *static_cast<const scene::UiImage*>(object);
    if (f.name == "border") return false; // the Borders preview and its editor show it
    if (f.name == "pixelScale") return i.mode == scene::UiImageMode::Sliced || i.mode == scene::UiImageMode::Tiled;
    if (f.name == "fill" || f.name == "fillDirection") return i.mode == scene::UiImageMode::Filled;
    return true;
}

void uiImageBorders(EditorContext& ctx, scene::UiImage& image, const std::vector<scene::EntityId>& targets) {
    if (image.mode != scene::UiImageMode::Sliced) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const render::CachedTexture* tex = ctx.textures && !image.texture.empty() ? ctx.textures->get(image.texture) : nullptr;
    if (tex && tex->failed) tex = nullptr;
    propertyLabel("Borders", "The edges that keep their size; the middle stretches");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float pw = 120.0f, ph = 64.0f;
    ImGui::Dummy({pw, ph});
    // The image, stretched to the preview, with the borders as dashed lines at their image-pixel places.
    dl->AddRectFilled(p, {p.x + pw, p.y + ph}, c.bgInput.u32(), m.radiusInput);
    if (tex)
        if (const ImTextureID t = ui::texture(tex->preview ? tex->preview : tex->texture))
            dl->AddImage(t, {p.x + 4, p.y + 4}, {p.x + pw - 4, p.y + ph - 4});
    dl->AddRect(p, {p.x + pw, p.y + ph}, c.borderControl.u32(), m.radiusInput);
    const float iw = tex ? static_cast<float>(tex->width) : 1.0f, ih = tex ? static_cast<float>(tex->height) : 1.0f;
    const float sx = (pw - 8.0f) / std::max(1.0f, iw), sy = (ph - 8.0f) / std::max(1.0f, ih);
    const ImU32 line = c.accentText.u32();
    const auto dashedV = [&](float x) {
        for (float y = p.y + 4; y < p.y + ph - 4; y += 6.0f) dl->AddLine({x, y}, {x, std::min(y + 3.0f, p.y + ph - 4)}, line);
    };
    const auto dashedH = [&](float y) {
        for (float x = p.x + 4; x < p.x + pw - 4; x += 6.0f) dl->AddLine({x, y}, {std::min(x + 3.0f, p.x + pw - 4), y}, line);
    };
    dashedV(p.x + 4 + image.border.x * sx);
    dashedV(p.x + pw - 4 - image.border.z * sx);
    dashedH(p.y + 4 + image.border.y * sy);
    dashedH(p.y + ph - 4 - image.border.w * sy);
    ImGui::SameLine(0.0f, 8.0f);
    if (ui::secondaryButton("##editBorders", nullptr, "Edit...", {0.0f, m.inputHeight}) || g_openBorderEditor)
        ImGui::OpenPopup("##borderEditor");
    g_openBorderEditor = false;

    // The editor: the image large, its four borders dragged, or typed.
    ImGui::SetNextWindowSize({440.0f, 0.0f}, ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("##borderEditor", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
        const std::string title = std::format("9-slice borders \xc2\xb7 {}", image.texture.empty() ? "no image" : image.texture);
        ImGui::PushFont(fonts().semibold, m.fontTitle);
        ImGui::TextUnformatted(title.c_str());
        ImGui::PopFont();
        ImGui::Dummy({0, 4.0f});
        const float box = 400.0f;
        const float scale = std::min(box / iw, box / ih);
        const ImVec2 size{iw * scale, ih * scale};
        const ImVec2 o = ImGui::GetCursorScreenPos();
        ImDrawList* edl = ImGui::GetWindowDrawList();
        ImGui::InvisibleButton("##image", {box, std::max(size.y, 40.0f)});
        const ImVec2 io0{o.x + (box - size.x) * 0.5f, o.y};
        // A checkerboard behind (transparent pixels show).
        for (float y = 0; y < size.y; y += 8.0f)
            for (float x = 0; x < size.x; x += 8.0f)
                if ((static_cast<int>(x / 8) + static_cast<int>(y / 8)) % 2)
                    edl->AddRectFilled({io0.x + x, io0.y + y}, {io0.x + std::min(x + 8, size.x), io0.y + std::min(y + 8, size.y)},
                                       c.bgHover.u32());
        if (tex)
            if (const ImTextureID t = ui::texture(tex->preview ? tex->preview : tex->texture))
                edl->AddImage(t, io0, {io0.x + size.x, io0.y + size.y});
        // Drag the nearest line.
        static int dragging = -1;
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const float lines[4] = {io0.x + image.border.x * scale, io0.y + image.border.y * scale,
                                io0.x + size.x - image.border.z * scale, io0.y + size.y - image.border.w * scale};
        int nearest = -1;
        float best = 8.0f;
        for (int i = 0; i < 4; ++i) {
            const float d = std::abs((i % 2 == 0 ? mouse.x : mouse.y) - lines[i]);
            if (d < best && ImGui::IsItemHovered()) {
                best = d;
                nearest = i;
            }
        }
        if (ImGui::IsItemActivated()) dragging = nearest;
        if (!ImGui::IsItemActive()) dragging = -1;
        if (nearest >= 0 || dragging >= 0)
            ImGui::SetMouseCursor((dragging >= 0 ? dragging : nearest) % 2 == 0 ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
        vec4 b = image.border;
        if (dragging >= 0) {
            const float v = dragging % 2 == 0 ? (mouse.x - io0.x) / scale : (mouse.y - io0.y) / scale;
            const float lim = dragging % 2 == 0 ? iw : ih;
            switch (dragging) {
            case 0: b.x = std::clamp(std::round(v), 0.0f, lim - b.z); break;
            case 1: b.y = std::clamp(std::round(v), 0.0f, lim - b.w); break;
            case 2: b.z = std::clamp(std::round(lim - v), 0.0f, lim - b.x); break;
            case 3: b.w = std::clamp(std::round(lim - v), 0.0f, lim - b.y); break;
            }
        }
        for (int i = 0; i < 4; ++i) {
            const ImU32 col = i == dragging || i == nearest ? c.accent.u32() : c.accentText.u32();
            if (i % 2 == 0) edl->AddLine({lines[i], io0.y}, {lines[i], io0.y + size.y}, col, 1.5f);
            else edl->AddLine({io0.x, lines[i]}, {io0.x + size.x, lines[i]}, col, 1.5f);
        }
        ImGui::Dummy({0, 6.0f});
        int v[4] = {static_cast<int>(b.x), static_cast<int>(b.y), static_cast<int>(b.z), static_cast<int>(b.w)};
        const char* names[4] = {"Left", "Top", "Right", "Bottom"};
        for (int i = 0; i < 4; ++i) {
            if (i) ImGui::SameLine(0.0f, 8.0f);
            ImGui::PushID(i);
            ImGui::SetNextItemWidth(90.0f);
            const std::string format = std::string(names[i]) + " %d";
            if (ImGui::DragInt("##v", &v[i], 0.2f, 0, 4096, format.c_str()))
                b[i] = static_cast<float>(v[i]);
            ImGui::PopID();
        }
        if (b != image.border) {
            for (const scene::EntityId e : targets)
                if (scene::UiImage* other = ctx.scene->get<scene::UiImage>(e)) other->border = b;
            image.border = b;
            ctx.commands->markEdit("Set Borders");
        }
        ImGui::Dummy({0, 6.0f});
        if (ui::primaryButton("##done", nullptr, "Done", {90.0f, m.fieldHeight + 4.0f})) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

namespace {

// A font asset's family and style, read once per file.
struct FontName {
    std::string family, style;
};
const FontName& fontName(EditorContext& ctx, const std::string& asset) {
    static std::unordered_map<std::string, FontName> cache;
    if (const auto it = cache.find(asset); it != cache.end()) return it->second;
    FontName n;
    if (ctx.assets) {
        const render::FontFileInfo info = render::describeFontFile(ctx.assets->absolutePath(asset));
        if (!info.faces.empty()) n = {info.faces.front().family, info.faces.front().style};
    }
    return cache.emplace(asset, std::move(n)).first->second;
}

// Three (or so) buttons in a row for an enum's values; `value` is its index.
bool buttonsRow(const char* label, std::initializer_list<const char*> names, int& value) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    propertyLabel(label);
    const float w = (ImGui::GetContentRegionAvail().x - 4.0f * static_cast<float>(names.size() - 1)) / static_cast<float>(names.size());
    bool changed = false;
    int i = 0;
    for (const char* n : names) {
        if (i) ImGui::SameLine(0.0f, 4.0f);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##b", {w, m.inputHeight}) && value != i) {
            value = i;
            changed = true;
        }
        const bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const bool on = value == i;
        dl->AddRectFilled(p, {p.x + w, p.y + m.inputHeight}, on ? c.bgSelected.u32() : hov ? c.bgHover.u32() : c.bgInput.u32(),
                          m.radiusInput);
        if (on) dl->AddRect(p, {p.x + w, p.y + m.inputHeight}, c.accent.u32(), m.radiusInput);
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, n);
        ui::drawText(dl, fonts().regular, m.fontUi, {IM_ROUND(p.x + (w - ts.x) * 0.5f), IM_ROUND(p.y + (m.inputHeight - ts.y) * 0.5f)},
                     on ? c.textOnSelected.u32() : c.textPrimary.u32(), n);
        ++i;
    }
    return changed;
}

// A sub-section header (Outline, Shadow): chevron, switch, title.
bool subSection(const char* id, bool& open, bool* enabled, const char* glyph, const char* title) {
    return componentHeader(id, open, enabled, glyph, colors().iconDefault.u32(), title, nullptr, 0, nullptr);
}

} // namespace

void uiTextSection(EditorContext& ctx, const reflect::TypeInfo& type, scene::UiText& text, const FieldChanged& changed,
                   const std::function<void()>& openFonts) {
    const ThemeMetrics& m = metrics();
    const auto field = [&](const char* name, const char* label) {
        const reflect::FieldInfo* f = type.field(name);
        if (!f) return false;
        const bool did = drawField(ctx, *f, *f->type, f->get(&text), label);
        if (did && changed) changed(*f);
        return did;
    };
    const auto touched = [&](const char* name) {
        if (const reflect::FieldInfo* f = type.field(name); f && changed) changed(*f);
        ctx.commands->markEdit();
    };
    // The text itself, full width (mockup 09).
    {
        char buf[4096];
        std::snprintf(buf, sizeof(buf), "%s", text.text.c_str());
        FieldStyle fs;
        if (ImGui::InputTextMultiline("##text", buf, sizeof(buf), {ImGui::GetContentRegionAvail().x, m.inputHeight * 2.6f})) {
            text.text = buf;
            touched("text");
        }
    }
    // Font (mockup 09): "Aa Inter" (the project's fonts by family and style), and Fonts... beside it.
    {
        propertyLabel("Font", "None: Fonts/Inter-Regular.ttf, or the project's first font");
        const std::string shownFont = text.font.empty() ? std::string("Fonts/Inter-Regular.ttf") : text.font;
        const FontName& fn = fontName(ctx, shownFont);
        const std::string preview = "Aa  " + (fn.family.empty() ? shownFont : fn.family);
        const float buttonW = 78.0f;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - (openFonts ? buttonW + 6.0f : 0.0f));
        if (ui::beginCombo("##font", preview.c_str())) {
            if (ui::comboItem("Default (Inter)", text.font.empty()) && !text.font.empty()) {
                text.font.clear();
                touched("font");
            }
            std::vector<std::pair<std::string, std::string>> all; // name, asset
            if (ctx.assets)
                for (const assets::AssetInfo* a : ctx.assets->all())
                    if (a->type == assets::AssetType::Font) {
                        const FontName& n = fontName(ctx, a->path);
                        all.emplace_back(n.family.empty() ? a->path : n.family + " " + n.style, a->path);
                    }
            std::sort(all.begin(), all.end());
            for (const auto& [name, asset] : all)
                if (ui::comboItem(std::format("{}##{}", name, asset).c_str(), asset == text.font) && asset != text.font) {
                    text.font = asset;
                    touched("font");
                }
            ui::endCombo();
        }
        if (openFonts) {
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::secondaryButton("##fonts", nullptr, "Fonts...", {buttonW, m.inputHeight})) openFonts();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                ImGui::SetTooltip("The font picker: the project's fonts, the ones installed on this computer, or a file");
        }
    }
    // Style: the other fonts of the project in the same family (mockup 09: Inter Regular, SemiBold ...).
    {
        const std::string current = text.font.empty() ? std::string("Fonts/Inter-Regular.ttf") : text.font;
        const FontName& now = fontName(ctx, current);
        std::vector<std::pair<std::string, std::string>> styles; // style, asset
        if (ctx.assets && !now.family.empty())
            for (const assets::AssetInfo* a : ctx.assets->all())
                if (a->type == assets::AssetType::Font)
                    if (const FontName& n = fontName(ctx, a->path); n.family == now.family) styles.emplace_back(n.style, a->path);
        std::sort(styles.begin(), styles.end());
        propertyLabel("Style", "The weights and styles of this font's family in the project; Choose Font... adds more");
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ImGui::BeginDisabled(styles.size() < 2);
        if (ui::beginCombo("##style", now.style.empty() ? "Regular" : now.style.c_str())) {
            for (const auto& [style, asset] : styles)
                if (ui::comboItem(style.c_str(), asset == current) && asset != current) {
                    text.font = asset;
                    touched("font");
                }
            ui::endCombo();
        }
        ImGui::EndDisabled();
    }
    // Size, with Auto-fit on the same row.
    {
        propertyLabel("Size", "The em size, in canvas units");
        const float boxW = 86.0f;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - boxW);
        {
            FieldStyle fs;
            if (ui::dragFloat("##size", &text.size, 0.25f, 1.0f, 1000.0f, "%.1f")) touched("size");
        }
        ImGui::SameLine(0.0f, 10.0f);
        if (ui::checkboxField("##autofit", text.autoFit)) touched("autoFit");
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Auto-fit");
        if (text.autoFit) field("minSize", "Min Size");
    }
    field("color", "Color");
    int align = static_cast<int>(text.align);
    if (buttonsRow("Align", {"Left", "Center", "Right"}, align)) {
        text.align = static_cast<render::TextAlign>(align);
        touched("align");
    }
    int valign = static_cast<int>(text.verticalAlign);
    if (buttonsRow("Vertical", {"Top", "Middle", "Bottom"}, valign)) {
        text.verticalAlign = static_cast<render::TextVAlign>(valign);
        touched("verticalAlign");
    }
    // Wrap and Overflow on one row.
    {
        propertyLabel("Wrap", "Break lines to fit the width");
        if (ui::checkboxField("##wrap", text.wrap)) touched("wrap");
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Overflow");
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        static constexpr const char* kOverflow[] = {"Visible", "Clip", "Ellipsis"};
        if (ui::beginCombo("##overflow", kOverflow[static_cast<int>(text.overflow)])) {
            for (int i = 0; i < 3; ++i)
                if (ui::comboItem(kOverflow[i], static_cast<int>(text.overflow) == i)) {
                    text.overflow = static_cast<scene::UiTextOverflow>(i);
                    touched("overflow");
                }
            ui::endCombo();
        }
    }
    // Spacing: letter and line.
    {
        propertyLabel("Spacing", "Letter: canvas units after each character. Line: times the font's line height");
        const float w = (ImGui::GetContentRegionAvail().x - 8.0f) * 0.5f;
        FieldStyle fs;
        ImGui::SetNextItemWidth(w);
        if (ui::dragFloat("##letter", &text.letterSpacing, 0.05f, -50.0f, 200.0f, "Letter %.1f")) touched("letterSpacing");
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::SetNextItemWidth(w);
        if (ui::dragFloat("##line", &text.lineSpacing, 0.01f, 0.1f, 10.0f, "Line %.2f")) touched("lineSpacing");
    }
    field("smooth", "Smooth");
    ImGui::Dummy({0, 4.0f});

    // Outline and Shadow: sections with switches (mockup 09).
    static bool outlineOpen = true, shadowOpen = true;
    const bool outlineBefore = text.outline;
    if (subSection("##outline", outlineOpen, &text.outline, icons::kSquareDashed, "Outline")) {
        ImGui::PushID("outline");
        field("outlineColor", "Color");
        field("outlineWidth", "Width");
        ImGui::PopID();
    }
    if (text.outline != outlineBefore) touched("outline");
    bool shadowOn = text.shadow && text.shadowColor.w > 0.0f;
    const bool shadowBefore = shadowOn;
    if (subSection("##shadow", shadowOpen, &shadowOn, icons::kLayers2, "Shadow")) {
        ImGui::PushID("shadow");
        field("shadowColor", "Color");
        field("shadowOffset", "Offset");
        ImGui::PopID();
    }
    if (shadowOn != shadowBefore) {
        text.shadow = shadowOn;
        if (shadowOn && text.shadowColor.w <= 0.0f) text.shadowColor = {0.0f, 0.0f, 0.0f, 0.8f}; // visible at once
        touched("shadow");
        touched("shadowColor");
    }
    (void)m;
}

void uiScriptAccess(EditorContext& ctx, scene::EntityId id) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const scene::Scene& s = *ctx.scene;
    static bool open = true;
    if (!componentHeader("##scriptAccess", open, nullptr, icons::kBraces, c.iconDefault.u32(), "Script access", nullptr, 0, nullptr))
        return;
    // The element's main value, in each language.
    const std::string name = s.name(id);
    std::string cs, lua;
    if (s.has<scene::UiText>(id) && !s.has<scene::UiButton>(id)) {
        cs = std::format("UI.SetText(\"{}\", $\"Coins: {{coins}}\");", name);
        lua = std::format("scene.find(\"{}\").UiText.text = \"Coins: \" .. coins", name);
    } else if (s.has<scene::UiProgressBar>(id)) {
        cs = std::format("if (UI.ProgressBar(\"{}\") is UiProgressBar bar)\n    bar.Value = health / maxHealth;", name);
        lua = std::format("scene.find(\"{}\").UiProgressBar.value = health / max_health", name);
    } else if (s.has<scene::UiSlider>(id)) {
        cs = std::format("float volume = UI.Slider(\"{}\")?.Value ?? 1f;", name);
        lua = std::format("local volume = scene.find(\"{}\").UiSlider.value", name);
    } else if (s.has<scene::UiToggle>(id)) {
        cs = std::format("bool on = UI.Toggle(\"{}\")?.IsOn ?? false;", name);
        lua = std::format("local on = scene.find(\"{}\").UiToggle.isOn", name);
    } else if (s.has<scene::UiTextInput>(id)) {
        cs = std::format("string typed = UI.TextInput(\"{}\")?.Text ?? \"\";", name);
        lua = std::format("local typed = scene.find(\"{}\").UiTextInput.text", name);
    } else if (s.has<scene::UiImage>(id) && !s.has<scene::UiButton>(id)) {
        cs = std::format("if (UI.Image(\"{}\") is UiImage image)\n    image.Frame = 1;", name);
        lua = std::format("scene.find(\"{}\").UiImage.frame = 1", name);
    } else {
        cs = std::format("UI.Show(\"{}\"); // UI.Hide to hide it", name);
        lua = std::format("scene.find(\"{}\").active = true", name);
    }
    const std::string code = "// C#\n" + cs + "\n\n-- Lua\n" + lua;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float fs = m.fontMono, lineH = fs + 5.0f;
    // Long lines wrap, indented: the panel is narrower than most code.
    struct Line {
        std::string_view text;
        float x;
        bool comment;
    };
    std::vector<Line> lines;
    for (usize start = 0; start <= code.size();) {
        const usize end = std::min(code.find('\n', start), code.size());
        const std::string_view line(code.data() + start, end - start);
        const bool comment = line.starts_with("//") || line.starts_with("--");
        const char *at = line.data(), *stop = at + line.size();
        float x = 0.0f;
        do {
            const char* to = fonts().mono->CalcWordWrapPosition(fs, at, stop, std::max(40.0f, w - 20.0f - x));
            if (to == at && at < stop) ++to;
            lines.push_back({{at, to}, x, comment});
            at = to;
            while (at < stop && *at == ' ') ++at;
            x = 14.0f;
        } while (at < stop);
        start = end + 1;
    }
    const float h = static_cast<float>(lines.size()) * lineH + 16.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, {p.x + w, p.y + h}, c.bgInput.u32(), m.radiusInput);
    dl->AddRect(p, {p.x + w, p.y + h}, c.borderControl.u32(), m.radiusInput);
    float y = p.y + 8.0f;
    dl->PushClipRect(p, {p.x + w, p.y + h}, true);
    for (const Line& line : lines) {
        ui::drawText(dl, fonts().mono, fs, {p.x + 10.0f + line.x, y}, line.comment ? c.textMuted.u32() : c.textPrimary.u32(), line.text);
        y += lineH;
    }
    dl->PopClipRect();
    ImGui::SetCursorScreenPos({p.x + w - m.iconButton - 6.0f, p.y + 6.0f});
    if (ui::iconButton("##copyCode", icons::kCopy, m.iconButton, "Copy")) ImGui::SetClipboardText(code.c_str());
    ImGui::SetCursorScreenPos({p.x, p.y + h + 6.0f});
    ImGui::Dummy({0, 0});
}

void uiButtonSection(EditorContext& ctx, const reflect::TypeInfo& type, scene::UiButton& button, const FieldChanged& changed) {
    const ThemeMetrics& m = metrics();
    const auto field = [&](const char* name, const char* label) {
        const reflect::FieldInfo* f = type.field(name);
        if (!f) return false;
        const bool did = drawField(ctx, *f, *f->type, f->get(&button), label);
        if (did && changed) changed(*f);
        return did;
    };
    field("transition", "Transition");
    static int tab = 0;
    static constexpr const char* kTabs[] = {"Normal", "Hover", "Pressed", "Focused", "Disabled"};
    ImGui::Dummy({0, 2.0f});
    const float w = ImGui::GetContentRegionAvail().x;
    ui::segmented("##stateTabs", kTabs, tab, m.inputHeight, w / 5.0f, m.fontUi);
    ImGui::Dummy({0, 2.0f});
    static constexpr const char* kTint[] = {"normalColor", "hoverColor", "pressedColor", "focusedColor", "disabledColor"};
    static constexpr const char* kImage[] = {nullptr, "hoverImage", "pressedImage", "focusedImage", "disabledImage"};
    static constexpr const char* kText[] = {"normalText", "hoverText", "pressedText", "focusedText", "disabledText"};
    static constexpr const char* kScale[] = {"normalScale", "hoverScale", "pressedScale", "focusedScale", "disabledScale"};
    static constexpr const char* kSound[] = {nullptr, "hoverSound", "pressedSound", "focusedSound", nullptr};
    ImGui::PushID(tab);
    if (button.transition == scene::UiTransition::Tint) field(kTint[tab], "Tint");
    else if (kImage[tab]) field(kImage[tab], "Image");
    else {
        propertyLabel("Image");
        ui::text("The Image's own sprite", fonts().regular, m.fontUi, colors().textMuted.u32());
    }
    field(kText[tab], "Text color");
    // Scale, and over how long (shared by the states).
    {
        propertyLabel("Scale", "The button's size in this state (from its centre, with everything on it)");
        const reflect::FieldInfo* f = type.field(kScale[tab]);
        float* v = static_cast<float*>(f->get(&button));
        const float half = (ImGui::GetContentRegionAvail().x - 46.0f) * 0.5f;
        FieldStyle fs;
        ImGui::SetNextItemWidth(half);
        if (ui::dragFloat("##scale", v, 0.005f, 0.1f, 4.0f, "%.2f")) {
            if (changed) changed(*f);
            ctx.commands->markEdit();
        }
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("over");
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        if (ui::dragFloat("##time", &button.scaleTime, 0.005f, 0.0f, 2.0f, "%.2f s")) {
            if (const reflect::FieldInfo* t = type.field("scaleTime"); t && changed) changed(*t);
            ctx.commands->markEdit();
        }
    }
    if (kSound[tab]) field(kSound[tab], "Sound");
    ImGui::PopID();
}

void uiNavigationSection(EditorContext& ctx, scene::EntityId id) {
    scene::Scene& s = *ctx.scene;
    const ThemeColors& c = colors();
    static bool open = true;
    if (!componentHeader("##navigation", open, nullptr, icons::kMove, c.iconDefault.u32(), "Navigation", nullptr, 0, nullptr)) return;
    const reflect::TypeInfo* navType = reflect::registry().find(reflect::typeId<scene::UiNavigation>());
    scene::UiNavigation* nav = s.get<scene::UiNavigation>(id);
    const bool hasExplicit = nav && (nav->up != ecs::Entity{} || nav->down != ecs::Entity{} || nav->left != ecs::Entity{} ||
                                     nav->right != ecs::Entity{});
    int mode = nav && nav->skip ? 2 : hasExplicit || (nav && nav->explicitOnly) ? 1 : 0;
    static constexpr const char* kModes[] = {"Automatic", "Explicit", "Skip"};
    propertyLabel("Mode", "Automatic: the nearest element each way. Explicit: the ones named here. Skip: never focused");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ui::beginCombo("##navMode", kModes[mode])) {
        for (int i = 0; i < 3; ++i)
            if (ui::comboItem(kModes[i], mode == i) && i != mode) {
                if (i == 0) {
                    s.remove<scene::UiNavigation>(id);
                } else {
                    scene::UiNavigation& n = s.has<scene::UiNavigation>(id) ? *s.get<scene::UiNavigation>(id) : s.set<scene::UiNavigation>(id);
                    n.skip = i == 2;
                    n.explicitOnly = i == 1; // saved with the scene, so it reads as Explicit after reopening
                }
                ctx.commands->markEdit("Navigation");
                mode = i;
            }
        ui::endCombo();
    }
    nav = s.get<scene::UiNavigation>(id);
    if (mode == 1 && nav && navType)
        for (const char* name : {"up", "down", "left", "right"})
            if (const reflect::FieldInfo* f = navType->field(name)) {
                std::string label(f->displayName);
                if (drawField(ctx, *f, *f->type, f->get(nav), label.c_str())) ctx.commands->markEdit("Navigation");
            }
    // First Focus: the canvas's first selected element (focused when the canvas shows).
    const scene::EntityId canvas = scene::canvasOf(s, id);
    if (scene::UiCanvas* cv = canvas != scene::kNoEntity ? s.get<scene::UiCanvas>(canvas) : nullptr) {
        propertyLabel("First focus", "Focused for the keyboard and gamepad when the canvas shows (a menu's first button)");
        bool first = cv->firstSelected == id;
        if (ui::checkboxField("##firstFocus", first)) {
            cv->firstSelected = first ? id : scene::kNoEntity;
            ctx.commands->markEdit("First Focus");
        }
    }
}

bool uiControlFieldVisible(const reflect::FieldInfo& f, const void*) {
    return f.name != "onClick" && f.name != "onValueChanged" && f.name != "onSubmit";
}

namespace {

// One event's row: its name, the picker, and x (clear or remove).
void callRow(EditorContext& ctx, const char* label, scene::UiCall& call, scene::EntityId element, bool& remove) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    scene::Scene& s = *ctx.scene;
    ImGui::PushID(label);
    ImGui::PushID(&call);
    propertyLabel(label);
    const scene::EntityId target = s.exists(call.target) ? scene::EntityId(call.target) : element;
    std::string preview = "None";
    if (!call.method.empty()) {
        std::string script;
        for (const ScriptMethod& sm : scriptMethods(ctx, target))
            if (sm.method == call.method) script = sm.script;
        preview = script.empty() ? std::format("{} \xc2\xb7 {} (not in its scripts)", s.name(target), call.method)
                                 : std::format("{} \xc2\xb7 {}.{}", s.name(target), script, call.method);
    }
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - m.iconButton - 6.0f);
    if (ui::beginCombo("##call", preview.c_str(), ImGuiComboFlags_HeightLarge)) {
        static char filter[64] = {};
        if (ImGui::IsWindowAppearing()) {
            filter[0] = 0;
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##filter", "Filter methods", filter, sizeof(filter));
        std::string f = filter;
        std::transform(f.begin(), f.end(), f.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (ui::comboItem("None", call.method.empty())) {
            call = {};
            ctx.commands->markEdit("Set Event");
        }
        // The element's own scripts first, then every other object with scripts.
        std::vector<scene::EntityId> owners{element};
        for (const scene::EntityId e : s.all())
            if (e != element && s.has<scene::Scripts>(e)) owners.push_back(e);
        bool any = false;
        for (const scene::EntityId o : owners) {
            std::vector<ScriptMethod> methods = scriptMethods(ctx, o);
            std::erase_if(methods, [&](const ScriptMethod& sm) {
                std::string key = s.name(o) + " " + sm.script + "." + sm.method;
                std::transform(key.begin(), key.end(), key.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                return !f.empty() && key.find(f) == std::string::npos;
            });
            if (methods.empty()) continue;
            any = true;
            ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.vec4());
            ImGui::TextUnformatted(o == element ? (s.name(o) + " (this element)").c_str() : s.name(o).c_str());
            ImGui::PopStyleColor();
            for (const ScriptMethod& sm : methods) {
                const std::string item = std::format("    {}.{}##{}", sm.script, sm.method, o.bits());
                const bool on = target == o && call.method == sm.method;
                if (ui::comboItem(item.c_str(), on)) {
                    call.target = o == element ? scene::kNoEntity : o;
                    call.method = sm.method;
                    ctx.commands->markEdit("Set Event");
                }
            }
        }
        if (!any) {
            ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.vec4());
            ImGui::TextWrapped("No script methods found. Add a script with a method (Lua: function name(self, sender); "
                               "C#: public void Name(); C++: AYANA_METHOD), or type the name:");
            ImGui::PopStyleColor();
        }
        ui::menuSeparator();
        static char typed[64] = {};
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputTextWithHint("##typed", "Or type a method name and press Enter", typed, sizeof(typed),
                                     ImGuiInputTextFlags_EnterReturnsTrue) &&
            typed[0]) {
            call.method = typed;
            typed[0] = 0;
            ctx.commands->markEdit("Set Event");
            ImGui::CloseCurrentPopup();
        }
        ui::endCombo();
    }
    ImGui::SameLine(0.0f, 6.0f);
    if (ui::iconButton("##remove", icons::kX, m.iconButton, "Remove")) remove = true;
    ImGui::PopID();
    ImGui::PopID();
}

} // namespace

void uiEventsSection(EditorContext& ctx, scene::EntityId id) {
    scene::Scene& s = *ctx.scene;
    const ThemeMetrics& m = metrics();
    static bool open = true;
    if (!componentHeader("##events", open, nullptr, icons::kMousePointerClick, colors().iconDefault.u32(), "Events", nullptr, 0, nullptr))
        return;
    bool remove = false;
    if (scene::UiButton* b = s.get<scene::UiButton>(id)) {
        callRow(ctx, "On click", b->onClick, id, remove);
        if (remove) {
            b->onClick = {};
            ctx.commands->markEdit("Remove Event");
            remove = false;
        }
    }
    scene::UiCall* changed = nullptr;
    if (scene::UiToggle* t = s.get<scene::UiToggle>(id)) changed = &t->onValueChanged;
    else if (scene::UiSlider* sl = s.get<scene::UiSlider>(id)) changed = &sl->onValueChanged;
    else if (scene::UiTextInput* ti = s.get<scene::UiTextInput>(id)) changed = &ti->onValueChanged;
    if (changed) {
        callRow(ctx, "On value changed", *changed, id, remove);
        if (remove) {
            *changed = {};
            ctx.commands->markEdit("Remove Event");
            remove = false;
        }
    }
    if (scene::UiTextInput* ti = s.get<scene::UiTextInput>(id)) {
        callRow(ctx, "On submit", ti->onSubmit, id, remove);
        if (remove) {
            ti->onSubmit = {};
            ctx.commands->markEdit("Remove Event");
            remove = false;
        }
    }
    if (scene::UiEvents* ev = s.get<scene::UiEvents>(id)) {
        for (usize i = 0; i < ev->handlers.size(); ++i) {
            std::string label = scene::uiEventName(ev->handlers[i].kind);
            std::transform(label.begin() + 3, label.end(), label.begin() + 3, [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            ImGui::PushID(static_cast<int>(i));
            bool gone = false;
            callRow(ctx, label.c_str(), ev->handlers[i].call, id, gone);
            ImGui::PopID();
            if (gone) {
                ev->handlers.erase(ev->handlers.begin() + static_cast<std::ptrdiff_t>(i));
                if (ev->handlers.empty()) s.remove<scene::UiEvents>(id);
                ctx.commands->markEdit("Remove Event");
                break;
            }
        }
    }
    // + Add event.
    ImGui::Dummy({0, 2.0f});
    if (ui::secondaryButton("##addEvent", icons::kPlus, "Add event", {0.0f, m.inputHeight + 2.0f})) ui::openMenu("##eventKinds");
    if (ui::beginPopup("##eventKinds")) {
        std::vector<scene::UiEventKind> kinds{scene::UiEventKind::Click, scene::UiEventKind::Hover, scene::UiEventKind::Press,
                                              scene::UiEventKind::Release, scene::UiEventKind::Focus};
        if (changed) kinds.push_back(scene::UiEventKind::ValueChanged);
        if (s.has<scene::UiTextInput>(id)) kinds.push_back(scene::UiEventKind::Submit);
        for (const scene::UiEventKind k : kinds)
            if (ui::menuItem(scene::uiEventName(k))) {
                scene::UiEvents& ev = s.has<scene::UiEvents>(id) ? *s.get<scene::UiEvents>(id) : s.set<scene::UiEvents>(id);
                ev.handlers.push_back({k, {}});
                ctx.commands->markEdit("Add Event");
            }
        ui::endPopup();
    }
}

} // namespace ayana::editor::inspector

