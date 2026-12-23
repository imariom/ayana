#include "SlicerPanel.h"

#include "AnimatorFields.h"
#include "ColliderEdit.h"
#include "InspectorFields.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Slicing.h>
#include <ayana/core/Log.h>
#include <ayana/physics/Polygon.h>
#include <ayana/render/TextureCache.h>

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <optional>
#include <utility>

namespace ayana::editor {

using namespace inspector;
using math::vec2;

namespace {

constexpr float kSideWidth = 250.0f;
constexpr float kReach = 8.0f; // how near a handle the mouse takes it, in points
// What can be dragged: 0..7 the selected frame's corners and edges (colliderHandleDirection), then:
enum Part : int { kNothing = -1, kMove = 8, kPivot = 9, kNew = 10, kCorner = 100 };

constexpr std::array<vec2, 4> kPivots{vec2{0.5f, 0.5f}, vec2{0.5f, 0.0f}, vec2{0.0f, 1.0f}, vec2{0.0f, 0.0f}};

float distance2(ImVec2 a, ImVec2 b) { return ImLengthSqr(ImVec2(a.x - b.x, a.y - b.y)); }

void heading(const char* text) {
    ImGui::Dummy({0.0f, 6.0f});
    sectionDivider();
    ui::text(text, fonts().semibold, metrics().fontUi, colors().textPrimary.u32());
}

void hint(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, colors().textMuted.vec4());
    ImGui::PushFont(fonts().regular, metrics().fontCaption);
    ImGui::TextWrapped("%s", text);
    ImGui::PopFont();
    ImGui::PopStyleColor();
}

vec2 pivotPixel(const assets::SpriteFrame& f) {
    return {static_cast<float>(f.x) + f.pivot.x * static_cast<float>(f.width),
            static_cast<float>(f.y) + (1.0f - f.pivot.y) * static_cast<float>(f.height)};
}

vec2 corner(const assets::SpriteFrame& f) { return {static_cast<float>(f.x), static_cast<float>(f.y)}; }

} // namespace

SlicerPanel::SlicerPanel() : Panel("SpriteSlicer", "Sprite Slicer", icons::kGrid) {}

assets::SpriteFrame* SlicerPanel::selected() {
    return m_frame >= 0 && m_frame < static_cast<int>(m_frames.size()) ? &m_frames[static_cast<usize>(m_frame)] : nullptr;
}

void SlicerPanel::apply(EditorContext& ctx, const std::string& name) {
    const assets::AssetInfo* asset = ctx.assets ? ctx.assets->find(m_path) : nullptr;
    if (!asset || !ctx.assetOps.writeText) return;
    assets::ImportSettings raw = asset->settings;
    assets::TextureImport settings = assets::TextureImport::from(raw);
    settings.frames = m_frames;
    settings.store(raw);
    const std::string error = ctx.assetOps.writeText(m_path + std::string(assets::kMetaExtension), assets::metaText(asset->guid, raw), name);
    if (!error.empty()) log::error("{}", error);
}

void SlicerPanel::slice(EditorContext& ctx) {
    const std::optional<assets::ImageData> image = assets::loadImage(ctx.assets->absolutePath(m_path));
    if (!image) return; // it said why
    const vec2 pivot = kPivots[static_cast<usize>(m_pivot)];
    if (m_by == 0)
        m_frames = assets::sliceGrid(*image, {.cellWidth = static_cast<i32>(m_cell.x), .cellHeight = static_cast<i32>(m_cell.y),
                                              .margin = static_cast<i32>(m_margin), .spacing = static_cast<i32>(m_spacing), .pivot = pivot});
    else m_frames = assets::sliceGaps(*image, static_cast<i32>(m_smallest), pivot);
    m_frame = m_frames.empty() ? -1 : 0;
    m_point = -1;
    m_cuts = false;
    apply(ctx, "Slice Sprites");
}

