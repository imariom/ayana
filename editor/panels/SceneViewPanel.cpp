#include "SceneViewPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace ayana::editor {

SceneViewPanel::SceneViewPanel() : Panel("Scene", "Scene", icons::kBox) {}
SceneViewPanel::~SceneViewPanel() = default;

std::vector<HeaderAction> SceneViewPanel::headerActions() const {
    return {{icons::kMaximize, "Maximize panel"}, {icons::kEllipsisVertical, "More"}};
}

void SceneViewPanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) log::info("Maximize panel arrives with layout presets (M2)");
}

void SceneViewPanel::releaseTarget(EditorContext& ctx) {
    if (ctx.viewportTexture) ctx.device->destroy(ctx.viewportTexture);
    ctx.viewportTexture = {};
    ctx.viewportWidth = ctx.viewportHeight = 0;
}

void SceneViewPanel::ensureTarget(EditorContext& ctx, u32 width, u32 height) {
    if (ctx.viewportTexture && width == ctx.viewportWidth && height == ctx.viewportHeight) return;
    releaseTarget(ctx); // deferred destruction keeps in-flight frames valid
    ctx.viewportTexture = ctx.device->createTexture({.width = width,
                                                     .height = height,
                                                     .format = rhi::Format::BGRA8Unorm,
                                                     .usage = rhi::TextureUsage::RenderTarget |
                                                              rhi::TextureUsage::Sampled |
                                                              rhi::TextureUsage::CopySrc,
                                                     .debugName = "SceneViewport"});
    ctx.viewportWidth = width;
    ctx.viewportHeight = height;
}

