#include "SceneViewPanel.h"
#include "../app/Extensions.h"
#include "../app/FirstSteps.h"

#include <ayana/scene/Procedural.h>

#include <ayana/scene/PaintAreas.h>

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/MenuModel.h"
#include "../app/Widgets.h"
#include "../app/UiKinds.h"
#include "HierarchyPanel.h"
#include "SceneGeometry.h"
#include "SpriteSkinEdit.h"
#include "TerrainEdit.h"
#include "TilePalettePanel.h"

#include <ayana/core/Log.h>
#include <ayana/scene/Parallax.h>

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

namespace {

// A tool for what's selected: a tilemap's brushes, a collider's Edit Shape (D-324). None of its three: the transform tools.
struct TaskTool {
    const char* name = "";
    const char* icon = nullptr;
    const char* tip = nullptr;
    int tile = kTileSelect;
    EditorContext::SkinTool skin = EditorContext::SkinTool::None;
    bool scatter = false;
    EditorContext::GroundTool::Kind ground = EditorContext::GroundTool::Kind::None;
    bool usable = true;
    bool on = false;
    std::string extension; // a package's tool (D-407)
};

std::vector<TaskTool> toolsForSelected(const EditorContext& ctx) {
    std::vector<TaskTool> tools;
    const scene::Scene& s = *ctx.scene;
    const scene::EntityId e = ctx.selected;
    if (!s.exists(e) || isLocked(s, e)) return tools;
    if (!ctx.is2D()) {
        if (s.has<scene::Scatter>(e) && !ctx.playing) tools.push_back({.name = "scatter", .icon = icons::kPaintbrush, .tip = "Paint where it scatters (Alt erases)", .scatter = true});
        if (s.has<scene::Terrain3D>(e) && !ctx.playing) {
            using Ground = EditorContext::GroundTool::Kind;
            tools.push_back({.name = "ground.raise", .icon = icons::kMountain, .tip = "Raise the ground (Alt lowers it)", .ground = Ground::Raise});
            tools.push_back({.name = "ground.smooth", .icon = icons::kWaves, .tip = "Smooth the ground", .ground = Ground::Smooth});
            tools.push_back({.name = "ground.flatten", .icon = icons::kMinus, .tip = "Flatten the ground to the height where you start", .ground = Ground::Flatten});
            tools.push_back({.name = "ground.paint", .icon = icons::kPaintbrush, .tip = "Paint a layer on the ground", .ground = Ground::Paint});
            tools.push_back({.name = "ground.hole", .icon = icons::kCircleDashed, .tip = "Cut a hole in the ground (Alt closes it)", .ground = Ground::Hole});
            tools.push_back({.name = "ground.cave", .icon = icons::kPickaxe, .tip = "Dig a cave, where you look (Alt fills it)", .ground = Ground::Cave});
            if (s.has<scene::Foliage>(e)) tools.push_back({.name = "ground.plant", .icon = icons::kSprout, .tip = "Grow plants (Alt clears them)", .ground = Ground::Plant});
        }
    } else {
        if (s.has<scene::Tilemap>(e)) {
            tools.push_back({.name = "brush", .icon = icons::kPaintbrush, .tip = "Brush (Alt+click picks)", .tile = kTileBrush});
            tools.push_back({.name = "rect", .icon = icons::kSquare, .tip = "Rectangle fill", .tile = kTileRect});
            tools.push_back({.name = "fill", .icon = icons::kPaintBucket, .tip = "Bucket fill", .tile = kTileFill});
            tools.push_back({.name = "erase", .icon = icons::kEraser, .tip = "Eraser", .tile = kTileErase});
            tools.push_back({.name = "pick", .icon = icons::kPipette, .tip = "Pick tile", .tile = kTilePick});
        }
        if (s.has<scene::Collider2D>(e) || s.has<scene::ShadowCaster2D>(e) || s.has<scene::Shape2D>(e))
            tools.push_back({.name = "shape", .icon = icons::kShield, .tip = "Edit shape: the points and curves of a shape, or the edges, radius, middle or points of a collider or shadow caster", .tile = kEditCollider});
        if (const auto* skin = s.get<scene::SpriteSkin>(e); skin && skin->slots.empty() && !ctx.playing) {
            using Skin = EditorContext::SkinTool;
            tools.push_back({.name = "bones", .icon = icons::kGitBranch, .tip = "Bones: drag on the picture to add one", .skin = Skin::Bones});
            tools.push_back({.name = "weights", .icon = icons::kPaintbrush, .tip = "Weights: paint how much points follow the selected bone (Alt takes it away)",
                             .skin = Skin::Weights, .usable = !skin->points.empty() && !skin->bones.empty()});
        }
    }
    for (TaskTool& t : tools)
        t.on = t.ground != EditorContext::GroundTool::Kind::None ? ctx.ground.kind == t.ground : t.scatter ? ctx.scatterPaint : t.skin != EditorContext::SkinTool::None ? ctx.skinTool == t.skin : ctx.tileTool == t.tile;
    return tools;
}

std::vector<TaskTool> taskTools(const EditorContext& ctx) {
    std::vector<TaskTool> tools = toolsForSelected(ctx);
    if (ctx.extensions && !ctx.playing)
        for (const Extensions::Tool* t : ctx.extensions->tools()) {
            tools.push_back({.name = t->id.c_str(), .icon = t->icon, .tip = t->help.empty() ? t->name.c_str() : t->help.c_str(), .extension = t->id});
            tools.back().on = ctx.extensionTool == t->id;
        }
    return tools;
}

void pickTask(EditorContext& ctx, const TaskTool& t) {
    ctx.extensionTool = t.extension;
    ctx.tileTool = t.tile;
    ctx.skinTool = t.skin;
    ctx.scatterPaint = t.scatter;
    ctx.ground.kind = t.ground;
}

constexpr float kAxisBall = 40.0f; // the radius of the ball of axes

} // namespace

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
    ImGui::SetNextItemAllowOverlap(); // the toolbar and the tool strip lie over it, and get their own clicks
    ImGui::InvisibleButton("##viewport", avail,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    const ImVec2 ruler = rulerSize(ctx), mouse = ImGui::GetIO().MousePos; // the rulers aren't part of the scene
    ctx.viewportHovered = ImGui::IsItemHovered() && mouse.x >= min.x + ruler.x && mouse.y >= min.y + ruler.y;
    m_viewportId = ImGui::GetItemID();
    handleDrop(ctx, min, {min.x + avail.x, min.y + avail.y});
    if (ctx.viewportHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) ImGui::SetWindowFocus();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (const ImTextureID tex = ui::texture(ctx.viewportTexture)) {
        const ImTextureID id = tex;
        dl->AddImageRounded(id, min, max, {0, 0}, {1, 1}, IM_COL32_WHITE, metrics().radiusPanel - 1.0f,
                            (ImDrawFlags_RoundBottomLeft | ImDrawFlags_RoundBottomRight));
    }
    // A tool that isn't for what's selected now is put away. With nothing selected it waits: a tile can be picked first.
    if (ctx.is2D() && ctx.tileTool != kTileSelect && ctx.scene->exists(ctx.selected) &&
        std::ranges::none_of(taskTools(ctx), [&](const TaskTool& t) { return t.tile == ctx.tileTool; }))
        ctx.tileTool = kTileSelect;
    if (ctx.is2D()) {
        drawTileGrid(ctx, min, max);
        drawColliders(ctx, min, max);
        drawEffectGizmos(ctx, min, max);
        handleTileTools(ctx, min, max);
    } else {
        drawOutlines3D(ctx, min, max);
        drawSceneIcons(ctx, min, max);
    }
    drawSenseOutlines(ctx, min, max);
    drawSelectedDots(ctx, min, max);
    handleShortcuts(ctx);
    const bool locked = isLocked(*ctx.scene, ctx.selected); // selected in the Hierarchy: shown, but not changed here (D-390)
    const bool lightHot = !locked && !ctx.is2D() && m_gizmoPart < 0 && drawLightGizmo(ctx, min, max);
    const bool shaping = !ctx.is2D() && ctx.ground.kind != EditorContext::GroundTool::Kind::None; // the brush needs the place where the handles are
    const bool extension = !ctx.extensionTool.empty() && ctx.extensions && !ctx.playing;
    bool gizmoHot = extension || lightHot || (!shaping && drawTransformGizmo(ctx, min, max));
    if (extension) handleExtensionTool(ctx, min, max);
    else m_extensionHeld = false;
    ctx.deleteInTool = nullptr; // the Edit Shape tool sets it again while a polygon point is selected
    if (ctx.is2D() && ctx.tileTool == kEditCollider) gizmoHot = handleColliderTool(ctx, min, max) || gizmoHot;
    if (!locked && !ctx.is2D() && ctx.scatterPaint) gizmoHot = handleScatterBrush(ctx, min, max) || gizmoHot;
    if (!locked) gizmoHot = handleGroundTool(ctx, min, max) || gizmoHot;
    if (!locked && ctx.is2D()) gizmoHot = handleSkinTool(ctx, min, max) || gizmoHot; // a selected Sprite Skin's bones, and its tools (D-299)
    handlePicking(ctx, min, max, gizmoHot);
    drawRulers(ctx, min, max);
    drawOverlays(ctx, min, max);
    contextMenu(ctx, min, max);
}