void SlicerPanel::fitShapes(EditorContext& ctx, bool all) {
    const std::optional<assets::ImageData> image = assets::loadImage(ctx.assets->absolutePath(m_path));
    if (!image) return;
    for (usize i = 0; i < m_frames.size(); ++i)
        if (all || static_cast<int>(i) == m_frame) m_frames[i].shape = assets::fitShape(*image, m_frames[i]);
    m_point = -1;
    apply(ctx, all ? "Fit All Sprite Shapes" : "Fit Sprite Shape");
}

bool SlicerPanel::deleteSelected(EditorContext& ctx) {
    if (ImGui::GetFrameCount() - m_focusedAt > 2) return false; // the keyboard is somewhere else
    assets::SpriteFrame* f = selected();
    if (!f || ctx.playing || m_part != kNothing) return true; // never the scene's object
    if (mode == kShape) {
        if (!removePolygonPoint(f->shape, m_point)) return true;
        m_point = -1;
        apply(ctx, "Delete Shape Corner");
    } else {
        m_frames.erase(m_frames.begin() + m_frame);
        m_frame = -1;
        apply(ctx, "Delete Sprite Frame");
    }
    return true;
}

int SlicerPanel::frameAt(vec2 p) const {
    int best = -1;
    i64 area = 0;
    for (usize i = 0; i < m_frames.size(); ++i) {
        const assets::SpriteFrame& f = m_frames[i];
        const vec2 a = corner(f);
        if (p.x < a.x || p.y < a.y || p.x >= a.x + static_cast<float>(f.width) || p.y >= a.y + static_cast<float>(f.height)) continue;
        if (const i64 size = i64{f.width} * f.height; best < 0 || size < area) {
            best = static_cast<int>(i);
            area = size;
        }
    }
    return best;
}

void SlicerPanel::draw(EditorContext& ctx) {
    if (const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(ctx.selectedAsset) : nullptr;
        a && a->type == assets::AssetType::Texture && a->path != m_path) {
        m_path = a->path;
        m_settings.clear();
        m_frames = assets::TextureImport::from(a->settings).frames;
        m_frame = m_point = -1;
        m_part = kNothing;
        m_zoom = 0.0f;
        m_pan = {};
        m_editing = false;
        m_cuts = m_frames.empty(); // a new sheet shows where it would be cut
    }
    const assets::AssetInfo* asset = ctx.assets ? ctx.assets->find(m_path) : nullptr;
    const render::CachedTexture* texture = asset && ctx.textures ? ctx.textures->get(m_path) : nullptr;
    if (!texture || texture->failed) {
        ui::emptyState(icon(), "No image open", "Pick one in Assets to cut it into sprites.");
        return;
    }
    m_width = static_cast<i32>(texture->width);
    m_height = static_cast<i32>(texture->height);
    if (m_part == kNothing && !m_editing && asset->settings != m_settings) { // changed here, in the Inspector, or by undo
        m_settings = asset->settings;
        m_frames = assets::TextureImport::from(m_settings).frames;
        if (!selected()) m_frame = m_point = -1;
        if (selected() && m_point >= static_cast<int>(selected()->shape.size())) m_point = -1;
    }
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) {
        m_focusedAt = ImGui::GetFrameCount();
        ctx.deleteInTool = [this, &ctx] { return deleteSelected(ctx); };
    }

    drawToolbar();
    const ImVec2 room = ImGui::GetContentRegionAvail();
    drawCanvas(ctx, {std::max(80.0f, room.x - kSideWidth - 10.0f), room.y});
    ImGui::SameLine(0.0f, 10.0f);
    ImGui::BeginChild("##slicerSide", {kSideWidth, room.y}, ImGuiChildFlags_None);
    ImGui::BeginDisabled(ctx.playing); // undo is off during Play
    drawSettings(ctx);
    ImGui::EndDisabled();
    ImGui::EndChild();
}

