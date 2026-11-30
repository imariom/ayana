#include "SceneViewPanel.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"
#include "TilePalettePanel.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace ayana::editor {

SceneViewPanel::SceneViewPanel() : Panel("Scene", "Scene", icons::kBox) {}
SceneViewPanel::~SceneViewPanel() = default;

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
    m_viewportId = ImGui::GetItemID();
    handleDrop(ctx, min, {min.x + avail.x, min.y + avail.y});
    if (ctx.viewportHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) ImGui::SetWindowFocus();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (const ImTextureID tex = ui::texture(ctx.viewportTexture)) {
        const ImTextureID id = tex;
        dl->AddImageRounded(id, min, max, {0, 0}, {1, 1}, IM_COL32_WHITE, metrics().radiusPanel - 1.0f,
                            (ImDrawFlags_RoundBottomLeft | ImDrawFlags_RoundBottomRight));
    }
    if (ctx.is2D()) {
        if (ctx.showColliders) drawColliders(ctx, min, max);
        drawEffectGizmos(ctx, min, max);
        handleTileTools(ctx, min, max);
    } else {
        drawSceneIcons(ctx, min, max);
    }
    handleShortcuts(ctx);
    const bool gizmoHot = drawTransformGizmo(ctx, min, max);
    handlePicking(ctx, min, max, gizmoHot);
    drawOverlays(ctx, min, max);
}

void SceneViewPanel::drawColliders(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ThemeColors& c = colors();
    const render::Camera2D& cam = *ctx.camera2D;
    const math::vec2 view{max.x - min.x, max.y - min.y};
    const float fb = ctx.framebufferScale;
    auto toScreen = [&](math::vec2 w) {
        const math::vec2 s = cam.worldToScreen(w, view, fb);
        return ImVec2{min.x + s.x, min.y + s.y};
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    const ImVec4 solid = c.axisY.vec4();
    const ImVec4 trigger = c.iconCamera.vec4();
    auto colorFor = [&](bool sensor, bool selected) {
        ImVec4 v = sensor ? trigger : solid;
        v.w = selected ? 1.0f : 0.45f;
        return ImGui::ColorConvertFloat4ToU32(v);
    };
    for (const scene::EntityId e : ctx.scene->all()) {
        if (!ctx.scene->isActiveInHierarchy(e)) continue;
        const bool selected = ctx.isSelected(e);
        const math::mat4 w = ctx.scene->worldMatrix(e);
        const math::vec2 pos{w.cols[3].x, w.cols[3].y};
        const math::vec2 scale{math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz())};
        const float angle = std::atan2(w.cols[0].y, w.cols[0].x);
        const float cs = std::cos(angle), sn = std::sin(angle);
        auto local = [&](math::vec2 p) { // body-local -> world
            return math::vec2{pos.x + p.x * cs - p.y * sn, pos.y + p.x * sn + p.y * cs};
        };
        if (const scene::Collider2D* collider = ctx.scene->get<scene::Collider2D>(e)) {
            const scene::Collider2D& col = *collider;
            const ImU32 color = colorFor(col.sensor, selected);
            const float thick = selected ? 2.0f : 1.0f;
            const math::vec2 o{col.offset.x * scale.x, col.offset.y * scale.y};
            if (col.shape == scene::ColliderShape2D::Box) {
                const float hx = std::abs(col.size.x * scale.x) * 0.5f, hy = std::abs(col.size.y * scale.y) * 0.5f;
                const ImVec2 q[4] = {toScreen(local({o.x - hx, o.y - hy})), toScreen(local({o.x + hx, o.y - hy})),
                                     toScreen(local({o.x + hx, o.y + hy})), toScreen(local({o.x - hx, o.y + hy}))};
                dl->AddPolyline(q, 4, color, thick, ImDrawFlags_Closed);
            } else if (col.shape == scene::ColliderShape2D::Circle) {
                const float r = col.radius * std::max(scale.x, scale.y);
                const ImVec2 center = toScreen(local(o));
                const float rPts = std::abs(toScreen(local({o.x + r, o.y})).x - center.x);
                dl->AddCircle(center, rPts, color, 32, thick);
            } else { // capsule: two half circles joined by lines
                const float wdt = std::abs(col.size.x * scale.x), hgt = std::abs(col.size.y * scale.y);
                const float r = wdt * 0.5f, half = std::max(0.0f, hgt * 0.5f - r);
                ImVector<ImVec2> pts;
                for (int i = 0; i <= 12; ++i) { // top arc
                    const float a = math::kPi * static_cast<float>(i) / 12.0f;
                    pts.push_back(toScreen(local({o.x + r * std::cos(a), o.y + half + r * std::sin(a)})));
                }
                for (int i = 0; i <= 12; ++i) { // bottom arc
                    const float a = math::kPi + math::kPi * static_cast<float>(i) / 12.0f;
                    pts.push_back(toScreen(local({o.x + r * std::cos(a), o.y - half + r * std::sin(a)})));
                }
                dl->AddPolyline(pts.Data, pts.Size, color, thick, ImDrawFlags_Closed);
            }
        }
        if (const scene::Tilemap* tilemap = ctx.scene->get<scene::Tilemap>(e)) {
            for (const scene::TileLayer& layer : tilemap->layers) {
                if (!layer.collision || !layer.visible) continue;
                for (const scene::CellRect& r : scene::mergeCells(layer)) {
                    const ImVec2 a = toScreen({pos.x + static_cast<float>(r.x0) * scale.x, pos.y + static_cast<float>(r.y1 + 1) * scale.y});
                    const ImVec2 b = toScreen({pos.x + static_cast<float>(r.x1 + 1) * scale.x, pos.y + static_cast<float>(r.y0) * scale.y});
                    dl->AddRect(a, b, colorFor(false, selected), 0.0f, selected ? 2.0f : 1.0f);
                }
            }
        }
    }
    dl->PopClipRect();
}

