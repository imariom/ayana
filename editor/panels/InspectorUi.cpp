// The Inspector's game UI parts (polish 3.14). See InspectorUi.h.

#include "InspectorUi.h"

#include "InspectorFields.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/render/TextureCache.h>
#include <ayana/scene/Scene.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <span>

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
    if (ImGui::BeginCombo("##anchor", now ? now->name : "Custom")) {
        for (const scene::AnchorPreset& pr : presets)
            if (ImGui::Selectable(pr.name, &pr == now) && &pr != now) applyAnchorPreset(ctx, pr, targets, false, true);
        ImGui::EndCombo();
    }
    // The popover.
    ImGui::SetNextWindowPos({p.x - 220.0f, p.y + h + 4.0f}, ImGuiCond_Appearing);
    if (ui::beginPopup("##anchorPresets")) {
        ImGui::PushFont(fonts().semibold, m.fontUi + 0.5f);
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
        ui::text("Last row and column stretch.", fonts().regular, m.fontCaption + 0.5f, c.textMuted.u32());
        ui::text("Alt: also move there", fonts().regular, m.fontCaption + 0.5f, c.textMuted.u32());
        ui::text("Shift: also set the pivot", fonts().regular, m.fontCaption + 0.5f, c.textMuted.u32());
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
        ImGui::PushFont(fonts().semibold, m.fontUi + 1.0f);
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

} // namespace ayana::editor::inspector