// A right click that didn't turn the view: the menu of what's under the mouse, or of the selection (D-315).
void SceneViewPanel::contextMenu(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ImGuiIO& io = ImGui::GetIO();
    constexpr float kClick = 0.35f; // seconds: held longer, it's for flying
    if (ctx.viewportHovered && GImGui->HoveredId == m_viewportId && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !ctx.rightDragged &&
        io.MouseDownDurationPrev[ImGuiMouseButton_Right] < kClick && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16.0f) {
        const scene::EntityId under = pick(ctx, min, max, io.MousePos);
        if (under != scene::kNoEntity && !ctx.isSelected(under)) ctx.selectOnly(under);
        ImGui::OpenPopup("##sceneMenu");
    }
    if (!ui::beginPopup("##sceneMenu", 220.0f)) return;
    EditorCommands& cmd = *ctx.commands;
    const bool any = cmd.hasSelection(), can = cmd.canPlaceSelection();
    editItems(ctx, [](const std::function<void()>& run) { run(); });
    if (ui::menuItem("Duplicate", "Mod+D", false, any)) cmd.duplicateSelected();
    if (ui::menuItem("Delete", "Del", false, any)) cmd.deleteSelected();
    ui::menuSeparator();
    placeItems(ctx);
    if (ui::menuItem("Move to Closest Grid Point", nullptr, false, can)) cmd.moveToGrid();
    ui::menuSeparator();
    if (ui::beginMenu("Create")) {
        drawMenuItems(ctx.createMenu(false));
        ui::endMenu();
    }
    if (ui::beginMenu("Grid")) {
        ui::menuItem("Show Grid", "G", &ctx.showGrid);
        ui::menuItem("Snap Moves", nullptr, &ctx.snapEnabled);
        ui::menuItem("Snap Rotations", nullptr, &ctx.snapRotateEnabled);
        ui::menuItem("Snap Scales", nullptr, &ctx.snapScaleEnabled);
        ui::endMenu();
    }
    ui::menuSeparator();
    if (ui::menuItem("Add Component...", nullptr, false, any)) ctx.addComponentRequest = ctx.inspectorRequest = true;
    if (ui::menuItem("Properties...", nullptr, false, any)) ctx.inspectorRequest = true;
    ui::menuSeparator();
    if (ui::beginMenu("Transform", can)) {
        using Part = EditorCommands::ResetPart;
        if (ui::menuItem("Reset Position")) cmd.resetTransform(Part::Position);
        if (ui::menuItem("Reset Rotation")) cmd.resetTransform(Part::Rotation);
        if (ui::menuItem("Reset Scale")) cmd.resetTransform(Part::Scale);
        ui::menuSeparator();
        if (ui::menuItem("Reset All")) cmd.resetTransform(Part::All);
        ui::endMenu();
    }
    ui::endPopup();
}