void SceneViewPanel::drawEffectGizmos(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ThemeColors& c = colors();
    const render::Camera2D& cam = *ctx.camera2D;
    const math::vec2 view{max.x - min.x, max.y - min.y};
    const auto toScreen = [&](math::vec2 w) {
        const math::vec2 s = cam.worldToScreen(w, view, ctx.framebufferScale);
        return ImVec2{min.x + s.x, min.y + s.y};
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    const ImU32 color = c.gizmoLight.u32();
    for (const scene::EntityId e : ctx.scene->all()) {
        if (!ctx.isSelected(e) || !ctx.scene->isActiveInHierarchy(e)) continue;
        const math::mat4 w = ctx.scene->worldMatrix(e);
        const math::vec2 pos{w.cols[3].x, w.cols[3].y};
        const ImVec2 center = toScreen(pos);
        const float unit = toScreen({pos.x + 1.0f, pos.y}).x - center.x; // points per world unit
        if (const scene::Light2D* light = ctx.scene->get<scene::Light2D>(e)) {
            dl->AddCircle(center, light->radius * unit, color, 96, 1.5f);
            dl->AddCircleFilled(center, 3.5f, color);
        }
        if (const scene::ParticleEmitter2D* emitter = ctx.scene->get<scene::ParticleEmitter2D>(e)) {
            // The spawn area (at least a small mark), and an arrow along the emission direction.
            const float hw = std::max(5.0f, std::abs(emitter->spawnArea.x) * 0.5f * unit);
            const float hh = std::max(5.0f, std::abs(emitter->spawnArea.y) * 0.5f * unit);
            dl->AddRect({center.x - hw, center.y - hh}, {center.x + hw, center.y + hh}, color, 0.0f, 1.5f);
            const float angle = std::atan2(w.cols[0].y, w.cols[0].x) + math::radians(emitter->direction);
            const ImVec2 dir{std::cos(angle), -std::sin(angle)}; // screen y points down
            const ImVec2 tip{center.x + dir.x * 40.0f, center.y + dir.y * 40.0f};
            dl->AddLine(center, tip, color, 1.5f);
            for (const float side : {2.6f, -2.6f}) {
                const float a = std::atan2(dir.y, dir.x) + side;
                dl->AddLine(tip, {tip.x + std::cos(a) * 7.0f, tip.y + std::sin(a) * 7.0f}, color, 1.5f);
            }
        }
    }
    dl->PopClipRect();
}

void SceneViewPanel::handleTileTools(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ThemeColors& c = colors();
    scene::Tilemap* tilemap = activeTilemap(ctx);
    scene::TileLayer* layer = tilemap ? tilemap->active() : nullptr;
    if (!layer || ctx.tileTool == kTileSelect) {
        m_painting = false;
        return;
    }
    scene::Tilemap& tm = *tilemap;
    const render::Camera2D& cam = *ctx.camera2D;
    const math::vec2 view{max.x - min.x, max.y - min.y};
    const float fb = ctx.framebufferScale;
    const math::mat4 world = ctx.scene->worldMatrix(ctx.selected);
    const math::vec2 origin{world.cols[3].x, world.cols[3].y};
    const math::vec2 scale{math::length(world.cols[0].xyz()), math::length(world.cols[1].xyz())};

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const math::vec2 wp = cam.screenToWorld({mouse.x - min.x, mouse.y - min.y}, view, fb);
    const i32 cx = static_cast<i32>(std::floor((wp.x - origin.x) / scale.x));
    const i32 cy = static_cast<i32>(std::floor((wp.y - origin.y) / scale.y));
    auto cellRect = [&](i32 x0, i32 y0, i32 x1, i32 y1) {
        const math::vec2 a = cam.worldToScreen({origin.x + static_cast<float>(std::min(x0, x1)) * scale.x,
                                                origin.y + static_cast<float>(std::max(y0, y1) + 1) * scale.y},
                                               view, fb);
        const math::vec2 b = cam.worldToScreen({origin.x + static_cast<float>(std::max(x0, x1) + 1) * scale.x,
                                                origin.y + static_cast<float>(std::min(y0, y1)) * scale.y},
                                               view, fb);
        return ImRect({min.x + a.x, min.y + a.y}, {min.x + b.x, min.y + b.y});
    };

    // Only when the press lands on the viewport itself (not on an overlay chip).
    const bool overViewport = ctx.viewportHovered && GImGui->HoveredId == m_viewportId;
    const bool alt = ImGui::GetIO().KeyAlt;
    const int tool = (ctx.tileTool == kTileBrush && alt) ? kTilePick : ctx.tileTool;
    if (overViewport && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_painting = true;
        m_rectStart[0] = cx;
        m_rectStart[1] = cy;
        m_lastCell[0] = INT32_MIN;
        if (tool == kTilePick) {
            const i32 t = layer->get(cx, cy);
            if (t != scene::TileLayer::kEmpty) {
                ctx.brushTile = t;
                ctx.tileTool = kTileBrush;
            }
            m_painting = false;
        } else if (tool == kTileFill) {
            layer->floodFill(cx, cy, ctx.brushTile, 2);
            ctx.commands->markEdit();
            m_painting = false;
        }
    }
    if (m_painting && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if ((tool == kTileBrush || tool == kTileErase) && (cx != m_lastCell[0] || cy != m_lastCell[1])) {
            layer->set(cx, cy, tool == kTileErase ? scene::TileLayer::kEmpty : ctx.brushTile);
            ctx.commands->markEdit();
            m_lastCell[0] = cx;
            m_lastCell[1] = cy;
        }
    }
    if (m_painting && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (tool == kTileRect) {
            layer->fillRect(m_rectStart[0], m_rectStart[1], cx, cy, ctx.brushTile);
            ctx.commands->markEdit();
        }
        m_painting = false;
    }

    // --- Preview ---
    if (!ctx.viewportHovered && !m_painting) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    const bool rectDrag = tool == kTileRect && m_painting;
    const ImRect r = rectDrag ? cellRect(m_rectStart[0], m_rectStart[1], cx, cy) : cellRect(cx, cy, cx, cy);
    const render::CachedTexture* tex = ctx.textures ? ctx.textures->get(tm.tileset) : nullptr;
    if (tool != kTileErase && tool != kTilePick && tex && !tex->failed) {
        if (const ImTextureID native = ui::texture(tex->preview)) {
            const float cw = 1.0f / static_cast<float>(tm.columns), chh = 1.0f / static_cast<float>(tm.rows);
            const float u0 = static_cast<float>(ctx.brushTile % tm.columns) * cw;
            const float v0 = static_cast<float>(ctx.brushTile / tm.columns) * chh;
            const ImRect one = cellRect(cx, cy, cx, cy);
            dl->AddImage(native, one.Min, one.Max, {u0, v0}, {u0 + cw, v0 + chh},
                         c.viewportBrushTint.u32());
        }
    }
    const ImU32 outline = tool == kTileErase ? c.statusError.u32() : c.viewportBrushOutline.u32();
    // Dashed outline (mockup 05).
    const ImVec2 pts[4] = {r.Min, {r.Max.x, r.Min.y}, r.Max, {r.Min.x, r.Max.y}};
    for (int i = 0; i < 4; ++i) {
        const ImVec2 a = pts[i], b = pts[(i + 1) % 4];
        const float len = ImSqrt(ImLengthSqr(ImVec2(b.x - a.x, b.y - a.y)));
        for (float t = 0.0f; t < len; t += 6.0f)
            dl->AddLine(ImLerp(a, b, t / len), ImLerp(a, b, ImMin(t + 3.5f, len) / len), outline, 1.5f);
    }
    dl->PopClipRect();
}

void SceneViewPanel::drawOverlays(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImU32 chipBg = c.bgWindow.withAlpha(0.85f).u32();
    const ImU32 chipBorder = c.borderControl.u32();
    const float pad = 12.0f;
    const float h = m.chipHeight - 3.0f; // the toolbar's pills

    // --- Toolbar (D-074, Unreal-like): [☰] [Projection ▾] [Lit ▾] [Show ▾] ......... [move] [rotate] [scale] snap ---
    render::Camera2D& cam2 = *ctx.camera2D;
    const float y0 = min.y + pad;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // A rounded pill: optional icon, optional label, optional chevron. Returns true when clicked.
    const auto pill = [&](const char* id, const char* icon, std::string_view label, bool chevron, bool on,
                          const char* tip) {
        ImFont* font = fonts().regular;
        const float fs = m.fontUi;
        const float iconW = icon ? m.iconSize : 0.0f;
        const float textW = label.empty() ? 0.0f : ui::textSize(font, fs, label).x;
        const float w = 10.0f + iconW + (icon && !label.empty() ? 6.0f : 0.0f) + textW + (chevron ? 16.0f : 0.0f) + 10.0f;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool pressed = ImGui::InvisibleButton(id, {w, h});
        const bool hovered = ImGui::IsItemHovered();
        const ImU32 bg = on ? c.bgSelected.u32() : hovered ? c.bgHover.u32() : chipBg;
        dl->AddRectFilled(p, {p.x + w, p.y + h}, bg, h * 0.5f);
        dl->AddRect(p, {p.x + w, p.y + h}, on ? c.accent.withAlpha(0.6f).u32() : chipBorder, h * 0.5f);
        float x = p.x + 10.0f;
        const float cy = p.y + h * 0.5f;
        if (icon) {
            ui::drawIcon(dl, icon, {x + iconW * 0.5f, cy}, m.iconSize, on ? c.accentText.u32() : c.iconDefault.u32());
            x += iconW + (label.empty() ? 0.0f : 6.0f);
        }
        if (!label.empty()) {
            const ImVec2 ts = ui::textSize(font, fs, label);
            ui::drawText(dl, font, fs, {x, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), label);
            x += textW;
        }
        if (chevron) ui::drawIcon(dl, icons::kChevronDown, {x + 9.0f, cy}, m.iconSize - 3.0f, c.textSecondary.u32());
        if (tip && hovered && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", tip);
        return pressed;
    };
    // A snap control: the icon toggles snapping for one transform, the value opens its steps.
    const auto snapControl = [&](const char* id, const char* icon, bool& on, const std::string& value, const char* menu,
                                 const char* tip) {
        ImGui::PushID(id);
        ImFont* font = fonts().mono;
        const float fs = m.fontMono;
        const float valueW = ui::textSize(font, fs, value).x + 26.0f;
        const float iconW = h + 2.0f;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool toggled = ImGui::InvisibleButton("##on", {iconW, h});
        const bool hoverIcon = ImGui::IsItemHovered();
        ImGui::SameLine(0.0f, 0.0f);
        const bool opened = ImGui::InvisibleButton("##value", {valueW, h});
        const bool hoverValue = ImGui::IsItemHovered();
        const ImVec2 q{p.x + iconW + valueW, p.y + h};
        dl->AddRectFilled(p, q, chipBg, h * 0.5f);
        if (on) dl->AddRectFilled(p, {p.x + iconW, q.y}, c.bgSelected.u32(), h * 0.5f, (ImDrawFlags_RoundTopLeft | ImDrawFlags_RoundBottomLeft));
        if (hoverIcon) dl->AddRectFilled(p, {p.x + iconW, q.y}, c.bgHover.u32(), h * 0.5f, (ImDrawFlags_RoundTopLeft | ImDrawFlags_RoundBottomLeft));
        if (hoverValue) dl->AddRectFilled({p.x + iconW, p.y}, q, c.bgHover.u32(), h * 0.5f, (ImDrawFlags_RoundTopRight | ImDrawFlags_RoundBottomRight));
        dl->AddRect(p, q, on ? c.accent.withAlpha(0.6f).u32() : chipBorder, h * 0.5f);
        dl->AddLine({p.x + iconW + 0.5f, p.y + 5.0f}, {p.x + iconW + 0.5f, q.y - 5.0f}, chipBorder);
        ui::drawIcon(dl, icon, {p.x + iconW * 0.5f + 1.0f, p.y + h * 0.5f}, m.iconSize, on ? c.accentText.u32() : c.textMuted.u32());
        const ImVec2 ts = ui::textSize(font, fs, value);
        ui::drawText(dl, font, fs, {p.x + iconW + 9.0f, IM_ROUND(p.y + (h - ts.y) * 0.5f)},
                     on ? c.textPrimary.u32() : c.textMuted.u32(), value);
        ui::drawIcon(dl, icons::kChevronDown, {q.x - 11.0f, p.y + h * 0.5f}, m.iconSize - 4.0f, c.textSecondary.u32());
        if (toggled) on = !on;
        if ((hoverIcon || hoverValue) && !ui::anyPopupOpen())
            ImGui::SetTooltip("%s %s (Ctrl inverts while dragging)", tip, on ? "on" : "off");
        ImGui::PopID();
        if (opened) ImGui::OpenPopup(menu);
        return q.x;
    };

    // Left group.
    ImGui::SetCursorScreenPos({min.x + pad, y0});
    if (pill("##viewMenu", icons::kMenu, {}, false, false, "View options")) ImGui::OpenPopup("##viewOptions");
    ImGui::SameLine(0.0f, 6.0f);
    if (pill("##projection", ctx.is2D() ? icons::kSquare : icons::kCuboid, ctx.is2D() ? "Orthographic" : "Perspective",
             true, false, "Projection"))
        ImGui::OpenPopup("##projectionMenu");
    ImGui::SameLine(0.0f, 6.0f);
    const bool litNow = ctx.is2D() ? ctx.sceneLighting2D : m_lit;
    if (pill("##lit", icons::kSun, litNow ? "Lit" : "Unlit", true, false,
             ctx.is2D() ? "2D lights and bloom" : "Shading"))
        ImGui::OpenPopup("##litMenu");
    ImGui::SameLine(0.0f, 6.0f);
    if (pill("##show", icons::kEye, "Show", true, false, "What the view shows")) ImGui::OpenPopup("##showMenu");

    // Right group: snapping per transform.
    {
        const auto valueW = [&](const std::string& v) { return ui::textSize(fonts().mono, m.fontMono, v).x + 26.0f + h + 2.0f; };
        const std::string mv = ctx.snapMove < 0.1f ? std::string("1/16") : std::format("{:g}", ctx.snapMove);
        const std::string rv = std::format("{:g}°", ctx.snapAngleDegrees);
        const std::string sv = std::format("{:g}", ctx.snapScale);
        const float total = valueW(mv) + 6.0f + (ctx.is2D() ? 0.0f : valueW(rv) + 6.0f + valueW(sv));
        ImGui::SetCursorScreenPos({max.x - pad - total, y0});
        snapControl("##snapMove", icons::kGrid, ctx.snapEnabled, mv, "##snapMoveMenu", "Move snapping");
        if (!ctx.is2D()) {
            ImGui::SameLine(0.0f, 6.0f);
            snapControl("##snapRotate", icons::kRotate, ctx.snapRotateEnabled, rv, "##snapRotateMenu", "Rotate snapping");
            ImGui::SameLine(0.0f, 6.0f);
            snapControl("##snapScale", icons::kScale, ctx.snapScaleEnabled, sv, "##snapScaleMenu", "Scale snapping");
        }
    }

    // Menus.
    if (ui::beginPopup("##viewOptions")) {
        if (ctx.is2D()) {
            ui::menuHeading(std::format("2D view · zoom {}×", cam2.pixelScale(ctx.framebufferScale)));
            ui::menuItem("Pixel-perfect", nullptr, &cam2.pixelPerfect);
            ui::menuSeparator();
            ui::menuHeading("Pixels per unit");
            for (float ppu : {8.0f, 16.0f, 32.0f, 64.0f}) {
                const std::string label = std::format("{:.0f} px per unit", ppu);
                if (ui::menuItem(label.c_str(), nullptr, cam2.pixelsPerUnit == ppu)) cam2.pixelsPerUnit = ppu;
            }
        } else {
            ui::menuHeading(std::format("3D view · camera speed {:.1f}×", ctx.fly->speedMultiplier()));
        }
        ui::menuSeparator();
        if (ui::menuItem("Frame Selected", "F", false, ctx.scene->exists(ctx.selected)) && ctx.frameSelected) ctx.frameSelected();
        ui::endPopup();
    }
    if (ui::beginPopup("##projectionMenu")) {
        // The 2D view is orthographic and the 3D view perspective: picking one switches the view (also "2").
        if (ui::menuItem("Perspective", "2", !ctx.is2D()) && ctx.is2D()) ctx.dimension = 0;
        if (ui::menuItem("Orthographic", "2", ctx.is2D()) && !ctx.is2D()) ctx.dimension = 1;
        ui::endPopup();
    }
    if (ui::beginPopup("##litMenu")) {
        if (ctx.is2D()) {
            if (ui::menuItem("Lit", nullptr, ctx.sceneLighting2D)) ctx.sceneLighting2D = true;
            if (ui::menuItem("Unlit (full brightness)", nullptr, !ctx.sceneLighting2D)) ctx.sceneLighting2D = false;
        } else {
            if (ui::menuItem("Lit", nullptr, m_lit)) m_lit = true;
            ui::menuItem("Unlit", nullptr, false, false);
            ui::menuItem("Wireframe", nullptr, false, false);
        }
        ui::endPopup();
    }
    if (ui::beginPopup("##showMenu")) {
        ui::menuItem("Grid", "G", &ctx.showGrid);
        ui::menuItem("Colliders", nullptr, &ctx.showColliders);
        ui::menuSeparator();
        ui::menuHeading("Overlays");
        ui::menuItem("Stats", nullptr, &ctx.showStats);
        ui::menuItem("Cell Coordinates", nullptr, &ctx.showCellCoords, ctx.is2D());
        ui::endPopup();
    }
    if (ui::beginPopup("##snapMoveMenu")) {
        ui::menuItem("Snap Moves", nullptr, &ctx.snapEnabled);
        ui::menuSeparator();
        for (float v : {1.0f / 16.0f, 0.25f, 0.5f, 1.0f, 2.0f})
            if (ui::menuItem(v < 0.1f ? "1/16 (one art pixel)" : std::format("{:g}", v).c_str(), nullptr, ctx.snapMove == v))
                ctx.snapMove = v;
        ui::endPopup();
    }
    if (ui::beginPopup("##snapRotateMenu")) {
        ui::menuItem("Snap Rotations", nullptr, &ctx.snapRotateEnabled);
        ui::menuSeparator();
        for (float v : {5.0f, 10.0f, 15.0f, 45.0f, 90.0f})
            if (ui::menuItem(std::format("{:g}°", v).c_str(), nullptr, ctx.snapAngleDegrees == v)) ctx.snapAngleDegrees = v;
        ui::endPopup();
    }
    if (ui::beginPopup("##snapScaleMenu")) {
        ui::menuItem("Snap Scales", nullptr, &ctx.snapScaleEnabled);
        ui::menuSeparator();
        for (float v : {0.05f, 0.1f, 0.25f, 0.5f})
            if (ui::menuItem(std::format("{:g}", v).c_str(), nullptr, ctx.snapScale == v)) ctx.snapScale = v;
        ui::endPopup();
    }

    // --- Overlays (top-right, under the toolbar): stats and the hovered tile cell, each optional ---
    {
        ImFont* mono = fonts().mono;
        const float fs = m.fontMono;
        float y = y0 + h + 8.0f;
        const auto label = [&](const std::string& text) {
            const ImVec2 ts = ui::textSize(mono, fs, text);
            const ImVec2 p0{max.x - pad - ts.x - 20.0f, y};
            const ImVec2 p1{max.x - pad, y + h - 2.0f};
            dl->AddRectFilled(p0, p1, chipBg, m.radiusOverlayChip);
            ui::drawText(dl, mono, fs, {p0.x + 10.0f, IM_ROUND(p0.y + (p1.y - p0.y - ts.y) * 0.5f)}, c.textSecondary.u32(), text);
            y = p1.y + 6.0f;
        };
        if (ctx.showStats) {
            const render::RenderStats& st = ctx.renderer->stats();
            label(std::format("{:.0f} fps · {:.1f} ms · {} draws", ctx.timer->framesPerSecond(), ctx.timer->smoothedMilliseconds(),
                              st.drawCalls));
        }
        // The hovered cell, while a tile tool (not Select) is active.
        if (ctx.is2D() && ctx.showCellCoords && ctx.tileTool != 0 && ctx.viewportHovered) {
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const math::vec2 wpos = cam2.screenToWorld({mouse.x - min.x, mouse.y - min.y}, {max.x - min.x, max.y - min.y},
                                                       ctx.framebufferScale);
            std::string cell = std::format("Cell ({}, {})", static_cast<int>(std::floor(wpos.x)), static_cast<int>(std::floor(wpos.y)));
            if (scene::Tilemap* te = activeTilemap(ctx)) {
                const math::mat4 tw = ctx.scene->worldMatrix(ctx.selected);
                const int lx = static_cast<int>(std::floor(wpos.x - tw.cols[3].x));
                const int ly = static_cast<int>(std::floor(wpos.y - tw.cols[3].y));
                const scene::TileLayer* tl = te->active();
                cell = std::format("Cell ({}, {}){}{}", lx, ly, tl ? " · " : "", tl ? tl->name : "");
            }
            label(cell);
        }
        if (!ctx.is2D()) drawAxisGizmo(ctx, {max.x - pad - 38.0f, y + 40.0f}, 28.0f);
    }

    // --- Left tool strip (3D: transform tools + LOC; 2D: tile tools, mockup 05) ---
    {
        const bool flat = ctx.is2D();
        const int count = flat ? 6 : 5;
        const int rows = 6; // 2D: six tools; 3D: five tools plus the LOC label
        const float stripTop = min.y + pad + h + 10.0f;
        const float stripRoom = (max.y - pad) - stripTop;
        const float bw = ImClamp((stripRoom - 12.0f) / static_cast<float>(rows), 22.0f, m.toolStripButton);
        static constexpr std::array<const char*, 6> tools3D = {icons::kPointer, icons::kMove, icons::kRotate,
                                                               icons::kScale, icons::kSquareDashed, nullptr};
        static constexpr std::array<const char*, 6> tips3D = {"Select (Q)", "Move (W)", "Rotate (E)", "Scale (R)",
                                                              "Rect (T)", nullptr};
        static constexpr std::array<const char*, 6> tools2D = {icons::kPointer, icons::kPaintbrush, icons::kSquare,
                                                               icons::kPaintBucket, icons::kEraser, icons::kPipette};
        static constexpr std::array<const char*, 6> tips2D = {"Select", "Brush (Alt+click picks)", "Rectangle fill",
                                                              "Bucket fill", "Eraser", "Pick tile"};
        const ImVec2 p0{min.x + pad, stripTop};
        const float stripH = 6.0f + bw * static_cast<float>(rows) + 6.0f;
        dl->AddRectFilled(p0, {p0.x + bw + 8.0f, p0.y + stripH}, chipBg, m.radiusButton);
        dl->AddRect(p0, {p0.x + bw + 8.0f, p0.y + stripH}, chipBorder, m.radiusButton);
        int& current = flat ? ctx.tileTool : ctx.activeTool;
        for (int i = 0; i < count; ++i) {
            ImGui::SetCursorScreenPos({p0.x + 4.0f, p0.y + 6.0f + bw * static_cast<float>(i)});
            ImGui::PushID(i);
            const auto idx = static_cast<std::size_t>(i);
            if (ui::iconButton("##tool", flat ? tools2D[idx] : tools3D[idx], bw, flat ? tips2D[idx] : tips3D[idx],
                                      current == i)) {
                current = i;
            }
            ImGui::PopID();
        }
        if (!flat) {
            const ImVec2 lp{p0.x + 4.0f, p0.y + 6.0f + bw * 5.0f};
            const ImVec2 ts = ui::textSize(fonts().semibold, m.fontCaption, "LOC");
            ui::drawText(dl, fonts().semibold, m.fontCaption,
                         {IM_ROUND(lp.x + (bw - ts.x) * 0.5f), IM_ROUND(lp.y + (bw - ts.y) * 0.5f)}, c.textPrimary.u32(),
                         "LOC");
        }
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