// What's edited, the image, and how large it's shown.
void SlicerPanel::drawToolbar() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float h = m.inputHeight, w = ImGui::GetContentRegionAvail().x;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    static constexpr const char* kModes[] = {"Frames", "Shapes"};
    if (ui::segmented("##mode", kModes, mode, h, 72.0f, m.fontCaption)) m_point = -1;
    const float left = ImGui::GetItemRectMax().x + 12.0f;
    // At the right: smaller, how large (a click shows the whole image), larger.
    const float label = 52.0f, right = p.x + w - (2.0f * h + label + 8.0f);
    const auto zoom = [&](float by) {
        m_zoom = std::clamp(m_scale * by, 0.05f, 64.0f);
        m_pan = m_pan * (m_zoom / m_scale); // around the middle
    };
    ImGui::SetCursorScreenPos({right, p.y});
    if (ui::iconButton("##smaller", icons::kMinus, h, "Smaller")) zoom(1.0f / 1.5f);
    ImGui::SetCursorScreenPos({right + h + 4.0f, p.y});
    if (ui::secondaryButton("##fitView", nullptr, std::format("{:.0f}%", m_scale * 100.0f), {label, h})) {
        m_zoom = 0.0f;
        m_pan = {};
    }
    if (ImGui::IsItemHovered() && !ui::anyPopupOpen()) ImGui::SetTooltip("Show the whole image");
    ui::debugRect("slicer/fit-view");
    ImGui::SetCursorScreenPos({right + h + label + 8.0f, p.y});
    if (ui::iconButton("##larger", icons::kPlus, h, "Larger")) zoom(1.5f);
    ui::debugRect("slicer/larger");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const std::string name = m_path.substr(m_path.find_last_of('/') + 1);
    const std::string info = std::format("{} \xc3\x97 {}  \xc2\xb7  {} frame{}", m_width, m_height, m_frames.size(), m_frames.size() == 1 ? "" : "s");
    const ImVec2 ns = ui::textSize(fonts().semibold, m.fontUi, name), is = ui::textSize(fonts().regular, m.fontCaption, info);
    dl->PushClipRect({left, p.y}, {right - 12.0f, p.y + h}, true);
    ui::drawText(dl, fonts().semibold, m.fontUi, {left, IM_ROUND(p.y + (h - ns.y) * 0.5f)}, c.textPrimary.u32(), name);
    ui::drawText(dl, fonts().regular, m.fontCaption, {left + ns.x + 10.0f, IM_ROUND(p.y + (h - is.y) * 0.5f)}, c.textMuted.u32(), info);
    dl->PopClipRect();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({w, h});
}

// The selected frame's values. A drag or typing is one undo step, when it's done.
void SlicerPanel::drawFrameFields(EditorContext& ctx, assets::SpriteFrame& f) {
    const float wide = ImGui::GetContentRegionAvail().x;
    propertyLabel("Name", "Scripts and animations can use it");
    const std::string name = f.name;
    const char* what = nullptr;
    textField("##frameName", f.name, ImGui::GetContentRegionAvail().x, "None");
    if (f.name != name) what = "Rename Sprite Frame";
    ui::debugRect("slicer/name");
    const auto whole = [](float v, i32 lo, i32 hi) { return std::clamp(static_cast<i32>(std::lround(std::clamp(v, 0.0f, 1.0e6f))), lo, std::max(lo, hi)); };
    vec2 pos = corner(f), size{static_cast<float>(f.width), static_cast<float>(f.height)};
    if (vectorRow("Position", &pos.x, 2, 1.0f, "%.0f", "In pixels, from the image's top left corner")) {
        f.x = whole(pos.x, 0, m_width - f.width);
        f.y = whole(pos.y, 0, m_height - f.height);
        what = "Move Sprite Frame";
    }
    if (vectorRow("Size", &size.x, 2, 1.0f, "%.0f", "Width and height in pixels")) {
        f.width = whole(size.x, 1, m_width - f.x);
        f.height = whole(size.y, 1, m_height - f.y);
        what = "Resize Sprite Frame";
    }
    ui::debugRect("slicer/size");
    if (vectorRow("Pivot", &f.pivot.x, 2, 0.01f, "%.2f", "The point placed at the object, and turned around: 0, 0 is the bottom left"))
        what = "Move Sprite Pivot";
    if (what) {
        m_editing = true;
        m_change = what;
    }
    if (m_editing && !ImGui::IsAnyItemActive()) {
        m_editing = false;
        apply(ctx, std::exchange(m_change, nullptr));
    }
    ImGui::Dummy({0.0f, 2.0f});
    if (ui::secondaryButton("##delete", icons::kTrash, "Delete Frame", {wide, metrics().inputHeight})) {
        m_frames.erase(m_frames.begin() + m_frame);
        m_frame = -1;
        apply(ctx, "Delete Sprite Frame");
    }
}