// The Scatter brush (D-296): where the mouse meets a surface, the selected Scatter's cells within the brush are painted
// (Alt: unpainted) while the left button is held; its circle shows where. The Scatter then places things again.
bool SceneViewPanel::handleScatterBrush(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    scene::Scatter* sc = ctx.scene->exists(ctx.selected) ? ctx.scene->get<scene::Scatter>(ctx.selected) : nullptr;
    if (!sc || ctx.playing) {
        ctx.scatterPaint = false;
        return false;
    }
    if (!ctx.viewportHovered) return false;
    const ViewInfo v = makeView(ctx, min, max);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const std::optional<SurfaceHit> hit = hitSurface(ctx, mouseRay(ctx, v, mouse));
    if (!hit) return ImGui::IsMouseDown(ImGuiMouseButton_Left);
    // The brush's circle, on the ground, as the camera sees it.
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool erase = ImGui::GetIO().KeyAlt;
    const ImU32 ink = (erase ? colors().statusError : colors().accent).u32();
    std::vector<ImVec2> ring;
    for (int k = 0; k < 40; ++k) {
        const float a = static_cast<float>(k) / 40.0f * math::kTwoPi;
        const math::vec3 p = hit->point + math::vec3{std::cos(a), 0.0f, std::sin(a)} * ctx.scatterBrush;
        if (ImVec2 s; v.toScreen(p, s)) ring.push_back(s);
    }
    if (ring.size() > 2) dl->AddPolyline(ring.data(), static_cast<int>(ring.size()), ink, 2.0f, ImDrawFlags_Closed);
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) return false;
    const math::mat4 world = ctx.scene->worldMatrix(ctx.selected);
    const auto [nx, nz] = scene::scatterCells(*sc);
    if (sc->painted.size() != static_cast<usize>(nx * nz)) sc->painted.assign(static_cast<usize>(nx * nz), 0);
    const float cell = std::max(sc->cell, 0.25f);
    bool changed = false;
    for (i32 z = 0; z < nz; ++z)
        for (i32 x = 0; x < nx; ++x) {
            const math::vec3 local{-sc->size.x * 0.5f + (static_cast<float>(x) + 0.5f) * cell, 0.0f, -sc->size.y * 0.5f + (static_cast<float>(z) + 0.5f) * cell};
            const math::vec3 at = math::transformPoint(world, local);
            const float dx = at.x - hit->point.x, dz = at.z - hit->point.z;
            if (dx * dx + dz * dz > ctx.scatterBrush * ctx.scatterBrush) continue;
            u8& c = sc->painted[static_cast<usize>(z * nx + x)];
            const u8 want = erase ? 0 : 1;
            if (c != want) {
                c = want;
                changed = true;
            }
        }
    if (changed) {
        sc->paintedOnly = true;
        ctx.commands->markEdit("Paint Scatter");
    }
    return true;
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
        if (!ctx.isSelected(e) || !drawnInScene(ctx, e)) continue;
        const math::mat4 w = ctx.scene->worldMatrix(e);
        const math::vec2 pos{w.cols[3].x, w.cols[3].y};
        const ImVec2 center = toScreen(pos);
        const float unit = toScreen({pos.x + 1.0f, pos.y}).x - center.x; // points per world unit
        if (const scene::Light2D* light = ctx.scene->get<scene::Light2D>(e)) {
            const float grow = std::max(math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz())); // D-140
            const float reach = light->radius * grow * unit;
            if (light->angle < 360.0f) { // its cone (D-356), which points to the object's right
                const float way = -std::atan2(w.cols[0].y, w.cols[0].x), half = math::radians(std::max(light->angle, 1.0f)) * 0.5f; // y goes down here
                dl->PathLineTo(center);
                dl->PathArcTo(center, reach, way - half, way + half, 48);
                dl->PathStroke(color, 1.5f, ImDrawFlags_Closed);
            } else {
                dl->AddCircle(center, reach, color, 96, 1.5f);
            }
            dl->AddCircleFilled(center, 3.5f, color);
        }
        if (const scene::Haze2D* haze = ctx.scene->get<scene::Haze2D>(e); haze && haze->thins > 0.0f) { // from where it thins to where it's gone
            const float top = toScreen({pos.x, pos.y + haze->thins * math::length(w.cols[1].xyz())}).y;
            dl->AddLine({min.x, center.y}, {max.x, center.y}, color, 1.5f);
            dl->AddLine({min.x, top}, {max.x, top}, c.gizmoLight.withAlpha(0.5f).u32(), 1.0f);
        }
        if (const scene::CameraFollow2D* follow = ctx.scene->get<scene::CameraFollow2D>(e); follow && follow->enabled) {
            // The bounds, and the dead zone around where the camera looks (D-218).
            const auto corners = [&](math::vec2 a, math::vec2 b, ImU32 tint, float thick) {
                const ImVec2 p = toScreen({std::min(a.x, b.x), std::max(a.y, b.y)}), q = toScreen({std::max(a.x, b.x), std::min(a.y, b.y)});
                dl->AddRect(p, q, tint, 0.0f, thick);
            };
            if (follow->useBounds) corners(follow->boundsMin, follow->boundsMax, c.gizmoCamera.u32(), 1.5f);
            const math::vec2 half = follow->deadZone * 0.5f, middle = pos - follow->offset; // the target's place in it
            if (half.x > 0.0f || half.y > 0.0f) corners(middle - half, middle + half, c.gizmoCamera.withAlpha(0.5f).u32(), 1.0f);
        }
        if (const scene::Parallax2D* layer = ctx.scene->get<scene::Parallax2D>(e); layer && layer->enabled) {
            // Where one copy ends and the next begins (D-219): lines across the view, a rectangle when it repeats both ways.
            const scene::ParallaxRepeat repeat = scene::parallaxRepeat(*ctx.scene, e, ctx.textures);
            const ImVec2 a = toScreen(repeat.center - repeat.period * 0.5f), b = toScreen(repeat.center + repeat.period * 0.5f);
            const bool x = repeat.period.x > 0.0f, y = repeat.period.y > 0.0f;
            const ImU32 tint = c.gizmoCamera.u32();
            const float top = y ? b.y : min.y, bottom = y ? a.y : max.y, left = x ? a.x : min.x, right = x ? b.x : max.x;
            if (x)
                for (const float at : {a.x, b.x}) dl->AddLine({at, top}, {at, bottom}, tint, 1.5f);
            if (y)
                for (const float at : {a.y, b.y}) dl->AddLine({left, at}, {right, at}, tint, 1.5f);
        }
        if (const scene::AudioSource* sound = ctx.scene->get<scene::AudioSource>(e);
            sound && sound->space != scene::SoundSpace::Everywhere) { // full volume inside, silent outside (D-209)
            const ImU32 soundColor = c.gizmoSound.u32();
            dl->AddCircle(center, sound->nearDistance * unit, c.gizmoSound.withAlpha(0.5f).u32(), 96, 1.0f);
            dl->AddCircle(center, std::max(sound->nearDistance, sound->farDistance) * unit, soundColor, 96, 1.5f);
            dl->AddCircleFilled(center, 3.5f, soundColor);
        }
        if (const scene::AudioZone* zone = ctx.scene->get<scene::AudioZone>(e)) { // where it's all there, and how far it's heard (D-366)
            const math::vec2 scale{math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz())};
            const math::vec2 x = scale.x > 1e-6f ? math::vec2{w.cols[0].x, w.cols[0].y} / scale.x : math::vec2{1, 0}, y = scale.y > 1e-6f ? math::vec2{w.cols[1].x, w.cols[1].y} / scale.y : math::vec2{0, 1};
            for (const float more : {0.0f, std::max(zone->fade, 0.0f)}) {
                const ImU32 tint = c.gizmoSound.withAlpha(more > 0.0f ? 0.5f : 1.0f).u32();
                if (zone->shape == scene::AudioZoneShape::Ball) {
                    dl->AddCircle(center, (std::abs(zone->radius) * std::max(scale.x, scale.y) + more) * unit, tint, 96, more > 0.0f ? 1.0f : 1.5f);
                    continue;
                }
                const math::vec2 a = x * (std::abs(zone->size.x) * scale.x * 0.5f + more), b = y * (std::abs(zone->size.y) * scale.y * 0.5f + more), mid{pos.x, pos.y};
                dl->AddQuad(toScreen(mid - a - b), toScreen(mid + a - b), toScreen(mid + a + b), toScreen(mid - a + b), tint, more > 0.0f ? 1.0f : 1.5f);
            }
        }
        if (const scene::Water2D* water = ctx.scene->get<scene::Water2D>(e)) {
            // Its rectangle (as the renderer places it: scaled, not turned), the waterline heavier, and dashes up
            // to how high its reflection reaches (D-143).
            const math::vec2 scale{math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz())};
            const math::vec2 mid{pos.x + water->offset.x * scale.x, pos.y + water->offset.y * scale.y};
            const math::vec2 half{water->size.x * scale.x * 0.5f, water->size.y * scale.y * 0.5f};
            const float depth = half.y * 2.0f;
            const float band = water->fade > 0.0f ? std::min(depth, 1.0f / water->fade) : depth;
            const ImVec2 a = toScreen({mid.x - half.x, mid.y + half.y}), b = toScreen({mid.x + half.x, mid.y - half.y});
            const ImU32 waterColor = c.gizmoWater.u32();
            if (water->shape == scene::Water2DShape::Ellipse) { // the oval, inside a faint rectangle
                const ImVec2 mid2{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
                dl->AddEllipse(mid2, {(b.x - a.x) * 0.5f, (b.y - a.y) * 0.5f}, waterColor, 0.0f, 64, 1.5f);
                dl->AddRect(a, b, (waterColor & 0x00FFFFFFu) | 0x50000000u, 0.0f, 1.0f);
            } else {
                dl->AddRect(a, b, waterColor, 0.0f, 1.5f);
            }
            dl->AddLine(a, {b.x, a.y}, waterColor, 3.0f);
            const float reach = toScreen({mid.x, mid.y + half.y + band}).y;
            for (float y = a.y - 6.0f; y > reach; y -= 8.0f) { // the reflected band's sides, dashed
                const float y1 = std::max(reach, y - 4.0f);
                dl->AddLine({a.x, y}, {a.x, y1}, waterColor, 1.0f);
                dl->AddLine({b.x, y}, {b.x, y1}, waterColor, 1.0f);
            }
        }
        if (const scene::ParticleEmitter2D* emitter = ctx.scene->get<scene::ParticleEmitter2D>(e)) {
            // The spawn shape, turned and scaled with the object (at least a small mark), and an arrow along the
            // emission direction (or out from the middle, when particles leave outward).
            const float turn = std::atan2(w.cols[0].y, w.cols[0].x);
            const math::vec2 scale{math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz())};
            const auto at = [&](math::vec2 local) { // a point in the object's frame, on screen
                const math::vec2 q{local.x * scale.x, local.y * scale.y};
                const float cs = std::cos(turn), sn = std::sin(turn);
                return toScreen({pos.x + q.x * cs - q.y * sn, pos.y + q.x * sn + q.y * cs});
            };
            using Shape = scene::ParticleEmitter2D::ParticleShape;
            if (emitter->shape == Shape::Box) {
                const float hw = std::abs(emitter->spawnArea.x) * 0.5f, hh = std::abs(emitter->spawnArea.y) * 0.5f;
                if (hw * scale.x * unit < 5.0f && hh * scale.y * unit < 5.0f) {
                    dl->AddRect({center.x - 5.0f, center.y - 5.0f}, {center.x + 5.0f, center.y + 5.0f}, color, 0.0f, 1.5f);
                } else {
                    const ImVec2 corners[4] = {at({-hw, -hh}), at({hw, -hh}), at({hw, hh}), at({-hw, hh})};
                    dl->AddPolyline(corners, 4, color, 1.5f, ImDrawFlags_Closed);
                }
            } else {
                constexpr int kSegments = 64;
                std::array<ImVec2, kSegments> ring{};
                const float r = std::max(0.0f, emitter->spawnRadius);
                for (int i = 0; i < kSegments; ++i) {
                    const float a = static_cast<float>(i) / kSegments * 2.0f * math::kPi;
                    ring[static_cast<usize>(i)] = at({std::cos(a) * r, std::sin(a) * r});
                }
                dl->AddPolyline(ring.data(), kSegments, color, emitter->shape == Shape::Ring ? 2.5f : 1.5f,
                                ImDrawFlags_Closed);
            }
            const float angle = turn + math::radians(emitter->direction);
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

