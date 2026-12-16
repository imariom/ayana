#include "Timeline.h"

#include "Fonts.h"
#include "Theme.h"
#include "Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <string>

namespace ayana::editor {

namespace {
constexpr float kRuler = 18.0f, kBlocks = 40.0f, kMarkers = 20.0f;
constexpr float kEdgeReach = 5.0f;
} // namespace

float Timeline::height() { return kRuler + kBlocks + kMarkers + ImGui::GetStyle().ScrollbarSize + 2.0f; }

Timeline::Action Timeline::draw(const char* id, const View& view) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    Action action;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bgInput.vec4());
    ImGui::BeginChild(id, {0.0f, height()}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float room = ImGui::GetContentRegionAvail().x;
    const i32 frames = std::max(1, view.length);
    if (m_drag == Part::None) m_frameWidth = std::clamp((room - 24.0f) / static_cast<float>(frames), 16.0f, 44.0f);
    const float w = m_frameWidth;
    // A clip longer than the panel: go along with the playhead when it moves to another frame (playing, the buttons), but
    // leave the view alone otherwise, so it can be scrolled away.
    if (const int frame = static_cast<int>(view.playhead); frame != m_shownFrame) {
        m_shownFrame = frame;
        const float head = view.playhead * w, scroll = ImGui::GetScrollX(), wide = ImGui::GetWindowSize().x;
        if (m_drag == Part::None && (head < scroll + 8.0f || head > scroll + wide - w - 8.0f))
            ImGui::SetScrollX(std::max(0.0f, head - wide * 0.25f));
    }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float blocksY = p.y + kRuler, markersY = blocksY + kBlocks, bottom = markersY + kMarkers;
    ImGui::InvisibleButton("##area", {std::max(room, w * static_cast<float>(frames) + 24.0f), kRuler + kBlocks + kMarkers});
    const bool hovered = ImGui::IsItemHovered(), pressed = ImGui::IsItemActivated(), active = ImGui::IsItemActive();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const auto x = [&](float frame) { return p.x + frame * w; };
    const float at = ImGui::IsMousePosValid(&mouse) ? (mouse.x - p.x) / w : 0.0f;

    // What's under the mouse: the nearer of two neighbors' edges, then blocks, then markers.
    Part part = Part::None;
    int under = -1;
    if (hovered && m_drag == Part::None) {
        if (mouse.y < blocksY) {
            part = Part::Playhead;
        } else if (mouse.y < markersY) {
            for (usize i = 0; i < view.blocks.size(); ++i) {
                const float a = x(static_cast<float>(view.blocks[i].start)), b = a + w * static_cast<float>(view.blocks[i].length);
                if (std::abs(mouse.x - b) <= kEdgeReach) part = Part::Edge;
                else if (part != Part::Edge && mouse.x >= a && mouse.x < b) part = Part::Block;
                else continue;
                under = static_cast<int>(i);
                if (part == Part::Edge) break;
            }
        } else {
            for (usize i = 0; i < view.markers.size(); ++i) // the last one is on top
                if (std::abs(mouse.x - x(static_cast<float>(view.markers[i].at) + 0.5f)) <= std::max(6.0f, w * 0.5f)) {
                    part = Part::Marker;
                    under = static_cast<int>(i);
                }
            if (part == Part::None && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && at < static_cast<float>(frames))
                action = {Action::AddMarker, Part::Marker, -1, at};
        }
    }
    if (part == Part::Edge || m_drag == Part::Edge) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (pressed) {
        m_drag = part;
        m_moved = false;
        if (part == Part::None) select(Part::None, -1);
        else {
            if (part != Part::Playhead) select(part == Part::Edge ? Part::Block : part, under);
            action = {Action::Press, part, under, at};
        }
    } else if (m_drag != Part::None) {
        const Part dragged = m_drag;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { // ImGui lets go of the item itself, so `active` is false already
            action = {Action::Cancel, dragged, -1, at};
            m_drag = Part::None;
        } else {
            m_moved = m_moved || dragged == Part::Playhead || ImGui::IsMouseDragging(ImGuiMouseButton_Left);
            if (!active) m_drag = Part::None;
            if (m_moved) action = {active ? Action::Drag : Action::Done, dragged, -1, at};
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float left = ImGui::GetWindowPos().x, right = left + ImGui::GetWindowSize().x;
    const auto shown = [&](float a, float b) { return b >= left && a <= right; };
    // The ruler: a tick for each frame, numbers where they fit.
    const i32 every = w >= 26.0f ? 1 : 2;
    const i32 step = frames >= 100 ? every * 5 : every;
    for (i32 f = 0; f <= frames; ++f) {
        const float fx = IM_ROUND(x(static_cast<float>(f))) + 0.5f;
        if (!shown(fx, fx + w)) continue;
        const bool numbered = f % step == 0 && f < frames;
        dl->AddLine({fx, blocksY - (numbered ? 8.0f : 4.0f)}, {fx, blocksY}, c.borderControl.u32());
        if (numbered) ui::drawText(dl, fonts().mono, m.fontCaption - 1.0f, {fx + 3.0f, p.y + 2.0f}, c.textFaint.u32(), std::to_string(f));
    }
    for (usize i = 0; i < view.blocks.size(); ++i) {
        const ImVec2 a{x(static_cast<float>(view.blocks[i].start)) + 1.0f, blocksY + 1.0f};
        const ImVec2 b{a.x + w * static_cast<float>(view.blocks[i].length) - 2.0f, markersY - 1.0f};
        ui::debugRect(std::format("timeline.block.{}", i), a, b);
        if (!shown(a.x, b.x)) continue;
        const bool over = part == Part::Block && under == static_cast<int>(i);
        dl->AddRectFilled(a, b, over ? c.bgHover.u32() : c.bgRaised.u32(), m.radiusSmall);
        if (view.drawBlock) {
            dl->PushClipRect(a, b, true);
            view.drawBlock(dl, i, a, b);
            dl->PopClipRect();
        }
        const bool on = selected == Part::Block && item == static_cast<int>(i);
        dl->AddRect(a, b, on ? c.uiSelection.u32() : c.borderControl.u32(), m.radiusSmall, on ? 2.0f : 1.0f);
        // A held frame's end, to show that it can be dragged.
        if (part == Part::Edge && under == static_cast<int>(i)) dl->AddLine({b.x, a.y + 4.0f}, {b.x, b.y - 4.0f}, c.uiSelection.u32(), 3.0f);
    }
    dl->AddLine({left, markersY + 0.5f}, {right, markersY + 0.5f}, c.borderControl.u32());
    for (usize i = 0; i < view.markers.size(); ++i) {
        const Marker& marker = view.markers[i];
        const ImVec2 at0{x(static_cast<float>(marker.at) + 0.5f), (markersY + bottom) * 0.5f};
        ui::debugRect(std::format("timeline.marker.{}", i), {at0.x - 5.0f, at0.y - 5.0f}, {at0.x + 5.0f, at0.y + 5.0f});
        const bool on = selected == Part::Marker && item == static_cast<int>(i);
        const bool over = part == Part::Marker && under == static_cast<int>(i);
        const ImVec2 diamond[4] = {{at0.x, at0.y - 5.0f}, {at0.x + 5.0f, at0.y}, {at0.x, at0.y + 5.0f}, {at0.x - 5.0f, at0.y}};
        dl->AddConvexPolyFilled(diamond, 4, on ? c.uiSelection.u32() : over ? c.textPrimary.u32() : c.statusWarning.u32());
        float end = right; // its name, up to the next one
        for (const Marker& other : view.markers)
            if (other.at > marker.at) end = std::min(end, x(static_cast<float>(other.at) + 0.5f) - 7.0f);
        dl->PushClipRect({at0.x, markersY}, {std::max(at0.x, end), bottom}, true);
        ui::drawText(dl, fonts().regular, m.fontCaption, {at0.x + 8.0f, at0.y - m.fontCaption * 0.5f - 1.0f}, c.textSecondary.u32(), marker.name);
        dl->PopClipRect();
        if (over) ImGui::SetTooltip("%.*s", static_cast<int>(marker.name.size()), marker.name.data());
    }
    const float hx = IM_ROUND(x(view.playhead)) + 0.5f;
    dl->AddLine({hx, p.y + 6.0f}, {hx, bottom}, c.textPrimary.u32(), 1.0f);
    dl->AddTriangleFilled({hx - 5.0f, p.y + 1.0f}, {hx + 5.0f, p.y + 1.0f}, {hx, p.y + 8.0f}, c.textPrimary.u32());
    ui::debugRect("timeline.view", {left, p.y}, {right, bottom});
    ui::debugRect("timeline.playhead", {hx, p.y}, {hx, bottom});
    ui::debugRect("timeline.ruler", p, {x(static_cast<float>(frames)), blocksY});
    ui::debugRect("timeline.markers", {p.x, markersY}, {x(static_cast<float>(frames)), bottom});
    ImGui::EndChild();
    ImGui::PopStyleColor();
    return action;
}

} // namespace ayana::editor