void SlicerPanel::drawSettings(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const auto wide = [&] { return ImGui::GetContentRegionAvail().x; };
    if (mode == kFrames) {
        ui::text("Slice", fonts().semibold, m.fontUi, c.textPrimary.u32());
        ImGui::Dummy({0.0f, 2.0f});
        const int by = m_by;
        const vec2 cell = m_cell;
        const float margin = m_margin, spacing = m_spacing;
        choiceRow("By", m_by, {"Grid", "Gaps"});
        const auto whole = [](float& v, float lo) { v = std::round(std::clamp(v, lo, 16384.0f)); };
        if (m_by == 0) {
            if (vectorRow("Cell size", &m_cell.x, 2, 1.0f, "%.0f", "Width and height in pixels")) {
                whole(m_cell.x, 1.0f);
                whole(m_cell.y, 1.0f);
            }
            if (floatRow("Margin", m_margin, 1.0f, 0.0f, 1024.0f, "%.0f", "Pixels around the whole sheet")) whole(m_margin, 0.0f);
            if (floatRow("Spacing", m_spacing, 1.0f, 0.0f, 1024.0f, "%.0f", "Pixels between cells")) whole(m_spacing, 0.0f);
        } else if (floatRow("Smallest", m_smallest, 1.0f, 1.0f, 1024.0f, "%.0f", "Leaves out specks smaller than this, in pixels")) {
            whole(m_smallest, 1.0f);
        }
        if (by != m_by || cell != m_cell || margin != m_margin || spacing != m_spacing) m_cuts = true;
        choiceRow("Pivot", m_pivot, {"Center", "Bottom", "Top left", "Bottom left"});
        ImGui::Dummy({0.0f, 2.0f});
        if (ui::secondaryButton("##slice", icons::kGrid, m_frames.empty() ? "Slice" : "Slice Again", {wide(), m.inputHeight})) slice(ctx);
        ui::debugRect("slicer/slice");
        if (!m_frames.empty()) hint("Replaces every frame and its shape.");
    }
    assets::SpriteFrame* f = selected();
    const std::string title = f ? std::format("Frame {}", m_frame) : std::string("Frame");
    if (mode == kFrames) heading(title.c_str());
    else ui::text("Collision shape", fonts().semibold, m.fontUi, c.textPrimary.u32());
    if (!f) {
        hint(mode == kFrames ? "Click a frame to change it, or drag over the image to make one." : "Click a frame to see its shape.");
    } else if (mode == kFrames) {
        drawFrameFields(ctx, *f);
    } else {
        readonlyRow("Frame", nullptr, std::format("{}{}", m_frame, f->name.empty() ? "" : "  " + f->name).c_str());
        readonlyRow("Corners", nullptr, f->shape.empty() ? "None" : std::to_string(f->shape.size()).c_str());
        if (!f->shape.empty() && physics::convexPieces(f->shape).empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, c.statusError.vec4());
            ImGui::TextWrapped("Its edges cross, so it can't collide.");
            ImGui::PopStyleColor();
        }
        ImGui::Dummy({0.0f, 2.0f});
        if (ui::secondaryButton("##fit", icons::kShield, "Fit to Image", {wide(), m.inputHeight})) fitShapes(ctx, false);
        ui::debugRect("slicer/fit");
        if (ui::secondaryButton("##clear", icons::kTrash, "Clear Shape", {wide(), m.inputHeight}, f->shape.empty())) {
            f->shape.clear();
            m_point = -1;
            apply(ctx, "Clear Sprite Shape");
        }
    }
    if (mode == kShape) {
        if (ui::secondaryButton("##fitAll", icons::kShield, "Fit All", {wide(), m.inputHeight}, m_frames.empty())) fitShapes(ctx, true);
        hint("Colliders copy the shape: add a Collider 2D to a sprite, or press Use Sprite's Shape on one it has.");
    }
}