// The cells of the selected tilemap in view, when they aren't the squares that the view's own grid has (D-377).
void SceneViewPanel::drawTileGrid(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const scene::Tilemap* map = ctx.showGrid ? activeTilemap(ctx) : nullptr;
    if (!map || map->grid == scene::TileGridShape::Square) return;
    const scene::TileGrid grid = map->cells();
    const render::Camera2D& cam = *ctx.camera2D;
    const math::vec2 view{max.x - min.x, max.y - min.y};
    const float fb = ctx.framebufferScale;
    const math::mat4 world = ctx.scene->worldMatrix(ctx.selected);
    const math::vec2 origin{world.cols[3].x, world.cols[3].y}, scale{math::length(world.cols[0].xyz()), math::length(world.cols[1].xyz())};
    if (scale.x < 1e-6f || scale.y < 1e-6f) return;
    const math::vec2 a = cam.screenToWorld({0.0f, view.y}, view, fb), b = cam.screenToWorld({view.x, 0.0f}, view, fb);
    const math::vec2 low{(a.x - origin.x) / scale.x, (a.y - origin.y) / scale.y}, high{(b.x - origin.x) / scale.x, (b.y - origin.y) / scale.y};
    const auto toScreen = [&](math::vec2 p) {
        const math::vec2 at = cam.worldToScreen({origin.x + p.x * scale.x, origin.y + p.y * scale.y}, view, fb);
        return ImVec2{min.x + at.x, min.y + at.y};
    };
    const float cell = toScreen({1.0f, 0.0f}).x - toScreen({0.0f, 0.0f}).x;
    if (cell < 8.0f) return; // too small to tell apart
    const ImU32 color = colors().viewportCellLine.u32();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    const scene::CellRect in = grid.cellsIn(low, high);
    if (!grid.hexagonal()) { // lines right across
        const auto line = [&](scene::CellCorner from, scene::CellCorner to) { dl->AddLine(toScreen(grid.point(from)), toScreen(grid.point(to)), color); };
        for (i32 x = in.x0; x <= in.x1 + 1; ++x) line({x, in.y0}, {x, in.y1 + 1});
        for (i32 y = in.y0; y <= in.y1 + 1; ++y) line({in.x0, y}, {in.x1 + 1, y});
    } else
        for (i32 y = in.y0; y <= in.y1; ++y)
            for (i32 x = in.x0; x <= in.x1; ++x) { // three sides each; its neighbors have the others
                const std::vector<scene::CellCorner> corners = grid.corners(x, y);
                const ImVec2 points[4] = {toScreen(grid.point(corners[0])), toScreen(grid.point(corners[1])), toScreen(grid.point(corners[2])), toScreen(grid.point(corners[3]))};
                dl->AddPolyline(points, 4, color, 1.0f);
            }
    dl->PopClipRect();
}

