#include "app/FirstSteps.h"

#include "app/EditorContext.h"
#include "app/Fonts.h"
#include "app/Icons.h"
#include "app/Theme.h"
#include "app/Widgets.h"

#include <ayana/platform/Input.h>
#include <ayana/render/Camera.h>
#include <ayana/render/Camera2D.h>

#include <imgui_internal.h>

#include <bit>
#include <format>
#include <string>

namespace ayana::editor {

void FirstSteps::done(EditorContext& ctx, Step step) {
    if (ctx.firstSteps >= 0) ctx.firstSteps |= 1 << step;
}

void FirstSteps::update(EditorContext& ctx) {
    if (ctx.firstSteps < 0) return;
    // Turned, flown, panned or zoomed by hand: a scene that opens moves the view too, wherever the mouse is.
    const math::vec3 eye = ctx.camera->position, looks = ctx.camera->forward();
    const math::vec3 pan{ctx.camera2D->position.x, ctx.camera2D->position.y, ctx.camera2D->zoom};
    const bool byHand = ctx.flying || (ctx.viewportHovered && (ctx.input->wheelY() != 0.0f || ctx.input->fingersMoved() || ctx.input->pinch() != 1.0f));
    if (byHand && (ctx.is2D() ? pan != m_pan : eye != m_eye || looks != m_looks)) done(ctx, Look);
    m_eye = eye;
    m_looks = looks;
    m_pan = pan;

    if (ctx.playing) {
        done(ctx, Play);
        m_object = scene::kNoEntity; // what the game moves doesn't count
        return;
    }
    const scene::EntityId object = ctx.scene->exists(ctx.selected) ? ctx.selected : scene::kNoEntity;
    if (object == scene::kNoEntity) {
        m_object = object;
        return;
    }
    done(ctx, Select);
    const math::vec3 place = ctx.scene->transform(object).position;
    if (object == m_object && place != m_place) done(ctx, Move);
    m_object = object;
    m_place = place;
}

void FirstSteps::draw(EditorContext& ctx, ImVec2 min, ImVec2 max, float above) {
    if (ctx.firstSteps < 0) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const bool all = (ctx.firstSteps & kAll) == kAll;
    const float width = 264.0f, pad = 12.0f, row = 22.0f, mark = 22.0f;
    const auto keys = [](const char* shortcut) {
        const std::string k = ui::menuShortcut(shortcut);
        return k.empty() ? std::string() : std::format(" ({})", k);
    };
    const std::string hints[Count] = {
        ctx.is2D() ? "Drag with the right button to move the view, and scroll to zoom."
        : ctx.navigation == render::NavigationStyle::Blender
            ? "Hold the middle button and drag to turn. Add Shift to slide, and scroll to zoom."
                   : "Hold the right button and drag to turn. Add W, A, S and D to fly.",
        "Click one in the Scene view, or its name in the Hierarchy.",
        std::format("Pick the Move tool{}, then drag one of its arrows.", keys("W")),
        std::format("Press Play at the top{}. Press Stop to come back.", keys("Mod+P")),
        std::format("File > Save{} keeps the scene.", keys("Mod+S")),
    };
    static constexpr const char* kNames[Count] = {"Look around", "Select an object", "Move it", "Play the game", "Save"};
    int next = 0;
    while (next < Count && (ctx.firstSteps >> next & 1)) ++next;
    const std::string hint = all ? "The ? on a component says what it's for, and Help has the documentation." : hints[next];

    ImFont* font = fonts().regular;
    const float wrap = width - pad * 2.0f - (all ? 0.0f : mark);
    const float hintH = font->CalcTextSizeA(m.fontCaption, FLT_MAX, wrap, hint.c_str()).y;
    const float height = pad + row + 4.0f + row * static_cast<float>(Count) + hintH + 6.0f + (all ? m.fieldHeight + 10.0f : 0.0f) + pad - 4.0f;
    const ImVec2 p{IM_ROUND(max.x - 12.0f - width), IM_ROUND(max.y - 12.0f - above - height)}, q{p.x + width, p.y + height};
    if (p.x < min.x + 60.0f || p.y < min.y + 60.0f) return; // a small view has no room for it beside its tools

    ImGui::PushID("firstSteps");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetCursorScreenPos(p);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##card", {width, height}); // a click on the card isn't one on the scene
    ui::debugRect("steps.card");
    dl->AddRectFilled(p, q, c.bgPanel.u32(), m.radiusCard);
    dl->AddRect(p, q, c.borderControl.u32(), m.radiusCard);

    float y = p.y + pad;
    const auto line = [&](ImFont* f, float size, float x, ImU32 color, std::string_view text) {
        ui::drawText(dl, f, size, {IM_ROUND(x), IM_ROUND(y + (row - ui::textSize(f, size, text).y) * 0.5f)}, color, text);
    };
    line(fonts().semibold, m.fontUi, p.x + pad, c.textPrimary.u32(), all ? "That's the basics" : "First steps");
    const std::string count = std::format("{} of {}", std::popcount(static_cast<unsigned>(ctx.firstSteps & kAll)), static_cast<int>(Count));
    line(font, m.fontCaption, q.x - pad - m.iconButton - 2.0f - ui::textSize(font, m.fontCaption, count).x, c.textMuted.u32(), count);
    ImGui::SetCursorScreenPos({q.x - pad - m.iconButton + 6.0f, IM_ROUND(y + (row - m.iconButton) * 0.5f)});
    const bool close = ui::iconButton("##close", icons::kX, m.iconButton, "Close (Help > First Steps brings it back)");
    ui::debugRect("steps.close");
    y += row + 4.0f;

    const auto drawHint = [&](float x) {
        dl->AddText(font, m.fontCaption, {IM_ROUND(x), IM_ROUND(y)}, c.textSecondary.u32(), hint.c_str(), nullptr, wrap);
        y += hintH + 6.0f;
    };
    for (int i = 0; i < Count; ++i) {
        const bool ticked = ctx.firstSteps >> i & 1;
        const float cy = y + row * 0.5f;
        ui::drawIcon(dl, ticked ? icons::kCheck : icons::kCircle, {p.x + pad + m.iconSize * 0.5f, cy}, ticked ? m.iconSize : m.iconSize - 3.0f,
                     (ticked ? c.statusOk : i == next ? c.accentText : c.textMuted).u32());
        line(i == next ? fonts().semibold : font, m.fontUi, p.x + pad + mark, (ticked ? c.textMuted : i == next ? c.textPrimary : c.textSecondary).u32(), kNames[i]);
        y += row;
        if (i == next) drawHint(p.x + pad + mark);
    }
    bool finish = false;
    if (all) {
        y += 2.0f;
        drawHint(p.x + pad);
        ImGui::SetCursorScreenPos({p.x + pad, y});
        finish = ui::secondaryButton("##done", nullptr, "Done", {width - pad * 2.0f, m.fieldHeight + 2.0f});
        ui::debugRect("steps.done");
    }
    ImGui::PopID();
    if (close || finish) ctx.firstSteps = kClosed;
}

} // namespace ayana::editor