void SlicerPanel::drawCanvas(EditorContext& ctx, ImVec2 size) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 min = ImGui::GetCursorScreenPos(), max{min.x + size.x, min.y + size.y};
    ImGui::InvisibleButton("##sheet", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);

    const float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
    const float fit = std::max(0.05f, std::min((size.x - 40.0f) / w, (size.y - 40.0f) / h));
    const auto place = [&] {
        m_scale = m_zoom > 0.0f ? m_zoom : fit;
        m_origin = {IM_ROUND(min.x + (size.x - w * m_scale) * 0.5f + m_pan.x), IM_ROUND(min.y + (size.y - h * m_scale) * 0.5f + m_pan.y)};
    };
    place();
    if (hovered && io.MouseWheel != 0.0f) { // the pixel under the mouse stays there
        const vec2 at{(io.MousePos.x - m_origin.x) / m_scale, (io.MousePos.y - m_origin.y) / m_scale};
        m_zoom = std::clamp(m_scale * std::pow(1.15f, io.MouseWheel), 0.05f, 64.0f);
        place();
        const ImVec2 now = toScreen(at);
        m_pan = m_pan + vec2{io.MousePos.x - now.x, io.MousePos.y - now.y};
        place();
    }
    if (ImGui::IsItemActive() && (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsMouseDown(ImGuiMouseButton_Right))) {
        if (m_zoom <= 0.0f) m_zoom = m_scale;
        m_pan = m_pan + vec2{io.MouseDelta.x, io.MouseDelta.y};
        place();
    }

    const vec2 mouse{(io.MousePos.x - m_origin.x) / m_scale, (io.MousePos.y - m_origin.y) / m_scale};
    m_hover = kNothing;
    if (ctx.playing) m_part = kNothing;
    else if (mode == kFrames) editFrames(hovered, mouse);
    else editShape(hovered, mouse);
    if (m_part != kNothing && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) { // the drag is over: one undo step
        const bool tiny = m_part == kNew && selected() && (selected()->width < 2 || selected()->height < 2);
        m_part = kNothing;
        if (tiny) { // a click that slipped
            m_frames.pop_back();
            m_frame = -1;
        } else if (m_change) {
            apply(ctx, m_change);
        }
        m_change = nullptr;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    dl->AddRectFilled(min, max, c.bgInput.u32(), m.radiusInput);
    const ImVec2 a = toScreen({0.0f, 0.0f}), b = toScreen({w, h});
    // Squares behind it, where it's transparent; only those in sight.
    constexpr float kSquare = 10.0f;
    const ImVec2 from{std::max(a.x, min.x), std::max(a.y, min.y)}, to{std::min(b.x, max.x), std::min(b.y, max.y)};
    for (int row = static_cast<int>((from.y - a.y) / kSquare); a.y + static_cast<float>(row) * kSquare < to.y; ++row)
        for (int col = static_cast<int>((from.x - a.x) / kSquare); a.x + static_cast<float>(col) * kSquare < to.x; ++col)
            if ((row + col) % 2) {
                const ImVec2 q{a.x + static_cast<float>(col) * kSquare, a.y + static_cast<float>(row) * kSquare};
                dl->AddRectFilled(q, {std::min(q.x + kSquare, b.x), std::min(q.y + kSquare, b.y)}, c.bgRaised.u32());
            }
    if (const render::CachedTexture* t = ctx.textures->get(m_path); t && t->preview) dl->AddImage(ui::texture(t->preview), a, b);
    dl->AddRect({a.x - 1.0f, a.y - 1.0f}, {b.x + 1.0f, b.y + 1.0f}, c.borderControl.u32());
    drawFrames(dl);
    if (mode == kFrames && m_cuts && m_by == 0 && !ctx.playing) drawCuts(dl);
    dl->PopClipRect();
    dl->AddRect(min, max, c.borderControl.u32(), m.radiusInput);
}