void SceneViewPanel::handleTileTools(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ThemeColors& c = colors();
    scene::Tilemap* tilemap = activeTilemap(ctx);
    scene::TileLayer* layer = tilemap ? tilemap->active() : nullptr;
    if (!layer || ctx.tileTool == kTileSelect || ctx.tileTool == kEditCollider) {
        m_painting = false;
        return;
    }
    const scene::Tileset tiles = tilemap->tilesetOf(*layer);
    ctx.brushTile = std::clamp(ctx.brushTile, 0, std::max(0, tiles.count() - 1)); // another layer's set may be smaller
    if (std::ranges::any_of(ctx.brushStamp.tiles, [&](i32 t) { return t >= tiles.count(); })) ctx.setBrush({1, 1, {ctx.brushTile}});
    const scene::TileStamp stamp = ctx.stamping() ? ctx.brushStamp : scene::TileStamp{1, 1, {ctx.brushTile}};
    const std::vector<assets::TileTerrain>& terrains = ctx.terrainsOf(tiles.texture);
    const i32 terrain = ctx.terrainBrush(tiles.texture); // picks the tiles, and fits the ones around them again (D-223)
    // Or an area of the map's tileset, whose rules paint every layer they name (D-283). It may add layers, so `layer` is
    // found again after it.
    const i32 area = ctx.areaBrush(tilemap->tileset);
    const auto paintArea = [&](i32 which, std::span<const std::pair<i32, i32>> cells) {
        std::vector<std::string> errors;
        const auto terrainsOf = [&](const std::string& set) -> const std::vector<assets::TileTerrain>& { return ctx.terrainsOf(set); };
        scene::paintArea(*tilemap, ctx.areasOf(tilemap->tileset), terrainsOf, which, cells, &errors);
        for (const std::string& e : errors) log::warn("Area: {}", e);
        layer = tilemap->active();
        ctx.commands->markEdit();
    };
    const render::Camera2D& cam = *ctx.camera2D;
    const math::vec2 view{max.x - min.x, max.y - min.y};
    const float fb = ctx.framebufferScale;
    const math::mat4 world = ctx.scene->worldMatrix(ctx.selected);
    const math::vec2 origin{world.cols[3].x, world.cols[3].y};
    const math::vec2 scale{math::length(world.cols[0].xyz()), math::length(world.cols[1].xyz())};

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (!ImGui::IsMousePosValid(&mouse)) return; // no pointer (it left the window): no cell; a stroke resumes on return
    const math::vec2 wp = cam.screenToWorld({mouse.x - min.x, mouse.y - min.y}, view, fb);
    const scene::TileGrid grid = tilemap->cells();
    const auto [cx, cy] = grid.at({(wp.x - origin.x) / scale.x, (wp.y - origin.y) / scale.y});
    const auto toScreen = [&](math::vec2 p) { // from the map's own space
        const math::vec2 at = cam.worldToScreen({origin.x + p.x * scale.x, origin.y + p.y * scale.y}, view, fb);
        return ImVec2{min.x + at.x, min.y + at.y};
    };

    // Only when the press lands on the viewport itself (not on an overlay chip).
    const bool overViewport = ctx.viewportHovered && GImGui->HoveredId == m_viewportId;
    const bool alt = ImGui::GetIO().KeyAlt;
    const int tool = m_painting ? m_strokeTool : (ctx.tileTool == kTileBrush && alt) ? kTilePick : ctx.tileTool;
    // The stamp's bottom left cell: the mouse is in its middle. While a stroke goes on it moves by whole blocks from where
    // that began, so a drag puts them side by side instead of cutting into the last one.
    const auto corner = [&](i32 at, i32 start, i32 size) {
        const i32 first = (m_painting ? start : at) - (size - 1) / 2;
        return first + static_cast<i32>(std::floor(static_cast<float>(at - first) / static_cast<float>(size))) * size;
    };
    const i32 sx = corner(cx, m_rectStart[0], stamp.width), sy = corner(cy, m_rectStart[1], stamp.height);
    if (overViewport && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_painting = true;
        m_strokeTool = tool;
        m_rectStart[0] = cx;
        m_rectStart[1] = cy;
        m_lastCell[0] = INT32_MIN;
        if (tool == kTileFill && area >= 0) { // the cells of the same area that touch
            const i32 was = scene::areaAt(*tilemap, cx, cy);
            std::vector<std::pair<i32, i32>> cells;
            const scene::TileLayer* areas = nullptr;
            for (const scene::TileLayer& l : tilemap->layers)
                if (l.name == scene::kAreasLayer) areas = &l;
            if (areas) cells = areas->connected(cx, cy, 2, [&](i32 v) { return v == was; }, grid);
            else cells = layer->connected(cx, cy, 2, [&](i32) { return true; }, grid);
            paintArea(area, cells);
            m_painting = false;
        } else if (tool == kTileFill) {
            if (terrain >= 0) { // a terrain's cells go together, whatever tiles they have
                const i32 target = layer->get(cx, cy), kind = scene::terrainOf(terrains, target);
                const auto cells = layer->connected(cx, cy, 2, [&](i32 tile) {
                    return kind >= 0 ? scene::terrainOf(terrains, tile) == kind : tile == target;
                }, grid);
                scene::paintTerrain(*layer, terrains, terrain, cells);
            } else {
                for (const auto& [x, y] : layer->connected(cx, cy, 2, grid)) layer->paint(x, y, x, y, stamp, cx, cy);
            }
            ctx.commands->markEdit();
            m_painting = false;
        }
    }
    if (m_painting && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if ((tool == kTileBrush || tool == kTileErase) && (cx != m_lastCell[0] || cy != m_lastCell[1])) {
            if (area >= 0) {
                const std::pair<i32, i32> cell{cx, cy};
                paintArea(tool == kTileErase ? -1 : area, {&cell, 1});
                m_lastCell[0] = cx;
                m_lastCell[1] = cy;
            } else if (terrain >= 0) {
                const std::pair<i32, i32> cell{cx, cy};
                scene::paintTerrain(*layer, terrains, tool == kTileErase ? -1 : terrain, {&cell, 1});
            } else if (tool == kTileErase) {
                layer->erase(cx, cy);
            } else {
                layer->paint(sx, sy, sx + stamp.width - 1, sy + stamp.height - 1, stamp, sx, sy);
            }
            ctx.commands->markEdit();
            m_lastCell[0] = cx;
            m_lastCell[1] = cy;
        }
    }
    if (m_painting && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (tool == kTileRect) {
            const i32 x0 = std::min(m_rectStart[0], cx), y0 = std::min(m_rectStart[1], cy);
            if (area >= 0) {
                std::vector<std::pair<i32, i32>> cells;
                for (i32 y = y0; y <= std::max(m_rectStart[1], cy); ++y)
                    for (i32 x = x0; x <= std::max(m_rectStart[0], cx); ++x) cells.push_back({x, y});
                paintArea(area, cells);
            } else if (terrain >= 0) {
                std::vector<std::pair<i32, i32>> cells;
                for (i32 y = y0; y <= std::max(m_rectStart[1], cy); ++y)
                    for (i32 x = x0; x <= std::max(m_rectStart[0], cx); ++x) cells.push_back({x, y});
                scene::paintTerrain(*layer, terrains, terrain, cells);
            } else {
                layer->paint(m_rectStart[0], m_rectStart[1], cx, cy, stamp, x0, y0);
            }
            ctx.commands->markEdit();
        } else if (tool == kTilePick) { // a tile, or the block that was dragged over
            scene::TileStamp picked = layer->copy(m_rectStart[0], m_rectStart[1], cx, cy);
            if (std::ranges::any_of(picked.tiles, [](i32 t) { return t != scene::TileLayer::kEmpty; })) {
                ctx.setBrush(std::move(picked));
                ctx.tileTool = kTileBrush;
            }
        }
        m_painting = false;
    }

    // --- Preview ---
    if (!ctx.viewportHovered && !m_painting) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    const bool rectDrag = (tool == kTileRect || tool == kTilePick) && m_painting;
    const bool block = tool == kTileBrush; // the whole stamp under the mouse
    const scene::CellRect r = rectDrag ? scene::CellRect{std::min(m_rectStart[0], cx), std::min(m_rectStart[1], cy), std::max(m_rectStart[0], cx), std::max(m_rectStart[1], cy)}
                              : block ? scene::CellRect{sx, sy, sx + stamp.width - 1, sy + stamp.height - 1} : scene::CellRect{cx, cy, cx, cy};
    const render::CachedTexture* tex = ctx.textures ? ctx.textures->get(tiles.texture) : nullptr;
    if (tool != kTileErase && tool != kTilePick && tex && !tex->failed) {
        if (const ImTextureID native = ui::texture(tex->preview)) {
            for (i32 y = 0; y < (block ? stamp.height : 1); ++y)
                for (i32 x = 0; x < (block ? stamp.width : 1); ++x) {
                    const i32 tile = terrain < 0 ? stamp.at(x, y)
                                                 : scene::terrainTile(terrains[static_cast<usize>(terrain)],
                                                                      scene::terrainNeighbors(*layer, terrains, terrain, cx, cy), cx, cy);
                    if (tile == scene::TileLayer::kEmpty) continue;
                    const math::vec4 uv = tiles.uv(scene::TileLayer::plain(tile), tex->width, tex->height);
                    const i32 px = block ? sx + x : cx, py = block ? sy + y : cy;
                    const math::vec2 low = grid.center(px, py) - math::vec2{0.5f, grid.height * 0.5f} + layer->tileOffset; // as it will be drawn
                    const ImVec2 a = toScreen({low.x, low.y + layer->tileSize.y}), b = toScreen({low.x + layer->tileSize.x, low.y});
                    dl->AddImage(native, a, b, {uv.x, uv.y}, {uv.z, uv.w}, c.viewportBrushTint.u32());
                }
        }
    }
    const ImU32 outline = tool == kTileErase ? c.statusError.u32() : c.viewportBrushOutline.u32();
    // Dashed outline (mockup 05).
    const auto dashed = [&](ImVec2 a, ImVec2 b) {
        const float len = ImSqrt(ImLengthSqr(ImVec2(b.x - a.x, b.y - a.y)));
        for (float t = 0.0f; t < len; t += 6.0f)
            dl->AddLine(ImLerp(a, b, t / len), ImLerp(a, b, ImMin(t + 3.5f, len) / len), outline, 1.5f);
    };
    scene::TileLayer marked; // the cells inside the outline
    if (!grid.hexagonal()) { // its corners are enough, however large it is
        const scene::CellCorner corners[4] = {{r.x0, r.y0}, {r.x1 + 1, r.y0}, {r.x1 + 1, r.y1 + 1}, {r.x0, r.y1 + 1}};
        for (int i = 0; i < 4; ++i) dashed(toScreen(grid.point(corners[i])), toScreen(grid.point(corners[(i + 1) % 4])));
    } else if ((i64{r.x1} - r.x0 + 1) * (i64{r.y1} - r.y0 + 1) <= 4096) {
        marked.fillRect(r.x0, r.y0, r.x1, r.y1, 0);
        for (const std::vector<scene::CellCorner>& loop : scene::outlineCells(marked, grid))
            for (usize i = 0; i < loop.size(); ++i) dashed(toScreen(grid.point(loop[i])), toScreen(grid.point(loop[(i + 1) % loop.size()])));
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

    // --- Toolbar (D-074, Unreal-like): [☰] [2D] [Projection ▾] [Lit ▾] [Show ▾] ......... [move] [rotate] [scale] snap ---
    render::Camera2D& cam2 = *ctx.camera2D;
    const ImVec2 ruler = rulerSize(ctx);
    const float y0 = min.y + ruler.y + pad;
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
        dl->AddRectFilled(p, {p.x + w, p.y + h}, bg, metrics().radiusOverlayChip);
        dl->AddRect(p, {p.x + w, p.y + h}, on ? c.accent.withAlpha(0.6f).u32() : chipBorder, metrics().radiusOverlayChip);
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
        dl->AddRectFilled(p, q, chipBg, metrics().radiusOverlayChip);
        if (on) dl->AddRectFilled(p, {p.x + iconW, q.y}, c.bgSelected.u32(), metrics().radiusOverlayChip, (ImDrawFlags_RoundTopLeft | ImDrawFlags_RoundBottomLeft));
        if (hoverIcon) dl->AddRectFilled(p, {p.x + iconW, q.y}, c.bgHover.u32(), metrics().radiusOverlayChip, (ImDrawFlags_RoundTopLeft | ImDrawFlags_RoundBottomLeft));
        if (hoverValue) dl->AddRectFilled({p.x + iconW, p.y}, q, c.bgHover.u32(), metrics().radiusOverlayChip, (ImDrawFlags_RoundTopRight | ImDrawFlags_RoundBottomRight));
        dl->AddRect(p, q, on ? c.accent.withAlpha(0.6f).u32() : chipBorder, metrics().radiusOverlayChip);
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
        if (opened) ui::openMenu(menu);
        return q.x;
    };

    // Left group.
    ImGui::SetCursorScreenPos({min.x + ruler.x + pad, y0});
    if (pill("##viewMenu", icons::kMenu, {}, false, false, "View options")) ui::openMenu("##viewOptions");
    ImGui::SameLine(0.0f, 6.0f);
    // 2D or 3D, on the view itself as in Unity (D-313; it was in the top bar).
    if (pill("##2d", nullptr, "2D", false, ctx.is2D(), ctx.is2D() ? "Back to the 3D view (2)" : "2D view (2)"))
        ctx.dimension = ctx.is2D() ? 0 : 1;
    ui::debugRect("scene.2d");
    if (!ctx.is2D()) {
        ImGui::SameLine(0.0f, 6.0f);
        if (pill("##projection", icons::kCuboid, kSceneViewSides[static_cast<int>(ctx.viewSide)], true, false, "Projection"))
            ui::openMenu("##projectionMenu");
        ui::debugRect("scene.projection");
    }
    ImGui::SameLine(0.0f, 6.0f);
    static constexpr const char* kShading[] = {"Lit", "Unlit", "Wireframe"};
    const int shading = ctx.is2D() ? (ctx.sceneLighting2D ? 0 : 1) : static_cast<int>(ctx.shading3D);
    if (pill("##lit", shading == 2 ? icons::kBox : icons::kSun, kShading[shading], true, false, ctx.is2D() ? "2D lights and bloom" : "How meshes are shown"))
        ui::openMenu("##litMenu");
    ui::debugRect("scene.shading");
    ImGui::SameLine(0.0f, 6.0f);
    if (pill("##show", icons::kEye, "Show", true, false, "What the view shows")) ui::openMenu("##showMenu");

    // Right group: snapping per transform.
    {
        const auto valueW = [&](const std::string& v) { return ui::textSize(fonts().mono, m.fontMono, v).x + 26.0f + h + 2.0f; };
        const std::string mv = ctx.snapMove < 0.1f ? std::string("1/16") : std::format("{:g}", ctx.snapMove);
        const std::string rv = std::format("{:g}°", ctx.snapAngleDegrees);
        const std::string sv = std::format("{:g}", ctx.snapScale);
        const float total = valueW(mv) + 6.0f + (ctx.is2D() ? 0.0f : valueW(rv) + 6.0f + valueW(sv));
        if (!ctx.is2D()) { // putting things on what's there
            ImGui::SetCursorScreenPos({max.x - pad - total - 6.0f - (m.iconSize + 36.0f), y0});
            if (pill("##snapSurface", icons::kMagnet, {}, true, ctx.snapSurface, "Surface snapping: drag the middle of the Move gizmo (Shift inverts). Hold V to snap a corner to another"))
                ui::openMenu("##snapSurfaceMenu");
            ui::debugRect("scene.surface");
        }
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
        // Perspective and the flat views are the 3D view's (TODO 3.14).
        static constexpr const char* kKeys[] = {"Num 5", "Num 7", "Ctrl+Num 7", "Num 1", "Ctrl+Num 1", "Num 3", "Ctrl+Num 3"};
        for (int i = 0; i < 7; ++i) {
            if (i == 1) ui::menuSeparator();
            if (ui::menuItem(kSceneViewSides[i], kKeys[i], !ctx.is2D() && static_cast<int>(ctx.viewSide) == i)) {
                ctx.dimension = 0;
                if (ctx.setViewSide) ctx.setViewSide(static_cast<SceneViewSide>(i));
            }
            ui::debugRect(std::format("scene.view.{}", kSceneViewSides[i]));
        }
        ui::endPopup();
    }
    if (ui::beginPopup("##litMenu")) {
        for (int i = 0; i < (ctx.is2D() || !ctx.device->info().wireframe ? 2 : 3); ++i) {
            if (ui::menuItem(kShading[i], nullptr, shading == i)) {
                if (ctx.is2D()) ctx.sceneLighting2D = i == 0;
                else ctx.shading3D = static_cast<render::Shading>(i);
            }
            ui::debugRect(std::format("scene.shading.{}", kShading[i]));
        }
        ui::endPopup();
    }
    if (ui::beginPopup("##showMenu")) {
        ui::menuItem("Grid", "G", &ctx.showGrid);
        ui::menuItem("Pixel Grid", nullptr, &ctx.showPixelGrid, ctx.is2D());
        ui::menuItem("Rulers", nullptr, &ctx.showRulers, ctx.is2D());
        ui::menuItem("All Colliders", nullptr, &ctx.showColliders);
        ui::menuItem("Shadow Casters", nullptr, &ctx.showShadowCasters);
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
    if (ui::beginPopup("##snapSurfaceMenu")) {
        ui::menuItem("Snap to Surfaces", nullptr, &ctx.snapSurface);
        ui::menuItem("Turn to the Surface", nullptr, &ctx.snapSurfaceTurn, ctx.snapSurface);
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
            if (!ctx.is2D()) label(std::format("{} meshes · {} hidden · {} outside the view", st.meshes - std::min(st.meshes, st.meshesHidden), st.meshesHidden, st.meshesOutside));
            if (!ctx.is2D() && (st.virtualTriangles > 0 || st.virtualBuilding)) // virtualized geometry (D-289)
                label(st.virtualBuilding ? std::string("Making the rock's clusters...")
                                         : std::format("{} clusters · {} triangles virtualized", st.virtualClusters, st.virtualTriangles));
        }
        // The hovered cell, while a tile tool (not Select) is active.
        if (ctx.is2D() && ctx.showCellCoords && ctx.tileTool != 0 && ctx.viewportHovered) {
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const math::vec2 wpos = cam2.screenToWorld({mouse.x - min.x, mouse.y - min.y}, {max.x - min.x, max.y - min.y},
                                                       ctx.framebufferScale);
            std::string cell = std::format("Cell ({}, {})", cellAt(wpos.x), cellAt(wpos.y));
            if (scene::Tilemap* te = activeTilemap(ctx)) {
                const math::mat4 tw = ctx.scene->worldMatrix(ctx.selected);
                const math::vec2 size{std::max(math::length(tw.cols[0].xyz()), 1e-6f), std::max(math::length(tw.cols[1].xyz()), 1e-6f)};
                const auto [lx, ly] = te->cells().at({(wpos.x - tw.cols[3].x) / size.x, (wpos.y - tw.cols[3].y) / size.y});
                const scene::TileLayer* tl = te->active();
                cell = std::format("Cell ({}, {}){}{}", lx, ly, tl ? " · " : "", tl ? tl->name : "");
            }
            label(cell);
        }
        if (!ctx.is2D()) {
            drawAxisGizmo(ctx, {max.x - pad - kAxisBall, y + kAxisBall});
            drawViewButtons(ctx, {max.x - pad - kAxisBall, y + 2.0f * kAxisBall + 8.0f}, max.y - pad);
        }
    }

    // --- Left tool strip: the transform tools, then the ones for what's selected (D-324) ---
    {
        const bool flat = ctx.is2D();
        const std::vector<TaskTool> tasks = taskTools(ctx);
        const bool working = std::ranges::any_of(tasks, &TaskTool::on);
        const float stripTop = min.y + ruler.y + pad + h + 10.0f;
        const float rule = tasks.empty() ? 0.0f : 9.0f; // the line between the two groups
        const int rows = 5 + (flat ? 0 : 1) + static_cast<int>(tasks.size()); // 3D: the LOC label too
        const float bw = ImClamp((max.y - pad - stripTop - 12.0f - rule) / static_cast<float>(rows), 22.0f, m.toolStripButton);
        static constexpr std::array kTools = {std::pair{icons::kPointer, "Select"}, std::pair{icons::kMove, "Move"}, std::pair{icons::kRotate, "Rotate"},
                                              std::pair{icons::kScale, "Scale"}, std::pair{icons::kSquareDashed, "Rect"}};
        const ImVec2 p0{min.x + ruler.x + pad, stripTop};
        const float stripH = 12.0f + rule + bw * static_cast<float>(rows);
        dl->AddRectFilled(p0, {p0.x + bw + 8.0f, p0.y + stripH}, chipBg, m.radiusButton);
        dl->AddRect(p0, {p0.x + bw + 8.0f, p0.y + stripH}, chipBorder, m.radiusButton);
        ImVec2 at{p0.x + 4.0f, p0.y + 6.0f};
        for (int i = 0; i < static_cast<int>(kTools.size()); ++i) {
            ImGui::SetCursorScreenPos(at);
            ImGui::PushID(i);
            const auto& [glyph, tip] = kTools[static_cast<usize>(i)];
            const std::string& keys = ctx.toolKeys[static_cast<usize>(i)];
            if (ui::iconButton("##tool", glyph, bw, keys.empty() ? tip : std::format("{} ({})", tip, ui::menuShortcut("=" + keys)).c_str(), !working && ctx.activeTool == i)) {
                ctx.activeTool = i;
                pickTask(ctx, {});
            }
            ui::debugRect(std::format("scene.tool.{}", i));
            ImGui::PopID();
            at.y += bw;
        }
        if (!flat) {
            const ImVec2 lp = at;
            const char* label = ctx.localAxes ? "LOC" : "WLD";
            const ImVec2 ts = ui::textSize(fonts().semibold, m.fontCaption, label);
            ImGui::SetCursorScreenPos(lp);
            if (ImGui::InvisibleButton("##axes", {bw, bw})) ctx.localAxes = !ctx.localAxes;
            ui::debugRect("scene.axes", lp, {lp.x + bw, lp.y + bw});
            if (ImGui::IsItemHovered()) {
                dl->AddRectFilled(lp, {lp.x + bw, lp.y + bw}, c.bgHover.u32(), m.radiusButton);
                const std::string keys = ui::menuShortcut("X");
                ImGui::SetTooltip("%s%s", ctx.localAxes ? "Local: the gizmo turns with the object" : "World: the gizmo stays along the world's axes",
                                  keys.empty() ? "" : std::format(" ({})", keys).c_str());
            }
            ui::drawText(dl, fonts().semibold, m.fontCaption,
                         {IM_ROUND(lp.x + (bw - ts.x) * 0.5f), IM_ROUND(lp.y + (bw - ts.y) * 0.5f)}, c.textPrimary.u32(),
                         label);
            at.y += bw;
        }
        if (!tasks.empty()) dl->AddLine({at.x + 3.0f, at.y + 4.5f}, {at.x + bw - 3.0f, at.y + 4.5f}, c.borderDashed.u32());
        at.y += rule;
        for (const TaskTool& t : tasks) {
            ImGui::SetCursorScreenPos(at);
            ImGui::PushID(t.name);
            ImGui::BeginDisabled(!t.usable);
            if (ui::iconButton("##task", t.icon, bw, t.tip, t.on)) pickTask(ctx, t.on ? TaskTool{} : t); // again: done with it
            ImGui::EndDisabled();
            ui::debugRect(std::format("scene.task.{}", t.name));
            ImGui::PopID();
            at.y += bw;
        }
    }

    // --- Particle preview chip (D-139): the selected emitter's live count, Restart and Pause / Play ---
    scene::ParticleEmitter2D* emitter = ctx.is2D() && ctx.scene->exists(ctx.selected)
                                            ? ctx.scene->get<scene::ParticleEmitter2D>(ctx.selected)
                                            : nullptr;
    if (emitter) {
        const std::string count = std::format("{} / {}", emitter->state.particles.size(), emitter->maxParticles);
        ImFont* font = fonts().mono;
        const ImVec2 ts = ui::textSize(font, m.fontMono, count);
        const bool paused = !ctx.playing && ctx.particlesPaused;
        const int buttons = ctx.playing ? 1 : 2;
        const float w = 12.0f + ts.x + 8.0f + (h + 2.0f) * static_cast<float>(buttons) + 4.0f;
        const ImVec2 p0{max.x - pad - w, max.y - pad - h};
        dl->AddRectFilled(p0, {p0.x + w, p0.y + h}, chipBg, metrics().radiusOverlayChip);
        dl->AddRect(p0, {p0.x + w, p0.y + h}, chipBorder, metrics().radiusOverlayChip);
        ui::drawText(dl, font, m.fontMono, {p0.x + 12.0f, IM_ROUND(p0.y + (h - ts.y) * 0.5f)}, c.textSecondary.u32(),
                     count);
        ImGui::SetCursorScreenPos({p0.x + 12.0f + ts.x + 8.0f, p0.y + 1.0f});
        if (ui::iconButton("##particlesRestart", icons::kRefreshCw, h - 2.0f, "Restart the effect"))
            ctx.scene->restartParticles(ctx.selected);
        if (!ctx.playing) {
            ImGui::SameLine(0.0f, 2.0f);
            if (ui::iconButton("##particlesPause", paused ? icons::kPlay : icons::kPause, h - 2.0f,
                               paused ? "Play the preview" : "Pause the preview", paused))
                ctx.particlesPaused = !ctx.particlesPaused;
        }
    }
    FirstSteps::draw(ctx, min, max, emitter ? h + 8.0f : 0.0f);
}

