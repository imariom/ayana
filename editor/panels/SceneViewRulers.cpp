// The 2D Scene view's rulers (TODO 1.9, D-220): world units along the top and left edges.
#include "SceneViewPanel.h"

#include "../app/Fonts.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace ayana::editor {

RulerSteps rulerSteps(float pointsPerUnit, float pixelsPerUnit) {
    constexpr float kLabelRoom = 46.0f, kTickRoom = 5.0f; // points between two of them
    if (!(pointsPerUnit > 0.0f) || !std::isfinite(pointsPerUnit)) return {1.0e9f, 1.0e9f};
    const auto fits = [&](float step, float room) { return step * pointsPerUnit >= room; };
    // A label every 0.25, 0.5, 1, 2, 5, 10, 20, 50 ... units.
    float label = 0.25f;
    if (!fits(label, kLabelRoom)) label = 0.5f;
    for (float decade = 1.0f; !fits(label, kLabelRoom) && decade < 1.0e9f; decade *= 10.0f)
        for (const float step : {1.0f, 2.0f, 5.0f})
            if (!fits(label, kLabelRoom)) label = step * decade;
    // Between them a tick for each of the art's pixels if there's room, else for a round part: whole units, or half of one.
    if (const float pixel = 1.0f / std::max(1.0f, pixelsPerUnit); pixel < label && fits(pixel, kTickRoom)) return {label, pixel};
    for (const float parts : {10.0f, 5.0f, 2.0f}) {
        const float tick = label / parts;
        const bool round = label > 1.0f ? tick == std::floor(tick) : parts == 2.0f;
        if (round && fits(tick, kTickRoom)) return {label, tick};
    }
    return {label, label};
}

ImVec2 SceneViewPanel::rulerSize(const EditorContext& ctx) const {
    return ctx.is2D() && ctx.showRulers ? ImVec2{36.0f, 20.0f} : ImVec2{0.0f, 0.0f};
}

void SceneViewPanel::drawRulers(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ImVec2 size = rulerSize(ctx);
    if (size.x <= 0.0f || max.x - min.x < size.x * 2.0f || max.y - min.y < size.y * 2.0f) return;
    const ThemeColors& c = colors();
    const render::Camera2D& cam = *ctx.camera2D;
    const math::vec2 view{max.x - min.x, max.y - min.y};
    const float unit = cam.screenPixelsPerUnit(ctx.framebufferScale) / ctx.framebufferScale;
    const RulerSteps steps = rulerSteps(unit, cam.pixelsPerUnit);
    const ImVec2 inner{min.x + size.x, min.y + size.y};
    const ImU32 back = c.bgPanel.withAlpha(0.94f).u32(), edge = c.borderControl.u32();
    const ImU32 tick = c.textFaint.withAlpha(0.6f).u32(), text = c.textMuted.u32();
    ImFont* mono = fonts().mono;
    const float fs = metrics().fontMono - 1.5f;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    dl->AddRectFilled(min, {max.x, inner.y}, back);
    dl->AddRectFilled({min.x, inner.y}, {inner.x, max.y}, back, metrics().radiusPanel - 1.0f, ImDrawFlags_RoundBottomLeft);

    const math::vec2 topLeft = cam.screenToWorld({0.0f, 0.0f}, view, ctx.framebufferScale);
    const math::vec2 bottomRight = cam.screenToWorld(view, view, ctx.framebufferScale);
    // Calls fn(value, isLabel) for each tick from lo to hi.
    const auto each = [&](float lo, float hi, const auto& fn) {
        const double from = std::ceil(double{lo} / steps.tick), to = std::floor(double{hi} / steps.tick);
        if (!(to - from < 20000.0)) return;
        for (double i = from; i <= to; i += 1.0) {
            const double v = i * steps.tick, labels = v / steps.label;
            if (std::abs(labels - std::round(labels)) > 1.0e-3) fn(static_cast<float>(v), false);
        }
        for (double i = std::ceil(double{lo} / steps.label), end = std::floor(double{hi} / steps.label); i <= end; i += 1.0)
            fn(static_cast<float>(i * steps.label), true);
    };
    const auto name = [](float v) { return std::format("{:g}", v == 0.0f ? 0.0f : v); }; // no "-0"
    dl->PushClipRect({inner.x, min.y}, {max.x, inner.y}, true);
    each(topLeft.x - steps.label, bottomRight.x, [&](float v, bool label) {
        const float x = IM_ROUND(min.x + cam.worldToScreen({v, 0.0f}, view, ctx.framebufferScale).x);
        dl->AddLine({x, inner.y - (label ? 9.0f : 4.0f)}, {x, inner.y}, tick);
        if (!label) return;
        ui::drawText(dl, mono, fs, {x + 4.0f, min.y + 2.0f}, text, name(v));
        ui::debugRect("ruler.x." + name(v), {x, min.y}, {x, inner.y});
    });
    dl->PopClipRect();
    dl->PushClipRect({min.x, inner.y}, {inner.x, max.y}, true);
    each(bottomRight.y - steps.label, topLeft.y, [&](float v, bool label) {
        const float y = IM_ROUND(min.y + cam.worldToScreen({0.0f, v}, view, ctx.framebufferScale).y);
        dl->AddLine({inner.x - (label ? 9.0f : 4.0f), y}, {inner.x, y}, tick);
        if (!label) return;
        const std::string n = name(v);
        ui::drawText(dl, mono, fs, {inner.x - 5.0f - ui::textSize(mono, fs, n).x, y + 1.0f}, text, n);
        ui::debugRect("ruler.y." + n, {min.x, y}, {inner.x, y});
    });
    dl->PopClipRect();
    if (ctx.viewportHovered) { // where the mouse is
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const ImU32 mark = c.textPrimary.u32();
        dl->AddLine({mouse.x, min.y}, {mouse.x, inner.y}, mark);
        dl->AddLine({min.x, mouse.y}, {inner.x, mouse.y}, mark);
    }
    dl->AddRectFilled(min, inner, c.bgPanel.u32());
    dl->AddLine({inner.x - 0.5f, min.y}, {inner.x - 0.5f, max.y}, edge);
    dl->AddLine({min.x, inner.y - 0.5f}, {max.x, inner.y - 0.5f}, edge);
    dl->PopClipRect();
}

} // namespace ayana::editor
