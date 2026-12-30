#include "NodeCanvas.h"

#include "Fonts.h"
#include "Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace ayana::editor {

namespace {
constexpr float kWidth = 172.0f, kTitle = 26.0f, kRow = 20.0f, kLine = 18.0f, kPin = 4.5f;

ImVec2 operator+(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }
ImVec2 operator-(ImVec2 a, ImVec2 b) { return {a.x - b.x, a.y - b.y}; }
ImVec2 operator*(ImVec2 a, float s) { return {a.x * s, a.y * s}; }

float top(const NodeCanvas::Box& box) { return kTitle + (box.line.empty() ? 0.0f : kLine) + 4.0f; } // of the first pin's row
ImVec2 pinAt(const NodeCanvas::Box& box, int pin, bool output) {
    if (box.low) return box.at + ImVec2(output ? kWidth : 0.0f, kTitle * 0.5f);
    return box.at + ImVec2(output ? kWidth : 0.0f, top(box) + (static_cast<float>(pin) + 0.5f) * kRow);
}
} // namespace

ImVec2 NodeCanvas::sizeOf(const Box& box) {
    if (box.low) return {kWidth, top(box)};
    const usize rows = std::max(box.inputs.size(), box.outputs.size());
    return {kWidth, top(box) + static_cast<float>(rows) * kRow + (rows ? 4.0f : 0.0f)};
}