void SceneViewPanel::drawAxisGizmo(EditorContext& ctx, ImVec2 center) {
    using Side = SceneViewSide;
    const ThemeColors& c = colors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const math::mat4 view = ctx.camera->view();
    struct End {
        math::vec3 dir;
        Color color;
        const char* label;
        Side side, opposite;
        const char* keys;
        float depth = 0;
        ImVec2 at{};
    };
    std::array<End, 6> ends = {End{{1, 0, 0}, c.axisX, "X", Side::Right, Side::Left, "Num 3"}, End{{-1, 0, 0}, c.axisX, "-X", Side::Left, Side::Right, "Ctrl+Num 3"},
                               End{{0, 1, 0}, c.axisY, "Y", Side::Top, Side::Bottom, "Num 7"}, End{{0, -1, 0}, c.axisY, "-Y", Side::Bottom, Side::Top, "Ctrl+Num 7"},
                               End{{0, 0, 1}, c.axisZ, "Z", Side::Front, Side::Back, "Num 1"}, End{{0, 0, -1}, c.axisZ, "-Z", Side::Back, Side::Front, "Ctrl+Num 1"}};
    constexpr float kEnd = 9.0f, kReach = kAxisBall - kEnd - 2.0f;
    for (End& e : ends) {
        const math::vec3 v = math::transformDir(view, e.dir);
        e.depth = v.z;
        e.at = {center.x + v.x * kReach, center.y - v.y * kReach};
    }
    std::ranges::sort(ends, {}, &End::depth); // the nearest last, over the others

    ImGui::SetCursorScreenPos({center.x - kAxisBall, center.y - kAxisBall});
    const bool released = ImGui::InvisibleButton("##axisBall", {2.0f * kAxisBall, 2.0f * kAxisBall});
    ui::debugRect("scene.axisBall");
    const bool over = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    if (ImGui::IsItemActivated()) m_axisDragged = false;
    if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f)) m_axisDragged = true;
    if (active && m_axisDragged) ctx.viewDrag = render::ViewDrag::Orbit;

    const End* under = nullptr;
    if (const ImVec2 mouse = ImGui::GetIO().MousePos; over && !(active && m_axisDragged))
        for (const End& e : ends)
            if (std::hypot(mouse.x - e.at.x, mouse.y - e.at.y) <= kEnd + 1.0f) under = &e;

    if (over || active) dl->AddCircleFilled(center, kAxisBall, c.gizmoCenter.withAlpha(0.16f).u32(), 48);
    for (const End& e : ends) {
        const bool minus = e.label[0] == '-';
        // What points away is a little fainter.
        const Color ink = e.color.withAlpha(0.72f + 0.28f * std::clamp(e.depth + 1.0f, 0.0f, 1.0f));
        if (minus) {
            dl->AddCircleFilled(e.at, kEnd, e.color.withAlpha(0.22f).u32(), 24);
            dl->AddCircle(e.at, kEnd - 0.75f, ink.u32(), 24, 1.5f);
        } else {
            dl->AddLine(center, e.at, ink.u32(), 2.5f);
            dl->AddCircleFilled(e.at, kEnd, ink.u32(), 24);
        }
        if (!minus || &e == under) {
            ImFont* font = fonts().semibold;
            const ImVec2 ts = ui::textSize(font, metrics().fontCaption, e.label);
            ui::drawText(dl, font, metrics().fontCaption, {IM_ROUND(e.at.x - ts.x * 0.5f), IM_ROUND(e.at.y - ts.y * 0.5f)},
                         (&e == under ? c.gizmoCenter : c.axisText).u32(), e.label);
        }
        ui::debugRect(std::format("scene.axis.{}", e.label), {e.at.x - kEnd, e.at.y - kEnd}, {e.at.x + kEnd, e.at.y + kEnd});
    }
    // From the end under the mouse; from where the view is already, the other side.
    const Side to = !under ? ctx.viewSide : under->side == ctx.viewSide ? under->opposite : under->side;
    if (over && !active) ImGui::SetNextWindowPos({center.x - kAxisBall - 8.0f, center.y}, ImGuiCond_Always, {1.0f, 0.5f}); // beside the ball, not over it
    if (under && !active) {
        const std::string keys = ui::menuShortcut(to == under->side ? under->keys : under->keys[0] == 'C' ? under->keys + 5 : std::string("Ctrl+") + under->keys);
        ImGui::SetTooltip("Click: %s view%s\nDrag: turn the view", kSceneViewSides[static_cast<int>(to)], keys.empty() ? "" : std::format(" ({})", keys).c_str());
    } else if (over && !active) {
        ImGui::SetTooltip("Drag: turn the view");
    }
    if (released && !m_axisDragged && under && ctx.setViewSide) ctx.setViewSide(to);
}