void SceneViewPanel::draw(EditorContext& ctx) {
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (avail.x < 8.0f || avail.y < 8.0f) return;
    const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    const auto pw = static_cast<u32>(std::lround(avail.x * scale.x));
    const auto ph = static_cast<u32>(std::lround(avail.y * scale.y));
    ensureTarget(ctx, pw, ph);

    const ImVec2 max{min.x + avail.x, min.y + avail.y};
    ctx.viewportPos = {min.x, min.y};
    ctx.viewportSize = {avail.x, avail.y};
    ctx.framebufferScale = scale.x;
    ImGui::InvisibleButton("##viewport", avail,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    ctx.viewportHovered = ImGui::IsItemHovered();
    if (ctx.viewportHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) ImGui::SetWindowFocus();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (void* tex = ctx.device->nativeTexture(ctx.viewportTexture)) {
        const ImTextureID id = reinterpret_cast<ImTextureID>(tex);
        dl->AddImageRounded(id, min, max, {0, 0}, {1, 1}, IM_COL32_WHITE, metrics().radiusPanel - 1.0f,
                            (ImDrawFlags_RoundBottomLeft | ImDrawFlags_RoundBottomRight));
    }
    drawMoveGizmo(ctx, min, max);
    drawOverlays(ctx, min, max);
}

void SceneViewPanel::drawMoveGizmo(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    scene::Entity* e = ctx.scene->get(ctx.selected);
    if (!e || ctx.flying || (ctx.activeTool != 0 && ctx.activeTool != 1)) {
        m_dragAxis = -1;
        return;
    }
    const ThemeColors& c = colors();
    const float w = max.x - min.x, h = max.y - min.y;
    const bool flat = ctx.is2D();
    const math::mat4 view = flat ? math::mat4::identity() : ctx.camera->view();
    const math::mat4 viewProj = flat ? ctx.camera2D->viewProj(ctx.viewportWidth, ctx.viewportHeight, ctx.framebufferScale)
                                     : ctx.camera->projection(w / h) * view;
    auto toScreen = [&](math::vec3 p, ImVec2& out) {
        const math::vec4 clip = viewProj * math::vec4(p, 1.0f);
        if (clip.w <= 1e-4f) return false;
        out = {min.x + (clip.x / clip.w * 0.5f + 0.5f) * w, min.y + (0.5f - clip.y / clip.w * 0.5f) * h};
        return true;
    };

    const math::vec3 origin = math::transformPoint(ctx.scene->worldMatrix(e->id), {0, 0, 0});
    ImVec2 o;
    if (!toScreen(origin, o)) return;
    // Constant on-screen size: 3D scales with the camera distance, 2D with the zoom.
    const float len = flat ? 64.0f / (ctx.camera2D->screenPixelsPerUnit(ctx.framebufferScale) / ctx.framebufferScale)
                           : math::length(origin - ctx.camera->position) * 0.24f;
    const math::vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const ImU32 cols[3] = {c.axisX.u32(), c.axisY.u32(), c.axisZ.u32()};
    ImVec2 tips[3];
    bool visible[3];
    for (int i = 0; i < 3; ++i) visible[i] = toScreen(origin + axes[i] * len, tips[i]);
    if (flat) visible[2] = false; // no depth axis in 2D

    // Hover: distance from the mouse to each axis segment.
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    int hovered = -1;
    float best = 8.0f;
    if (m_dragAxis < 0 && ctx.viewportHovered) {
        for (int i = 0; i < 3; ++i) {
            if (!visible[i]) continue;
            const ImVec2 closest = ImLineClosestPoint(o, tips[i], mouse);
            const float d = ImSqrt(ImLengthSqr(ImVec2(mouse.x - closest.x, mouse.y - closest.y)));
            if (d < best) {
                best = d;
                hovered = i;
            }
        }
    }

    // Drag along the axis: project mouse motion onto the axis' screen direction.
    if (hovered >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_dragAxis = hovered;
        m_dragStartPos = e->transform.position;
        m_dragStartMouse = mouse;
    }
    if (m_dragAxis >= 0) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_dragAxis = -1;
        } else if (visible[m_dragAxis]) {
            const ImVec2 axisPx{tips[m_dragAxis].x - o.x, tips[m_dragAxis].y - o.y};
            const float pxLen = ImSqrt(ImLengthSqr(axisPx));
            if (pxLen > 1.0f) {
                const ImVec2 dir{axisPx.x / pxLen, axisPx.y / pxLen};
                const float movedPx = (mouse.x - m_dragStartMouse.x) * dir.x + (mouse.y - m_dragStartMouse.y) * dir.y;
                e->transform.position = m_dragStartPos + axes[m_dragAxis] * (movedPx / pxLen * len);
            }
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    // Draw back-to-front by depth so the nearest axis is on top.
    int order[3] = {0, 1, 2};
    float depth[3];
    for (int i = 0; i < 3; ++i) depth[i] = math::transformDir(view, axes[i]).z;
    std::sort(order, order + 3, [&](int a, int b) { return depth[a] < depth[b]; });
    for (int k = 0; k < 3; ++k) {
        const int i = order[k];
        if (!visible[i]) continue;
        const bool hot = i == hovered || i == m_dragAxis;
        const ImU32 col = hot ? c.gizmoCenter.u32() : cols[i];
        const ImVec2 d{tips[i].x - o.x, tips[i].y - o.y};
        const float l = ImSqrt(ImLengthSqr(d));
        if (l < 4.0f) continue;
        const ImVec2 u{d.x / l, d.y / l}, n{-u.y, u.x};
        const float head = 12.0f, half = 6.0f;
        const ImVec2 base{tips[i].x - u.x * head, tips[i].y - u.y * head};
        dl->AddLine(o, base, col, 3.0f);
        dl->AddTriangleFilled(tips[i], {base.x + n.x * half, base.y + n.y * half}, {base.x - n.x * half, base.y - n.y * half},
                              col);
    }
    dl->AddCircleFilled(o, 7.0f, c.gizmoCenter.u32(), 24);
    dl->PopClipRect();
}

void SceneViewPanel::drawOverlays(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImU32 chipBg = c.bgWindow.withAlpha(0.85f).u32();
    const ImU32 chipBorder = c.borderControl.u32();
    const float pad = 12.0f;
    const float h = m.chipHeight;

    // --- Top-left view chips (mockup 01 in 3D, mockup 05 in 2D) ---
    ImGui::SetCursorScreenPos({min.x + pad, min.y + pad});
    render::Camera2D& cam2 = *ctx.camera2D;
    if (ctx.is2D()) {
        ui::dropdownChip("##ortho", nullptr, "Orthographic", h, chipBg, chipBorder, m.radiusOverlayChip);
        ImGui::SameLine(0.0f, 10.0f);
        const std::string ppu = std::format("{:.0f} px per unit{}", cam2.pixelsPerUnit, cam2.pixelPerfect ? " · Pixel-perfect" : "");
        if (ui::dropdownChip("##ppu", nullptr, ppu, h, chipBg, chipBorder, m.radiusOverlayChip)) ImGui::OpenPopup("##ppuMenu");
        ImGui::SameLine(0.0f, 10.0f);
        if (ui::dropdownChip("##grid2d", nullptr, ctx.showGrid ? "Grid 1×1 · On" : "Grid 1×1 · Off", h, chipBg,
                             chipBorder, m.radiusOverlayChip))
            ctx.showGrid = !ctx.showGrid;
    } else {
        if (ui::dropdownChip("##persp", nullptr, "Perspective", h, chipBg, chipBorder, m.radiusOverlayChip))
            ImGui::OpenPopup("##perspMenu");
        ImGui::SameLine(0.0f, 10.0f);
        if (ui::dropdownChip("##lit", nullptr, m_lit ? "Lit" : "Unlit", h, chipBg, chipBorder, m.radiusOverlayChip))
            ImGui::OpenPopup("##litMenu");
        ImGui::SameLine(0.0f, 10.0f);
        if (ui::dropdownChip("##gizmos", nullptr, "Gizmos", h, chipBg, chipBorder, m.radiusOverlayChip))
            ImGui::OpenPopup("##gizmoMenu");
        ImGui::SameLine(0.0f, 10.0f);
        ui::dropdownChip("##snap", nullptr, "Snap 0.5", h, chipBg, chipBorder, m.radiusOverlayChip);
    }
    if (ImGui::BeginPopup("##ppuMenu")) {
        ImGui::MenuItem("Pixel-perfect", nullptr, &cam2.pixelPerfect);
        ImGui::Separator();
        for (float ppu : {8.0f, 16.0f, 32.0f, 64.0f}) {
            const std::string label = std::format("{:.0f} px per unit", ppu);
            if (ImGui::MenuItem(label.c_str(), nullptr, cam2.pixelsPerUnit == ppu)) cam2.pixelsPerUnit = ppu;
        }
        ImGui::EndPopup();
    }

    if (ImGui::BeginPopup("##perspMenu")) {
        ImGui::MenuItem("Perspective", nullptr, true);
        ImGui::MenuItem("Orthographic", nullptr, false, false);
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("##litMenu")) {
        if (ImGui::MenuItem("Lit", nullptr, m_lit)) m_lit = true;
        ImGui::MenuItem("Unlit", nullptr, false, false);
        ImGui::MenuItem("Wireframe", nullptr, false, false);
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("##gizmoMenu")) {
        ImGui::MenuItem("Grid", "G", &ctx.showGrid);
        ImGui::EndPopup();
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();

    // --- Top-right stats (mono) ---
    {
        const render::RenderStats& st = ctx.renderer->stats();
        const std::string stats = std::format("{:.0f} fps · {:.1f} ms · {} draws", ctx.timer->framesPerSecond(),
                                              ctx.timer->smoothedMilliseconds(), st.drawCalls);
        ImFont* mono = fonts().mono;
        const ImVec2 ts = ui::textSize(mono, m.fontMono + 0.5f, stats);
        const ImVec2 p0{max.x - pad - ts.x - 28.0f, min.y + pad};
        const ImVec2 p1{max.x - pad, min.y + pad + h};
        dl->AddRectFilled(p0, p1, chipBg, m.radiusOverlayChip);
        dl->AddRect(p0, p1, chipBorder, m.radiusOverlayChip);
        ui::drawText(dl, mono, m.fontMono + 0.5f, {p0.x + 14.0f, IM_ROUND(p0.y + (h - ts.y) * 0.5f)},
                     c.textPrimary.u32(), stats);
        if (ctx.is2D()) {
            // Hovered cell (mockup 05), in world tiles.
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            std::string cell = "Cell -";
            if (ctx.viewportHovered) {
                const math::vec2 wpos = cam2.screenToWorld({mouse.x - min.x, mouse.y - min.y}, {max.x - min.x, max.y - min.y},
                                                           ctx.framebufferScale);
                cell = std::format("Cell ({}, {})", static_cast<int>(std::floor(wpos.x)), static_cast<int>(std::floor(wpos.y)));
            }
            const ImVec2 cs = ui::textSize(mono, m.fontMono + 0.5f, cell);
            const ImVec2 c0{max.x - pad - cs.x - 28.0f, p1.y + 8.0f};
            const ImVec2 c1{max.x - pad, c0.y + h};
            dl->AddRectFilled(c0, c1, chipBg, m.radiusOverlayChip);
            dl->AddRect(c0, c1, chipBorder, m.radiusOverlayChip);
            ui::drawText(dl, mono, m.fontMono + 0.5f, {c0.x + 14.0f, IM_ROUND(c0.y + (h - cs.y) * 0.5f)},
                         c.textPrimary.u32(), cell);
        } else {
            drawAxisGizmo(ctx, {max.x - pad - 46.0f, min.y + pad + h + 54.0f}, 30.0f);
        }
    }

    // --- Left tool strip ---
    {
        // Shrink the strip so it never runs into the camera hint at the bottom.
        const float stripTop = min.y + pad + h + 14.0f;
        const float stripRoom = (max.y - pad - h - 10.0f) - stripTop;
        const float bw = ImClamp((stripRoom - 12.0f) / 6.0f, 22.0f, m.toolbarSquare - 4.0f);
        const std::array<const char*, 5> tools = {icons::kPointer, icons::kMove, icons::kRotate, icons::kScale,
                                                  icons::kSquareDashed};
        const std::array<const char*, 5> tips = {"Select (Q)", "Move (W)", "Rotate (E)", "Scale (R)", "Rect (T)"};
        const ImVec2 p0{min.x + pad, stripTop};
        const float stripH = 6.0f + bw * 6.0f + 6.0f;
        dl->AddRectFilled(p0, {p0.x + bw + 8.0f, p0.y + stripH}, chipBg, m.radiusButton);
        dl->AddRect(p0, {p0.x + bw + 8.0f, p0.y + stripH}, chipBorder, m.radiusButton);
        for (int i = 0; i < 5; ++i) {
            ImGui::SetCursorScreenPos({p0.x + 4.0f, p0.y + 6.0f + bw * static_cast<float>(i)});
            ImGui::PushID(i);
            if (ui::iconButton("##tool", tools[static_cast<std::size_t>(i)], bw, tips[static_cast<std::size_t>(i)],
                               ctx.activeTool == i))
                ctx.activeTool = i;
            ImGui::PopID();
        }
        const ImVec2 lp{p0.x + 4.0f, p0.y + 6.0f + bw * 5.0f};
        const ImVec2 ts = ui::textSize(fonts().semibold, m.fontCaption, "LOC");
        ui::drawText(dl, fonts().semibold, m.fontCaption, {IM_ROUND(lp.x + (bw - ts.x) * 0.5f), IM_ROUND(lp.y + (bw - ts.y) * 0.5f)},
                     c.textPrimary.u32(), "LOC");
    }

    // --- Bottom-left camera hint ---
    {
        const std::string hint =
            ctx.is2D() ? std::format("Zoom {}× · RMB / MMB drag to pan · Wheel to zoom", cam2.pixelScale(ctx.framebufferScale))
                       : std::format("Camera speed {:.1f}× · RMB + WASD to fly", ctx.fly->speedMultiplier());
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi + 0.5f, hint);
        const ImVec2 p0{min.x + pad, max.y - pad - h};
        const ImVec2 p1{p0.x + ts.x + 28.0f, max.y - pad};
        dl->AddRectFilled(p0, p1, chipBg, m.radiusOverlayChip);
        dl->AddRect(p0, p1, chipBorder, m.radiusOverlayChip);
        ui::drawText(dl, fonts().regular, m.fontUi + 0.5f, {p0.x + 14.0f, IM_ROUND(p0.y + (h - ts.y) * 0.5f)},
                     c.textPrimary.u32(), hint);
    }
}

void SceneViewPanel::drawAxisGizmo(EditorContext& ctx, ImVec2 center, float radius) {
    const ThemeColors& c = colors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const math::mat4 view = ctx.camera->view();
    struct Axis {
        math::vec3 dir;
        ImU32 color;
        const char* label;
        float depth = 0;
        ImVec2 tip{};
    };
    std::array<Axis, 3> axes = {Axis{{1, 0, 0}, c.axisX.u32(), "X"}, Axis{{0, 1, 0}, c.axisY.u32(), "Y"},
                                Axis{{0, 0, 1}, c.axisZ.u32(), "Z"}};
    for (Axis& a : axes) {
        const math::vec3 v = math::transformDir(view, a.dir);
        a.depth = v.z;
        a.tip = {center.x + v.x * radius, center.y - v.y * radius};
    }
    std::sort(axes.begin(), axes.end(), [](const Axis& a, const Axis& b) { return a.depth < b.depth; });
    for (const Axis& a : axes) {
        dl->AddLine(center, a.tip, a.color, 2.0f);
        ui::drawText(dl, fonts().semibold, metrics().fontCaption, {a.tip.x + 4.0f, a.tip.y - 8.0f}, a.color, a.label);
    }
    dl->AddCircleFilled(center, 5.0f, c.gizmoCenter.u32());
}

} // namespace ayana::editor