void SlicerPanel::editFrames(bool hovered, vec2 mouse) {
    const ImGuiIO& io = ImGui::GetIO();
    assets::SpriteFrame* f = selected();
    if (f && m_part == kNothing && hovered) {
        float best = kReach * kReach;
        const auto consider = [&](int part, vec2 at) {
            if (const float d = distance2(toScreen(at), io.MousePos); d <= best) {
                best = d;
                m_hover = part;
            }
        };
        const vec2 half{static_cast<float>(f->width) * 0.5f, static_cast<float>(f->height) * 0.5f};
        for (int i = 0; i < 8; ++i) {
            const vec2 d = colliderHandleDirection(i);
            consider(i, corner(*f) + half + vec2{d.x * half.x, d.y * half.y});
        }
        consider(kPivot, pivotPixel(*f)); // last: it wins over a handle in the same place
    }
    const int under = hovered ? frameAt(mouse) : -1;
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_grab = mouse;
        m_change = nullptr;
        if (m_hover != kNothing) {
            m_part = m_hover;
        } else if (under >= 0) {
            m_frame = under;
            m_part = kMove;
        } else if (mouse.x >= 0.0f && mouse.y >= 0.0f && mouse.x < static_cast<float>(m_width) && mouse.y < static_cast<float>(m_height)) {
            m_frames.push_back({.x = static_cast<i32>(mouse.x), .y = static_cast<i32>(mouse.y), .pivot = kPivots[static_cast<usize>(m_pivot)], .name = {}, .shape = {}});
            m_frame = static_cast<int>(m_frames.size()) - 1;
            m_part = kNew;
        } else {
            m_frame = -1;
        }
        m_point = -1;
        if (const assets::SpriteFrame* now = selected()) m_start = *now;
        f = selected();
    }
    if (f && m_part != kNothing && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
        assets::SpriteFrame next = m_start;
        const char* change = "Move Sprite Frame";
        const auto px = [](float v, i32 lo, i32 hi) { return std::clamp(static_cast<i32>(std::lround(v)), lo, std::max(lo, hi)); };
        if (m_part == kMove) {
            next.x = px(static_cast<float>(m_start.x) + mouse.x - m_grab.x, 0, m_width - m_start.width);
            next.y = px(static_cast<float>(m_start.y) + mouse.y - m_grab.y, 0, m_height - m_start.height);
        } else if (m_part == kPivot) { // to half pixels, or anywhere with Ctrl
            const auto snapped = [&](float v) { return io.KeyCtrl ? v : std::round(v * 2.0f) * 0.5f; };
            const vec2 p{snapped(mouse.x - static_cast<float>(f->x)), snapped(mouse.y - static_cast<float>(f->y))};
            next.pivot = {p.x / static_cast<float>(f->width), 1.0f - p.y / static_cast<float>(f->height)};
            change = "Move Sprite Pivot";
        } else {
            i32 x0 = m_start.x, y0 = m_start.y, x1 = x0 + m_start.width, y1 = y0 + m_start.height;
            if (m_part == kNew) {
                const vec2 from{std::floor(m_grab.x), std::floor(m_grab.y)};
                x0 = px(std::min(from.x, std::floor(mouse.x)), 0, m_width - 1);
                y0 = px(std::min(from.y, std::floor(mouse.y)), 0, m_height - 1);
                x1 = px(std::max(from.x + 1.0f, std::ceil(mouse.x)), x0 + 1, m_width);
                y1 = px(std::max(from.y + 1.0f, std::ceil(mouse.y)), y0 + 1, m_height);
                change = "Add Sprite Frame";
            } else {
                const vec2 d = colliderHandleDirection(m_part); // the picture's y points down, and so does this one's
                if (d.x < 0.0f) x0 = px(mouse.x, 0, x1 - 1);
                if (d.x > 0.0f) x1 = px(mouse.x, x0 + 1, m_width);
                if (d.y < 0.0f) y0 = px(mouse.y, 0, y1 - 1);
                if (d.y > 0.0f) y1 = px(mouse.y, y0 + 1, m_height);
                change = "Resize Sprite Frame";
            }
            next.x = x0;
            next.y = y0;
            next.width = x1 - x0;
            next.height = y1 - y0;
            for (vec2& p : next.shape) p = p + corner(m_start) - corner(next); // the shape stays on the picture
        }
        m_change = next != m_start ? change : nullptr;
        *f = next;
    }
    const int part = m_part != kNothing ? m_part : m_hover;
    if (part >= 0 && part < 8)
        ImGui::SetMouseCursor(part >= 6                ? ImGuiMouseCursor_ResizeNS
                              : part >= 4              ? ImGuiMouseCursor_ResizeEW
                              : part == 0 || part == 2 ? ImGuiMouseCursor_ResizeNWSE
                                                       : ImGuiMouseCursor_ResizeNESW);
    else if (part == kMove || part == kPivot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
}