void SceneViewPanel::drawViewButtons(EditorContext& ctx, ImVec2 top, float bottom) {
    const ThemeColors& c = colors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    constexpr float r = 15.0f;
    const auto button = [&](const char* id, const char* icon, const char* tip, render::ViewDrag drag) {
        if (top.y + 2.0f * r > bottom) return; // a low view has no room
        ImGui::SetCursorScreenPos({top.x - r, top.y});
        ImGui::InvisibleButton(id, {2.0f * r, 2.0f * r});
        ui::debugRect(std::format("scene.{}", id + 2));
        const bool over = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
        const ImVec2 center{top.x, top.y + r};
        dl->AddCircleFilled(center, r, active ? c.bgSelected.u32() : over ? c.bgHover.u32() : c.bgWindow.withAlpha(0.85f).u32(), 32);
        dl->AddCircle(center, r, c.borderControl.u32(), 32);
        ui::drawIcon(dl, icon, center, metrics().iconSize + 2.0f, (over || active ? c.textPrimary : c.iconDefault).u32());
        if (over && !active) ImGui::SetTooltip("%s", tip);
        if (active) ctx.viewDrag = drag;
        top.y += 2.0f * r + 6.0f;
    };
    button("##zoom", icons::kZoomIn, "Drag up or down: closer or farther", render::ViewDrag::Zoom);
    button("##pan", icons::kHand, "Drag: slide the view", render::ViewDrag::Pan);
}

} // namespace ayana::editor