NodeCanvas::Happened NodeCanvas::draw(const char* id, ImVec2 size, std::span<const Box> given, std::span<const Wire> wires, const char* debugName) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    Happened happened;
    std::erase_if(selected, [&](int s) { return std::ranges::find(given, s, &Box::id) == given.end(); });
    std::vector<Box> boxes(given.begin(), given.end());
    for (Box& b : boxes)
        if (m_moving && selected.contains(b.id)) b.at = b.at + m_by;
    const auto find = [&](int which) -> const Box* {
        const auto it = std::ranges::find(boxes, which, &Box::id);
        return it == boxes.end() ? nullptr : &*it;
    };

    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bgInput.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, m.radiusButton);
    ImGui::BeginChild(id, {std::max(size.x, 60.0f), std::max(size.y, 60.0f)}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 lo = ImGui::GetWindowPos(), room = ImGui::GetWindowSize(), hi = lo + room;
    if (m_fit && room.x > 80.0f) {
        ImVec2 low{FLT_MAX, FLT_MAX}, high{-FLT_MAX, -FLT_MAX};
        for (const Box& b : boxes) {
            const ImVec2 end = b.at + sizeOf(b);
            low = {std::min(low.x, b.at.x), std::min(low.y, b.at.y)};
            high = {std::max(high.x, end.x), std::max(high.y, end.y)};
        }
        if (boxes.empty()) low = high = {};
        const ImVec2 all = high - low;
        m_zoom = std::clamp(std::min((room.x - 40.0f) / std::max(all.x, 1.0f), (room.y - 90.0f) / std::max(all.y, 1.0f)), m_least, 1.0f);
        m_pan = (low + high) * 0.5f - ImVec2(0.0f, 14.0f / m_zoom); // the buttons are over the top
        if (all.x * m_zoom > room.x - 39.0f) m_pan.x = low.x + (room.x * 0.5f - 20.0f) / m_zoom;
        if (all.y * m_zoom > room.y - 89.0f) m_pan.y = low.y + (room.y * 0.5f - 59.0f) / m_zoom;
        m_fit = room.x != m_room.x || room.y != m_room.y; // again while the panel is still getting its size
    }
    m_room = room;
    if (const Box* b = m_show ? find(m_show) : nullptr) {
        // No further than it takes to see all of it.
        const ImVec2 half = sizeOf(*b) * 0.5f, off = b->at + half - m_pan;
        const float x = std::max(room.x * 0.5f / m_zoom - half.x - 14.0f, 0.0f), y = std::max(room.y * 0.5f / m_zoom - half.y - 14.0f, 0.0f);
        m_pan = m_pan + off - ImVec2(std::clamp(off.x, -x, x), std::clamp(off.y, -y, y));
    }
    m_show = 0;
    const auto screen = [&](ImVec2 p) { return lo + room * 0.5f + (p - m_pan) * m_zoom; };
    const auto world = [&](ImVec2 p) { return m_pan + (p - lo - room * 0.5f) * (1.0f / m_zoom); };

    // Dots, for the eye.
    if (const float step = 24.0f * m_zoom; step >= 9.0f) {
        const ImVec2 o = screen({0.0f, 0.0f});
        for (float x = lo.x + std::fmod(std::fmod(o.x - lo.x, step) + step, step); x < hi.x; x += step)
            for (float y = lo.y + std::fmod(std::fmod(o.y - lo.y, step) + step, step); y < hi.y; y += step) dl->AddRectFilled({x, y}, {x + 1.0f, y + 1.0f}, c.borderPanel.u32());
    }

    // The canvas itself: drags the view, or with Shift selects an area; zooms at the mouse.
    ImGui::SetCursorScreenPos(lo);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##canvas", room, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    ui::debugRect(debugName);
    const bool over = ImGui::IsItemHovered();
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        if (io.KeyShift) m_area = world(io.MousePos);
        else selected.clear();
    }
    if (m_area) {
        const ImVec2 now = world(io.MousePos), a{std::min(m_area->x, now.x), std::min(m_area->y, now.y)}, b{std::max(m_area->x, now.x), std::max(m_area->y, now.y)};
        for (const Box& box : boxes) {
            const ImVec2 end = box.at + sizeOf(box);
            if (box.at.x < b.x && end.x > a.x && box.at.y < b.y && end.y > a.y) selected.insert(box.id);
        }
        dl->AddRectFilled(screen(a), screen(b), c.brand.withAlpha(0.12f).u32());
        dl->AddRect(screen(a), screen(b), c.brand.u32());
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_area.reset();
    } else if (ImGui::IsItemActive()) {
        for (const ImGuiMouseButton b : {ImGuiMouseButton_Left, ImGuiMouseButton_Right, ImGuiMouseButton_Middle})
            if (ImGui::IsMouseDragging(b, 3.0f)) {
                m_pan = m_pan - io.MouseDelta * (1.0f / m_zoom);
                break;
            }
    }
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && io.MouseWheel != 0.0f) {
        const ImVec2 under = world(io.MousePos);
        m_zoom = std::clamp(m_zoom * std::pow(1.12f, io.MouseWheel), 0.2f, 2.0f);
        m_pan = m_pan + (under - world(io.MousePos));
    }
    const auto menuHere = [&] { return ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Right, 4.0f); };
    if (over && menuHere()) {
        selected.clear();
        happened.menu = world(io.MousePos);
    }

    // --- Wires ---
    const auto wire = [&](ImVec2 a, ImVec2 b, ImU32 color, float thick) {
        const float reach = std::clamp(std::fabs(b.x - a.x) * 0.5f, 24.0f * m_zoom, 90.0f * m_zoom);
        dl->AddBezierCubic(a, {a.x + reach, a.y}, {b.x - reach, b.y}, b, color, thick);
    };
    for (const Wire& w : wires) {
        const Box *from = find(w.from), *to = find(w.to);
        if (!from || !to || static_cast<usize>(w.output) >= from->outputs.size() || (m_pull && m_pull->was == w)) continue;
        const bool lit = selected.contains(w.from) || selected.contains(w.to);
        const Color& color = w.live ? c.statusOk : from->outputs[static_cast<usize>(w.output)].color;
        wire(screen(pinAt(*from, w.output, true)), screen(pinAt(*to, w.input, false)), color.withAlpha(lit || w.live ? 1.0f : 0.6f).u32(), (lit || w.live ? 2.5f : 1.75f) * std::max(m_zoom, 0.6f));
    }

    // --- Boxes ---
    struct Under {
        int node = 0, pin = 0;
    };
    std::optional<Under> under; // the pin the pulled wire would go to
    const bool canvasHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    for (const Box& b : boxes) {
        const ImVec2 whole = sizeOf(b), a = screen(b.at), z = screen(b.at + whole);
        const auto at = [&](float x, float y) { return a + ImVec2(x, y) * m_zoom; };
        ImGui::PushID(b.id);
        ImGui::SetCursorScreenPos(a);
        ImGui::SetNextItemAllowOverlap();
        ImGui::InvisibleButton("##box", z - a, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        ui::debugRect(std::format("{}.box.{}", debugName, b.id), a, screen(b.at + ImVec2(kWidth, kTitle)));
        const bool chosen = selected.contains(b.id), hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            const bool more = io.KeyShift || io.KeyCtrl || io.KeySuper;
            if (more && chosen) selected.erase(b.id);
            else {
                if (!more && !chosen) selected.clear();
                selected.insert(b.id);
            }
        }
        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) happened.opened = b.id;
        if (hovered && menuHere()) happened.menu = world(io.MousePos);
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f)) m_moving = true;
        if (hovered && !b.tip.empty() && !m_moving && !m_pull && io.MousePos.y < a.y + kTitle * m_zoom && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", b.tip.c_str());

        const float round = m.radiusButton;
        dl->AddRectFilled(a, z, c.bgPanel.u32(), round);
        dl->AddRectFilled(a, screen(b.at + ImVec2(kWidth, kTitle)), (hovered || chosen ? c.buttonHover : c.button).u32(), round, ImDrawFlags_RoundTopLeft | ImDrawFlags_RoundTopRight);
        dl->AddRectFilled(a + ImVec2(round, 0.0f), {z.x - round, a.y + std::max(2.0f * m_zoom, 1.0f)}, b.accent.u32());
        dl->AddRect(a, z, (b.wrong ? c.statusError : b.live ? c.statusOk : chosen ? c.brand : c.buttonBorder).u32(), round, chosen || b.wrong || b.live ? 2.0f : 1.0f);
        dl->PushClipRect(a, z, true);
        ui::drawText(dl, fonts().semibold, m.fontUi * m_zoom, at(10.0f, 5.0f), c.textPrimary.u32(), b.title);
        if (!b.line.empty() && m_zoom > 0.45f) ui::drawText(dl, fonts().regular, m.fontCaption * m_zoom, at(10.0f, kTitle + 3.0f), c.textSecondary.u32(), b.line);
        if (m_zoom > 0.45f) {
            const float fs = m.fontCaption * m_zoom, lift = fs * 0.62f;
            for (usize i = 0; i < b.outputs.size(); ++i) {
                const float w = ui::textSize(fonts().regular, fs, b.outputs[i].label).x;
                const ImVec2 p = screen(pinAt(b, static_cast<int>(i), true));
                ui::drawText(dl, fonts().regular, fs, {p.x - 11.0f * m_zoom - w, p.y - lift}, c.textSecondary.u32(), b.outputs[i].label);
            }
            for (usize i = 0; i < b.inputs.size(); ++i) {
                const ImVec2 p = screen(pinAt(b, static_cast<int>(i), false));
                const float w = ui::textSize(fonts().regular, fs, b.inputs[i].label).x;
                ui::drawText(dl, fonts().regular, fs, {p.x + 11.0f * m_zoom, p.y - lift}, c.textSecondary.u32(), b.inputs[i].label);
                if (!b.inputs[i].wired && !b.inputs[i].value.empty()) ui::drawText(dl, fonts().mono, fs, {p.x + 17.0f * m_zoom + w, p.y - lift}, c.textMuted.u32(), b.inputs[i].value);
            }
        }
        dl->PopClipRect();

        const auto pin = [&](int i, bool output) {
            const Pin& what = (output ? b.outputs : b.inputs)[static_cast<usize>(i)];
            const ImVec2 p = screen(pinAt(b, i, output));
            const float r = std::max(9.0f * m_zoom, 7.0f);
            ImGui::PushID(output ? i + 1000 : i);
            ImGui::SetCursorScreenPos(p - ImVec2(r, r));
            ImGui::InvisibleButton("##pin", {r * 2.0f, r * 2.0f});
            ui::debugRect(std::format("{}.{}.{}.{}", debugName, output ? "out" : "in", b.id, i));
            bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
            if (ImGui::IsItemActivated()) {
                m_pull = Pull{b.id, i, output, {}, what.step};
                if (!output) // a wire that's there is taken by its end
                    if (const auto w = std::ranges::find_if(wires, [&](const Wire& e) { return e.to == b.id && e.input == i; }); w != wires.end()) m_pull = Pull{w->from, w->output, true, *w, what.step};
            }
            // A pulled wire can be let go anywhere on the pin's row.
            if (m_pull && m_pull->output != output && m_pull->step == what.step && m_pull->node != b.id && canvasHovered) {
                const ImVec2 from = output ? ImVec2(p.x - kWidth * 0.5f * m_zoom, p.y - kRow * 0.5f * m_zoom) : ImVec2(p.x - r, p.y - kRow * 0.5f * m_zoom);
                if (ImGui::IsMouseHoveringRect(from, from + ImVec2(kWidth * 0.5f * m_zoom + r, kRow * m_zoom))) {
                    under = Under{b.id, i};
                    hot = true;
                }
            }
            const float dot = std::max(kPin * m_zoom, 2.5f) + (hot ? 1.5f : 0.0f);
            const ImU32 inside = (output || what.wired ? what.color : c.bgInput).u32();
            if (what.step) {
                const ImVec2 a0{p.x - dot * 0.85f, p.y - dot * 1.1f}, a1{p.x + dot * 1.15f, p.y}, a2{p.x - dot * 0.85f, p.y + dot * 1.1f};
                dl->AddTriangleFilled(a0, a1, a2, inside);
                dl->AddTriangle(a0, a1, a2, what.color.u32(), 1.5f);
            } else {
                dl->AddCircleFilled(p, dot, inside);
                dl->AddCircle(p, dot, what.color.u32(), 0, 1.5f);
            }
            ImGui::PopID();
        };
        for (usize i = 0; i < b.inputs.size(); ++i) pin(static_cast<int>(i), false);
        for (usize i = 0; i < b.outputs.size(); ++i) pin(static_cast<int>(i), true);
        if (b.stop) {
            dl->AddCircleFilled(a, std::max(6.0f * m_zoom, 4.0f), c.statusError.u32());
            dl->AddCircle(a, std::max(6.0f * m_zoom, 4.0f), c.bgInput.u32(), 0, 1.5f);
            ui::debugRect(std::format("{}.stop.{}", debugName, b.id), a - ImVec2(4.0f, 4.0f), a + ImVec2(4.0f, 4.0f));
        }
        ImGui::PopID();
    }

    // What values are now: over everything, beside the pin they come from.
    for (const Box& b : boxes)
        for (usize i = 0; i < b.outputs.size() && m_zoom > 0.45f; ++i) {
            const std::string& shows = b.outputs[i].shows;
            if (shows.empty()) continue;
            const float fs = m.fontCaption * m_zoom;
            const ImVec2 p = screen(pinAt(b, static_cast<int>(i), true)) + ImVec2(9.0f, -8.0f) * m_zoom, text = ui::textSize(fonts().mono, fs, shows), z = p + text + ImVec2(8.0f, 3.0f) * m_zoom;
            dl->AddRectFilled(p, z, c.bgPanel.u32(), m.radiusButton * 0.5f);
            dl->AddRect(p, z, c.statusOk.u32(), m.radiusButton * 0.5f);
            ui::drawText(dl, fonts().mono, fs, p + ImVec2(4.0f, 1.5f) * m_zoom, c.textPrimary.u32(), shows);
            ui::debugRect(std::format("{}.shows.{}.{}", debugName, b.id, i), p, z);
        }

    if (mark && m_moving) dl->AddLine(screen(mark->first), screen(mark->second), c.brand.u32(), 3.0f);
    if (m_moving) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_by = m_by + io.MouseDelta * (1.0f / m_zoom);
        else {
            happened.moved.assign(selected.begin(), selected.end());
            happened.by = m_by;
            m_by = {};
            m_moving = false;
        }
    }
    if (m_pull) {
        const Box* from = find(m_pull->node);
        if (!from || static_cast<usize>(m_pull->pin) >= (m_pull->output ? from->outputs : from->inputs).size()) m_pull.reset();
        else {
            const ImVec2 p = screen(pinAt(*from, m_pull->pin, m_pull->output));
            const ImU32 color = (under ? c.brand : c.textMuted).u32();
            if (m_pull->output) wire(p, io.MousePos, color, 2.0f);
            else wire(io.MousePos, p, color, 2.0f);
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                if (under) {
                    const Wire made = m_pull->output ? Wire{m_pull->node, m_pull->pin, under->node, under->pin} : Wire{under->node, under->pin, m_pull->node, m_pull->pin};
                    if (m_pull->was != made) { // else it's where it was
                        happened.unplugged = m_pull->was;
                        happened.wired = made;
                    }
                } else if (m_pull->was) happened.unplugged = m_pull->was;
                else if (canvasHovered && ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left, 6.0f)) happened.loose = Loose{m_pull->node, m_pull->pin, m_pull->output, world(io.MousePos)};
                m_pull.reset();
            }
        }
    }
    ImGui::EndChild();
    return happened;
}

} // namespace ayana::editor