void SlicerPanel::editShape(bool hovered, vec2 mouse) {
    const ImGuiIO& io = ImGui::GetIO();
    assets::SpriteFrame* f = selected();
    int edge = -1;
    if (f && hovered && m_part == kNothing) {
        float best = kReach * kReach;
        for (usize i = 0; i < f->shape.size(); ++i)
            if (const float d = distance2(toScreen(corner(*f) + f->shape[i]), io.MousePos); d <= best) {
                best = d;
                m_hover = kCorner + static_cast<int>(i);
            }
        float away = 0.0f;
        const int nearest = nearestPolygonEdge(f->shape, mouse - corner(*f), away);
        if (m_hover == kNothing && nearest >= 0 && away * m_scale <= kReach) edge = nearest;
    }
    const auto snapped = [&](vec2 v) { return io.KeyCtrl ? v : vec2{std::round(v.x * 2.0f) * 0.5f, std::round(v.y * 2.0f) * 0.5f}; };
    if (edge >= 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { // a new corner, which the mouse has at once
        m_point = insertPolygonPoint(f->shape, edge, snapped(mouse - corner(*f)));
        m_part = kCorner + m_point;
        m_start = *f;
        m_grab = mouse;
        m_change = "Add Shape Corner";
    } else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_change = nullptr;
        m_point = -1;
        if (m_hover != kNothing) {
            m_part = m_hover;
            m_point = m_hover - kCorner;
            m_start = *f;
            m_grab = mouse;
        } else if (edge < 0) {
            m_frame = frameAt(mouse);
        }
    }
    if (f && m_part >= kCorner && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
        const usize i = static_cast<usize>(m_part - kCorner);
        const vec2 to = snapped(m_start.shape[i] + mouse - m_grab);
        if (to != f->shape[i]) {
            f->shape[i] = to;
            if (!m_change) m_change = "Move Shape Corner";
        }
    }
    if (m_part != kNothing || m_hover != kNothing) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    else if (edge >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
}

// Where Slice would cut, until it's pressed.
void SlicerPanel::drawCuts(ImDrawList* dl) const {
    const i32 w = std::max(1, static_cast<i32>(m_cell.x)), h = std::max(1, static_cast<i32>(m_cell.y));
    const i32 margin = static_cast<i32>(m_margin), spacing = static_cast<i32>(m_spacing);
    if (static_cast<float>(std::min(w, h)) * m_scale < 4.0f) return; // nothing to see
    const ImU32 color = colors().uiSelection.u32();
    const ImVec2 lo = dl->GetClipRectMin(), hi = dl->GetClipRectMax();
    for (i32 y = margin; y + h <= m_height - margin; y += h + spacing)
        for (i32 x = margin; x + w <= m_width - margin; x += w + spacing) {
            const ImVec2 a = toScreen({static_cast<float>(x), static_cast<float>(y)}), b = toScreen({static_cast<float>(x + w), static_cast<float>(y + h)});
            if (b.x >= lo.x && b.y >= lo.y && a.x <= hi.x && a.y <= hi.y) dl->AddRect(a, b, color);
        }
}

void SlicerPanel::drawFrames(ImDrawList* dl) const {
    const ThemeColors& c = colors();
    const auto outline = [&](const assets::SpriteFrame& f, ImU32 color, float thick) {
        std::vector<ImVec2> points;
        for (const vec2 p : f.shape) points.push_back(toScreen(corner(f) + p));
        dl->AddPolyline(points.data(), static_cast<int>(points.size()), color, thick, ImDrawFlags_Closed);
    };
    for (int i = 0; i < static_cast<int>(m_frames.size()); ++i) {
        const assets::SpriteFrame& f = m_frames[static_cast<usize>(i)];
        const ImVec2 a = toScreen(corner(f)), b = toScreen(corner(f) + vec2{static_cast<float>(f.width), static_cast<float>(f.height)});
        if (i != m_frame) dl->AddRect(a, b, c.gizmoCenter.withAlpha(0.6f).u32());
        // Its number, as scripts and animations count them, when there's room.
        const std::string number = std::to_string(i);
        const ImVec2 ts = ui::textSize(fonts().mono, metrics().fontCaption, number);
        if (i != m_frame && b.x - a.x > ts.x * 2.5f && b.y - a.y > ts.y * 2.5f) {
            dl->AddRectFilled({a.x + 1.0f, a.y + 1.0f}, {a.x + ts.x + 7.0f, a.y + ts.y + 3.0f}, c.bgWindow.withAlpha(0.75f).u32());
            ui::drawText(dl, fonts().mono, metrics().fontCaption, {a.x + 4.0f, a.y + 2.0f}, c.textPrimary.u32(), number);
        }
        if (mode == kShape && i != m_frame) outline(f, c.axisY.withAlpha(0.6f).u32(), 1.0f);
    }
    if (m_frame < 0 || m_frame >= static_cast<int>(m_frames.size())) return;
    const assets::SpriteFrame& f = m_frames[static_cast<usize>(m_frame)];
    const vec2 half{static_cast<float>(f.width) * 0.5f, static_cast<float>(f.height) * 0.5f};
    const ImU32 blue = c.uiSelection.u32();
    const int active = m_part != kNothing ? m_part : m_hover;
    dl->AddRect(toScreen(corner(f)), toScreen(corner(f) + half * 2.0f), blue, 0.0f, 2.0f);
    if (mode == kFrames) {
        for (int i = 0; i < 8; ++i) {
            const vec2 d = colliderHandleDirection(i);
            const ImVec2 at = toScreen(corner(f) + half + vec2{d.x * half.x, d.y * half.y});
            const float r = i < 4 ? 4.5f : 3.5f;
            dl->AddRectFilled({at.x - r, at.y - r}, {at.x + r, at.y + r}, i == active ? blue : c.uiHandleFill.u32(), 1.0f);
            dl->AddRect({at.x - r, at.y - r}, {at.x + r, at.y + r}, blue, 1.0f, 1.0f);
        }
        const ImVec2 p = toScreen(pivotPixel(f));
        dl->AddCircleFilled(p, 5.0f, active == kPivot ? blue : c.uiHandleFill.u32(), 16);
        dl->AddCircle(p, 5.0f, blue, 16, 2.0f);
        dl->AddCircleFilled(p, 1.5f, active == kPivot ? c.uiHandleFill.u32() : blue, 8);
    } else if (!f.shape.empty()) {
        const bool usable = !physics::convexPieces(f.shape).empty();
        outline(f, usable ? c.axisY.u32() : c.statusError.u32(), 2.0f);
        for (int i = 0; i < static_cast<int>(f.shape.size()); ++i) {
            const ImVec2 at = toScreen(corner(f) + f.shape[static_cast<usize>(i)]);
            const bool on = i == m_point || kCorner + i == active;
            dl->AddCircleFilled(at, 4.5f, on ? blue : c.uiHandleFill.u32(), 12);
            dl->AddCircle(at, 4.5f, blue, 12, 1.5f);
        }
    }
}

} // namespace ayana::editor
