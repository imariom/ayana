// Scene view interaction: picking, the Move / Rotate / Scale gizmo, dragging
// objects in 2D, asset drops and the camera / light icons.

#include "SceneViewPanel.h"

#include "../app/Extensions.h"
#include "../app/EditorCommands.h"
#include "../app/BuiltinAssets.h"
#include "../app/Fonts.h"
#include "../app/Shortcuts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"
#include "../app/UiKinds.h"
#include "ColliderEdit.h"
#include "HierarchyPanel.h"
#include "SceneGeometry.h"

#include <ayana/scene/Animation3D.h>
#include <ayana/scene/Shape2D.h>
#include <ayana/core/Log.h>
#include <ayana/scene/Sprites.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <span>
#include <optional>

namespace ayana::editor {

using math::mat4;
using math::quat;
using math::vec2;
using math::vec3;

namespace {


// Handles of the Move gizmo after its three axes and its middle: the planes across each axis, and a corner of the mesh (V).
constexpr int kPlanePart = 4, kCornerPart = 7;

enum Tool : int { kSelect = 0, kMove = 1, kRotate = 2, kScale = 3, kRect = 4 };

std::optional<float> rayPlane(const Ray& r, vec3 point, vec3 normal) {
    const float d = math::dot(r.dir, normal);
    if (std::abs(d) < 1e-6f) return std::nullopt;
    const float t = math::dot(point - r.origin, normal) / d;
    if (t < 0.0f) return std::nullopt;
    return t;
}

vec2 mouseWorld2D(const EditorContext& ctx, const ViewInfo& v, ImVec2 mouse) {
    return ctx.camera2D->screenToWorld({mouse.x - v.min.x, mouse.y - v.min.y}, {v.w, v.h}, ctx.framebufferScale);
}

mat4 parentWorld(const scene::Scene& s, scene::EntityId e) {
    return s.parent(e) != scene::kNoEntity ? s.worldMatrix(s.parent(e)) : mat4::identity();
}

quat rotationOf(const mat4& m) {
    const vec3 x = m.cols[0].xyz(), y = m.cols[1].xyz(), z = m.cols[2].xyz();
    const float lx = math::length(x), ly = math::length(y), lz = math::length(z);
    if (lx < 1e-6f || ly < 1e-6f || lz < 1e-6f) return {};
    return quat::fromBasis(x / lx, y / ly, z / lz);
}

void setWorldPosition(scene::Scene& s, scene::EntityId e, vec3 world) {
    s.transform(e).position = math::transformPoint(math::inverse(parentWorld(s, e)), world);
}

float snap(float v, float step) { return std::round(v / step) * step; }

float wrapAngle(float a) {
    while (a > math::kPi) a -= 2.0f * math::kPi;
    while (a < -math::kPi) a += 2.0f * math::kPi;
    return a;
}

float distToSegment(ImVec2 p, ImVec2 a, ImVec2 b) {
    const ImVec2 c = ImLineClosestPoint(a, b, p);
    return ImSqrt(ImLengthSqr(ImVec2(p.x - c.x, p.y - c.y)));
}

// World-space quad of a sprite (center, half extents, rotation), as drawn by Scene::buildRenderWorld.
struct SpriteQuad {
    vec3 center;
    vec2 half;
    float angle = 0;
};

std::optional<SpriteQuad> spriteQuad(const EditorContext& ctx, scene::EntityId e) {
    const scene::Scene& s = *ctx.scene;
    if (!s.has<scene::SpriteRenderer>(e) || !ctx.textures) return std::nullopt;
    const render::CachedTexture* tex = ctx.textures->get(s.get<scene::SpriteRenderer>(e)->texture);
    if (!tex || tex->failed) return std::nullopt;
    const mat4 w = s.worldMatrix(e);
    const scene::SpritePlacement p = scene::placeShown(*s.get<scene::SpriteRenderer>(e), s.get<scene::SpriteSkin>(e), *tex, w);
    return SpriteQuad{{p.center.x, p.center.y, w.cols[3].z}, p.size * 0.5f, p.rotation};
}

bool quadContains(const SpriteQuad& q, vec2 p) {
    const float c = std::cos(-q.angle), s = std::sin(-q.angle);
    const vec2 d{p.x - q.center.x, p.y - q.center.y};
    const vec2 local{d.x * c - d.y * s, d.x * s + d.y * c};
    return std::abs(local.x) <= q.half.x && std::abs(local.y) <= q.half.y;
}

// The project's sorting layers (D-214).
std::span<const assets::SortingLayer> sortingLayers(const EditorContext& ctx) {
    return ctx.project ? std::span<const assets::SortingLayer>(ctx.project->sortingLayers) : std::span<const assets::SortingLayer>();
}

// Where the topmost visible tile at a world point is drawn, if any tile is there.
std::optional<scene::DrawOrder> tileOrderAt(const EditorContext& ctx, scene::EntityId e, vec2 p) {
    const scene::Scene& s = *ctx.scene;
    if (!s.has<scene::Tilemap>(e)) return std::nullopt;
    const mat4 w = s.worldMatrix(e);
    const vec2 scale{math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz())};
    if (scale.x < 1e-6f || scale.y < 1e-6f) return std::nullopt;
    const scene::TileGrid grid = s.get<scene::Tilemap>(e)->cells();
    const auto [cx, cy] = grid.at({(p.x - w.cols[3].x) / scale.x, (p.y - w.cols[3].y) / scale.y});
    const float bottom = w.cols[3].y + grid.lineY(grid.line(cx, cy)) * scale.y;
    std::optional<scene::DrawOrder> best;
    for (const scene::TileLayer& layer : s.get<scene::Tilemap>(e)->layers)
        if (layer.visible && layer.get(cx, cy) != scene::TileLayer::kEmpty) {
            const scene::DrawOrder order = scene::drawOrder(sortingLayers(ctx), layer.sortingLayer, layer.order, bottom);
            if (!best || order > *best) best = order;
        }
    return best;
}

// Where a Shape 2D is drawn, if it's there at a world point; `reach`, in units, makes a thin line easier to click (D-379).
std::optional<scene::DrawOrder> shapeOrderAt(const EditorContext& ctx, scene::EntityId e, vec2 p, float reach) {
    const scene::Shape2D* shape = ctx.scene->get<scene::Shape2D>(e);
    if (!shape || !shape->enabled) return std::nullopt;
    const ColliderFrame f = ColliderFrame::of(*ctx.scene, e);
    if (!scene::shapeHit(*shape, f.toCollider(p), reach / std::max({f.scale.x, f.scale.y, 1e-6f}))) return std::nullopt;
    if (shape->hole) { // it isn't drawn: just over what it's cut out of (D-461)
        const scene::EntityId up = ctx.scene->parent(e);
        const scene::Shape2D* whole = ctx.scene->exists(up) ? ctx.scene->get<scene::Shape2D>(up) : nullptr;
        if (!whole) return std::nullopt;
        return scene::drawOrder(sortingLayers(ctx), whole->sortingLayer, whole->order + 1, ColliderFrame::of(*ctx.scene, up).position.y + whole->ySortOffset);
    }
    return scene::drawOrder(sortingLayers(ctx), shape->sortingLayer, shape->order, f.position.y + shape->ySortOffset * f.scale.y);
}

bool hasIcon(const scene::Scene& s, scene::EntityId e) { return s.has<scene::CameraComponent>(e) || s.has<scene::Light>(e); }

} // namespace

// --- Shortcuts --------------------------------------------------------------------

void SceneViewPanel::handleShortcuts(EditorContext& ctx) {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || ctx.flying || ctx.playing) return; // keys belong to the game while playing
    if (!ctx.is2D() && ctx.setViewSide) { // the number pad looks from the sides, with Ctrl from the other ones
        const bool other = io.KeyCtrl || io.KeySuper;
        using Side = SceneViewSide;
        const std::tuple<ImGuiKey, Side, Side> pad[] = {{ImGuiKey_Keypad7, Side::Top, Side::Bottom}, {ImGuiKey_Keypad1, Side::Front, Side::Back}, {ImGuiKey_Keypad3, Side::Right, Side::Left},
                                                        {ImGuiKey_Keypad5, Side::Perspective, Side::Perspective}};
        for (const auto& [key, side, opposite] : pad)
            if (ImGui::IsKeyPressed(key, false)) ctx.setViewSide(other ? opposite : side);
    }
    if (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle)) return;
    constexpr int kTools[] = {kSelect, kMove, kRotate, kScale, kRect};
    for (usize i = 0; i < ctx.toolKeys.size(); ++i) {
        const ImGuiKeyChord chord = parseShortcut(ctx.toolKeys[i]);
        if (chord == ImGuiKey_None || !ImGui::IsKeyChordPressed(chord)) continue;
        ctx.activeTool = kTools[i];
        ctx.extensionTool.clear();
        if (ctx.is2D()) ctx.tileTool = kTileSelect; // the gizmos show with the 2D Select tool, not with the tile tools
    }
    if (io.KeyCtrl || io.KeySuper) return;
    if (ctx.viewportHovered && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        if (ctx.extensionTool.empty()) ctx.selectOnly(scene::kNoEntity);
        ctx.extensionTool.clear();
    }
}

// Where the mouse is goes to the tool's Lua, which does the rest. While the button is held, what it changes is one undo step.
void SceneViewPanel::handleExtensionTool(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ViewInfo v = makeView(ctx, min, max);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool over = ctx.viewportHovered && GImGui->HoveredId == m_viewportId && !ctx.flying;
    std::optional<Extensions::Hit> hit;
    if (over || m_extensionHeld) {
        if (v.flat) {
            const vec2 p = mouseWorld2D(ctx, v, mouse);
            hit = Extensions::Hit{{p.x, p.y, 0.0f}, {0.0f, 0.0f, 1.0f}, pick(ctx, min, max, mouse)};
        } else {
            const Ray ray = mouseRay(ctx, v, mouse);
            if (const std::optional<SurfaceHit> s = hitSurface(ctx, ray, true)) hit = Extensions::Hit{s->point, s->normal, s->entity};
            else if (const std::optional<float> t = rayPlane(ray, {}, {0.0f, 1.0f, 0.0f}); t && *t > 0.0f) hit = Extensions::Hit{ray.origin + ray.dir * *t}; // nothing there: height 0
        }
    }
    using Mouse = Extensions::Mouse;
    Mouse what = Mouse::Over;
    if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        what = Mouse::Press;
        m_extensionHeld = true;
    } else if (m_extensionHeld) {
        m_extensionHeld = ImGui::IsMouseDown(ImGuiMouseButton_Left);
        what = m_extensionHeld ? Mouse::Drag : Mouse::Release;
    }
    ctx.extensions->useTool(ctx.extensionTool, v, hit, what);
}

// --- Picking ----------------------------------------------------------------------

scene::EntityId SceneViewPanel::pick(EditorContext& ctx, ImVec2 min, ImVec2 max, ImVec2 mouse) const {
    const scene::Scene& s = *ctx.scene;
    const ViewInfo v = makeView(ctx, min, max);
    scene::EntityId best = scene::kNoEntity;

    if (v.flat) {
        // 2D: the topmost thing under the cursor (draw order, later entities on ties).
        const vec2 p = mouseWorld2D(ctx, v, mouse);
        constexpr scene::DrawOrder kTop{INT64_MAX - 1, 0.0f}; // collider-only objects
        scene::DrawOrder bestOrder{INT64_MIN, 0.0f};
        auto consider = [&](scene::EntityId id, scene::DrawOrder order) {
            if (order >= bestOrder) {
                bestOrder = order;
                best = id;
            }
        };
        for (const scene::EntityId e : s.all()) {
            if (!drawnInScene(ctx, e) || isLocked(s, e)) continue;
            if (const auto q = spriteQuad(ctx, e); q && quadContains(*q, p)) {
                const scene::SpriteRenderer& sr = *ctx.scene->get<scene::SpriteRenderer>(e);
                const mat4 w = s.worldMatrix(e);
                consider(e, scene::drawOrder(sortingLayers(ctx), sr.sortingLayer, sr.order, w.cols[3].y + sr.ySortOffset * math::length(w.cols[1].xyz())));
            }
            if (const auto order = tileOrderAt(ctx, e, p)) consider(e, *order);
            const vec2 near = mouseWorld2D(ctx, v, {mouse.x + 5.0f, mouse.y}); // five points from it
            if (const auto order = shapeOrderAt(ctx, e, p, near.x - p.x)) consider(e, *order);
            if (ctx.scene->has<scene::Collider2D>(e) && !ctx.scene->has<scene::SpriteRenderer>(e) && !ctx.scene->has<scene::Shape2D>(e)) { // collider-only objects (e.g. triggers)
                const mat4 w = s.worldMatrix(e);
                const vec2 scale{math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz())};
                const scene::Collider2D& c = *ctx.scene->get<scene::Collider2D>(e);
                if (c.shape == scene::ColliderShape2D::Polygon) {
                    if (insidePolygon(c.points, ColliderFrame::of(s, e).toCollider(p) - c.offset)) consider(e, kTop);
                    continue;
                }
                const vec2 half = c.shape == scene::ColliderShape2D::Circle
                                      ? vec2{c.radius * scale.x, c.radius * scale.y}
                                      : vec2{c.size.x * scale.x * 0.5f, c.size.y * scale.y * 0.5f};
                const SpriteQuad q{{w.cols[3].x + c.offset.x * scale.x, w.cols[3].y + c.offset.y * scale.y, 0.0f}, half,
                                   s.worldAngle2D(e)};
                if (quadContains(q, p)) consider(e, kTop);
            }
        }
        return best;
    }

    // 3D: camera / light icons first, then the nearest surface along the mouse ray.
    float bestPx = 14.0f;
    for (const scene::EntityId e : s.all()) {
        if (!hasIcon(s, e) || !drawnInScene(ctx, e) || isLocked(s, e)) continue;
        ImVec2 sp;
        if (!v.toScreen(s.worldMatrix(e).cols[3].xyz(), sp)) continue;
        const float d = ImSqrt(ImLengthSqr(ImVec2(sp.x - mouse.x, sp.y - mouse.y)));
        if (d < bestPx) {
            bestPx = d;
            best = e;
        }
    }
    if (best != scene::kNoEntity) return best;

    const Ray ray = mouseRay(ctx, v, mouse);
    float bestT = FLT_MAX;
    for (const scene::EntityId e : s.all()) {
        if (!drawnInScene(ctx, e) || isLocked(s, e)) continue;
        const mat4 w = s.worldMatrix(e);
        if (const std::optional<float> hit = hitMesh(ctx, e, ray); hit && *hit < bestT) {
            bestT = *hit;
            best = e;
        }
        // Sprites and tilemaps lie in their z plane.
        if (ctx.scene->has<scene::SpriteRenderer>(e) || ctx.scene->has<scene::Tilemap>(e) || ctx.scene->has<scene::Shape2D>(e)) {
            const auto t = rayPlane(ray, w.cols[3].xyz(), {0.0f, 0.0f, 1.0f});
            if (!t || *t >= bestT) continue;
            const vec3 p = ray.origin + ray.dir * *t;
            const auto q = spriteQuad(ctx, e);
            if ((q && quadContains(*q, {p.x, p.y})) || tileOrderAt(ctx, e, {p.x, p.y}) || shapeOrderAt(ctx, e, {p.x, p.y}, 0.02f)) {
                bestT = *t - 1e-4f; // sprites in front of their tilemap on ties
                best = e;
            }
        }
    }
    return best;
}

void SceneViewPanel::handlePicking(EditorContext& ctx, ImVec2 min, ImVec2 max, bool gizmoHot) {
    const bool flat = ctx.is2D();
    if (flat && ctx.tileTool != kTileSelect && ctx.tileTool != kEditCollider) {
        m_freeDrag = false;
        return;
    }
    const bool overViewport = ctx.viewportHovered && GImGui->HoveredId == m_viewportId;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const ViewInfo v = makeView(ctx, min, max);
    if (!gizmoHot && overViewport && !ctx.flying && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const scene::EntityId picked = pick(ctx, min, max, mouse);
        const ImGuiIO& io = ImGui::GetIO();
        const bool modifier = io.KeyCtrl || io.KeySuper || io.KeyShift;
        if (modifier) { // add / remove; empty space keeps the selection
            if (picked != scene::kNoEntity) ctx.toggleSelected(picked);
        } else if (!ctx.isSelected(picked) || picked == scene::kNoEntity) {
            ctx.selectOnly(picked); // clicking one of several selected objects keeps the group (to drag it)
        } else {
            ctx.selected = picked;
        }
        m_freeDrag = false;
        // 2D: dragging the picked object moves it (tilemaps stay put: they are usually the level).
        if (const scene::EntityId e = ctx.scene->exists(ctx.selected) ? ctx.selected : scene::kNoEntity; flat && e && !isLocked(*ctx.scene, e) && !ctx.scene->has<scene::Tilemap>(e)) {
            const mat4 w = ctx.scene->worldMatrix(e);
            m_freeDrag = !modifier && ctx.tileTool != kEditCollider; // Edit Collider: clicking only selects
            m_freeOffset = mouseWorld2D(ctx, v, mouse) - vec2{w.cols[3].x, w.cols[3].y};
            m_startWorld = w.cols[3].xyz();
            captureGroup(ctx);
        }
    }
    if (!m_freeDrag) return;
    const scene::EntityId e = ctx.scene->exists(ctx.selected) ? ctx.selected : scene::kNoEntity;
    if (!e || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_freeDrag = false;
        return;
    }
    if (!ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f)) return;
    vec2 target = mouseWorld2D(ctx, v, mouse) - m_freeOffset;
    if (ctx.snapEnabled != ImGui::GetIO().KeyCtrl) target = {snap(target.x, ctx.snapMove), snap(target.y, ctx.snapMove)};
    const vec3 current = ctx.scene->worldMatrix(e).cols[3].xyz();
    if (std::abs(current.x - target.x) < 1e-5f && std::abs(current.y - target.y) < 1e-5f) return;
    setWorldPosition(*ctx.scene, e, {target.x, target.y, current.z});
    moveGroup(ctx, vec3{target.x, target.y, current.z} - m_startWorld);
    ctx.commands->markEdit();
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
}

void SceneViewPanel::captureGroup(EditorContext& ctx) {
    m_groupStart.clear();
    for (const scene::EntityId e : ctx.selectedRoots())
        if (e != ctx.selected && !isLocked(*ctx.scene, e) && !ctx.scene->isDescendantOf(ctx.selected, e))
            m_groupStart.emplace_back(e, ctx.scene->worldMatrix(e).cols[3].xyz());
}

void SceneViewPanel::moveGroup(EditorContext& ctx, vec3 delta) {
    for (const auto& [e, start] : m_groupStart)
        if (ctx.scene->exists(e) && !ctx.scene->isDescendantOf(e, ctx.selected)) setWorldPosition(*ctx.scene, e, start + delta);
}

// --- Lights (3D) --------------------------------------------------------------------

namespace {
// How far along a line (from `origin`, along the unit vector `dir`) it comes closest to a ray.
std::optional<float> alongLine(const Ray& r, vec3 origin, vec3 dir) {
    const vec3 between = r.origin - origin;
    const float b = math::dot(r.dir, dir), d = math::dot(r.dir, between), e = math::dot(dir, between), denominator = 1.0f - b * b;
    if (denominator < 1e-5f) return std::nullopt; // seen end on
    return (e - b * d) / denominator;
}
} // namespace

bool SceneViewPanel::drawLightGizmo(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const scene::EntityId e = ctx.scene->exists(ctx.selected) ? ctx.selected : scene::kNoEntity;
    scene::Light* light = e ? ctx.scene->get<scene::Light>(e) : nullptr;
    if (!light || ctx.flying) {
        m_lightPart = -1;
        return false;
    }
    using Kind = scene::Light::Kind;
    const ViewInfo v = makeView(ctx, min, max);
    const mat4 w = ctx.scene->worldMatrix(e);
    const vec3 at = w.cols[3].xyz(), toEye = toViewer(ctx, at);
    const vec3 ahead = math::normalize(math::transformDir(w, {0, 0, -1}));
    const vec3 side = math::normalize(math::cross(ahead, std::abs(ahead.y) < 0.95f ? vec3{0, 1, 0} : vec3{1, 0, 0})), up = math::cross(side, ahead);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    const ImU32 color = colors().gizmoLight.u32(), faint = colors().gizmoLight.withAlpha(0.4f).u32();
    const auto line = [&](vec3 a, vec3 b, ImU32 c, float thick) {
        ImVec2 p, q;
        if (v.toScreen(a, p) && v.toScreen(b, q)) dl->AddLine(p, q, c, thick);
    };
    const auto circle = [&](vec3 middle, vec3 x, vec3 y, float r, ImU32 c, float thick) {
        constexpr int kSides = 72;
        for (int i = 0; i < kSides; ++i) {
            const auto point = [&](int k) {
                const float a = math::kTwoPi * static_cast<float>(k) / kSides;
                return middle + x * (std::cos(a) * r) + y * (std::sin(a) * r);
            };
            line(point(i), point(i + 1), c, thick);
        }
    };

    std::vector<std::pair<int, vec3>> handles; // 0: the range; 1: the cone's width
    const float half = math::radians(std::clamp(light->spotAngle, 1.0f, 170.0f)) * 0.5f;
    const vec3 across = math::normalize(math::cross(toEye, std::abs(toEye.y) < 0.95f ? vec3{0, 1, 0} : vec3{1, 0, 0})); // in the picture's plane
    const vec3 over = math::cross(across, toEye);
    if (light->kind == Kind::Directional) { // some of its rays
        const float size = viewDistance(ctx, at) * 0.06f;
        circle(at, side, up, size, color, 1.5f);
        for (int i = 0; i < 6; ++i) {
            const float a = math::kTwoPi * static_cast<float>(i) / 6.0f;
            const vec3 from = at + side * (std::cos(a) * size) + up * (std::sin(a) * size);
            line(from, from + ahead * (size * 3.0f), color, 1.5f);
        }
    } else if (light->kind == Kind::Point) {
        circle(at, across, over, light->range, color, 1.5f); // its outline as seen from here, and three around it
        circle(at, {1, 0, 0}, {0, 1, 0}, light->range, faint, 1.0f);
        circle(at, {1, 0, 0}, {0, 0, 1}, light->range, faint, 1.0f);
        circle(at, {0, 1, 0}, {0, 0, 1}, light->range, faint, 1.0f);
        for (const vec3 d : {across, -across, over, -over}) handles.emplace_back(0, at + d * light->range);
    } else {
        // The end of the cone, where the light stops, and its edges.
        const float radius = std::sin(half) * light->range;
        const vec3 end = at + ahead * (std::cos(half) * light->range);
        circle(end, side, up, radius, color, 1.5f);
        if (light->spotSoftness > 0.0f) {
            const float inner = half * (1.0f - std::clamp(light->spotSoftness, 0.0f, 1.0f));
            circle(at + ahead * (std::cos(inner) * light->range), side, up, std::sin(inner) * light->range, faint, 1.0f);
        }
        for (const vec3 d : {side, -side, up, -up}) {
            line(at, end + d * radius, color, 1.5f);
            handles.emplace_back(1, end + d * radius);
        }
        line(at, at + ahead * light->range, faint, 1.0f);
        handles.emplace_back(0, at + ahead * light->range);
    }

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool overViewport = ctx.viewportHovered && GImGui->HoveredId == m_viewportId;
    int hovered = -1;
    for (usize i = 0; i < handles.size(); ++i) {
        ImVec2 p;
        if (!v.toScreen(handles[i].second, p)) continue;
        if (m_lightPart < 0 && overViewport && ImLengthSqr(ImVec2(p.x - mouse.x, p.y - mouse.y)) < 64.0f) hovered = static_cast<int>(i);
    }
    if (hovered >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_lightPart = hovered;
        m_lightAlong = math::normalize(handles[static_cast<usize>(hovered)].second - at);
    }
    if (m_lightPart >= static_cast<int>(handles.size()) || (m_lightPart >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left))) m_lightPart = -1;
    if (m_lightPart >= 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
        const Ray r = mouseRay(ctx, v, mouse);
        if (handles[static_cast<usize>(m_lightPart)].first == 0) {
            if (const std::optional<float> t = alongLine(r, at, m_lightAlong)) {
                light->range = std::clamp(std::round(*t * 100.0f) / 100.0f, 0.01f, 1000.0f);
                ctx.commands->markEdit("Light Range");
            }
        } else { // along the line from the middle of the cone's end to the handle: how far out gives the angle
            const vec3 out = math::normalize(m_lightAlong - ahead * math::dot(m_lightAlong, ahead));
            const vec3 middle = at + ahead * (std::cos(half) * light->range);
            if (const std::optional<float> t = alongLine(r, middle, out)) {
                const float angle = std::atan2(std::max(*t, 0.0f), std::cos(half) * light->range);
                light->spotAngle = std::clamp(std::round(math::degrees(angle) * 20.0f) / 10.0f, 1.0f, 170.0f);
                ctx.commands->markEdit("Spot Angle");
            }
        }
    }
    const int active = m_lightPart >= 0 ? m_lightPart : hovered;
    for (usize i = 0; i < handles.size(); ++i) {
        ImVec2 p;
        if (!v.toScreen(handles[i].second, p)) continue;
        dl->AddCircleFilled(p, 4.5f, static_cast<int>(i) == active ? colors().accent.u32() : colors().gizmoCenter.u32(), 12);
        dl->AddCircle(p, 4.5f, color, 12, 1.5f);
        ui::debugRect(std::format("light-handle.{}", i), {p.x - 4.0f, p.y - 4.0f}, {p.x + 4.0f, p.y + 4.0f});
    }
    dl->PopClipRect();
    return active >= 0;
}

// --- Transform gizmo --------------------------------------------------------------

bool SceneViewPanel::drawTransformGizmo(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const scene::EntityId e = ctx.scene->exists(ctx.selected) ? ctx.selected : scene::kNoEntity;
    const bool flat = ctx.is2D();
    if (!e || ctx.flying || isLocked(*ctx.scene, e) || (flat && ctx.tileTool != kTileSelect) || (ctx.activeTool == kSelect && m_gizmoPart < 0 && m_rectPart < 0)) { // Select has no handles (D-471)
        m_gizmoPart = -1;
        return false;
    }
    if ((ctx.activeTool == kRect && m_gizmoPart < 0) || m_rectPart >= 0) return drawRectTool(ctx, min, max);
    int mode = ctx.activeTool == kRotate || ctx.activeTool == kScale ? ctx.activeTool : kMove;
    if (m_gizmoPart >= 0) mode = m_gizmoMode;

    const ThemeColors& c = colors();
    const ViewInfo v = makeView(ctx, min, max);
    scene::Scene& s = *ctx.scene;
    const mat4 world = s.worldMatrix(e);
    const vec3 origin = world.cols[3].xyz();
    ImVec2 o;
    if (!v.toScreen(origin, o)) return false;
    // Constant on-screen size: 3D scales with the camera distance, 2D with the zoom.
    const float len = flat ? 64.0f / (ctx.camera2D->screenPixelsPerUnit(ctx.framebufferScale) / ctx.framebufferScale)
                           : viewDistance(ctx, origin) * 0.24f;
    vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    if (mode == kScale || (ctx.localAxes && !flat)) // scaling always works along the object's own axes
        for (int i = 0; i < 3; ++i) {
            const vec3 a = world.cols[i].xyz();
            if (math::length(a) > 1e-6f) axes[i] = math::normalize(a);
        }
    const ImU32 cols[3] = {c.axisX.u32(), c.axisY.u32(), c.axisZ.u32()};
    ImVec2 tips[3];
    bool visible[3];
    for (int i = 0; i < 3; ++i) visible[i] = v.toScreen(origin + axes[i] * len, tips[i]);
    if (flat) visible[2] = false; // no depth axis in 2D

    // Rotation rings: projected circles around each axis (2D: only Z).
    std::vector<ImVec2> rings[3];
    if (mode == kRotate) {
        for (int i = 0; i < 3; ++i) {
            if (flat && i != 2) continue;
            const vec3 n = axes[i];
            const vec3 u = std::abs(n.y) < 0.9f ? math::normalize(math::cross(n, {0, 1, 0})) : vec3{1, 0, 0};
            const vec3 w = math::cross(n, u);
            for (int k = 0; k <= 64; ++k) {
                const float a = 2.0f * math::kPi * static_cast<float>(k) / 64.0f;
                ImVec2 sp;
                if (v.toScreen(origin + (u * std::cos(a) + w * std::sin(a)) * len, sp)) rings[i].push_back(sp);
            }
        }
    }

    // Planes between two axes, for moving along both (TODO 3.14). One that's seen from its edge has no handle.
    ImVec2 planes[3][4];
    bool planeShown[3] = {false, false, false};
    if (mode == kMove && !flat)
        for (int i = 0; i < 3; ++i) {
            if (std::abs(math::dot(axes[i], toViewer(ctx, origin))) < 0.12f) continue;
            const vec3 a = axes[(i + 1) % 3] * len, b = axes[(i + 2) % 3] * len;
            constexpr float kNear = 0.3f, kFar = 0.52f;
            planeShown[i] = v.toScreen(origin + a * kNear + b * kNear, planes[i][0]) && v.toScreen(origin + a * kFar + b * kNear, planes[i][1]) &&
                            v.toScreen(origin + a * kFar + b * kFar, planes[i][2]) && v.toScreen(origin + a * kNear + b * kFar, planes[i][3]);
        }

    // Hover.
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool overViewport = ctx.viewportHovered && GImGui->HoveredId == m_viewportId;
    int hovered = -1;
    if (m_gizmoPart < 0) m_corner.reset();
    if (m_gizmoPart < 0 && overViewport && mode == kMove && !flat && ImGui::IsKeyDown(ImGuiKey_V) && !ImGui::GetIO().WantTextInput) m_corner = cornerNear(ctx, v, mouse, 1e6f, true);
    if (m_corner && m_gizmoPart < 0) hovered = kCornerPart;
    else if (m_gizmoPart < 0 && overViewport) {
        float best = 8.0f;
        if (mode == kRotate) {
            for (int i = 0; i < 3; ++i)
                for (usize k = 1; k < rings[i].size(); ++k) {
                    const float d = distToSegment(mouse, rings[i][k - 1], rings[i][k]);
                    if (d < best) {
                        best = d;
                        hovered = i;
                    }
                }
        } else {
            if (ImSqrt(ImLengthSqr(ImVec2(mouse.x - o.x, mouse.y - o.y))) < 9.0f) hovered = 3;
            else
                for (int i = 0; i < 3; ++i) {
                    if (!visible[i]) continue;
                    const float d = distToSegment(mouse, o, tips[i]);
                    if (d < best) {
                        best = d;
                        hovered = i;
                    }
                }
            for (int i = 0; i < 3 && hovered < 0; ++i)
                if (planeShown[i] && (ImTriangleContainsPoint(planes[i][0], planes[i][1], planes[i][2], mouse) || ImTriangleContainsPoint(planes[i][0], planes[i][2], planes[i][3], mouse)))
                    hovered = kPlanePart + i;
        }
    }

    // Start a drag.
    if (hovered >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_gizmoPart = hovered;
        m_gizmoMode = mode;
        m_dragStartMouse = mouse;
        m_startWorld = origin;
        m_startScale = ctx.scene->transform(e).scale;
        captureGroup(ctx);
        m_startRotation = ctx.scene->transform(e).rotation;
        m_startAngle = std::atan2(-(mouse.y - o.y), mouse.x - o.x);
        if (!flat) {
            const bool plane = hovered >= kPlanePart && hovered < kPlanePart + 3;
            const Ray r = mouseRay(ctx, v, mouse);
            const auto t = rayPlane(r, origin, plane ? axes[hovered - kPlanePart] : ctx.camera->forward());
            m_startHit = t ? r.origin + r.dir * *t : origin;
            m_cornerOffset = m_corner ? *m_corner - origin : vec3{};
        }
    }

    // Drag.
    if (m_gizmoPart >= 0) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_gizmoPart = -1;
        } else {
            // Each transform has its own snap toggle (D-074); Ctrl inverts it while dragging.
            const bool snapOn = mode == kRotate ? ctx.snapRotateEnabled : mode == kScale ? ctx.snapScaleEnabled : ctx.snapEnabled;
            const bool snapping = snapOn != ImGui::GetIO().KeyCtrl;
            const float kSnapMove = ctx.snapMove;
            const float kSnapAngle = math::radians(ctx.snapAngleDegrees);
            const float kSnapScale = ctx.snapScale;
            const int part = m_gizmoPart;
            const scene::Transform before = ctx.scene->transform(e);
            if (mode == kMove) {
                vec3 target = m_startWorld;
                const bool onSurface = part == 3 && !flat && ctx.snapSurface != ImGui::GetIO().KeyShift;
                if (part == 3 && !flat) ctx.scene->transform(e).rotation = m_startRotation; // a surface may have turned it
                if (const auto hit = onSurface ? hitSurface(ctx, mouseRay(ctx, v, mouse)) : std::nullopt) {
                    if (ctx.snapSurfaceTurn) {
                        const quat parentRot = rotationOf(parentWorld(s, e)), start = parentRot * m_startRotation;
                        ctx.scene->transform(e).rotation = math::normalize(math::conjugate(parentRot) * scene::turnBetween(math::rotate(start, {0, 1, 0}), hit->normal) * start);
                    }
                    // So far from the surface that its lowest corner touches it.
                    float lowest = FLT_MAX;
                    for (std::vector<scene::EntityId> all{e}; !all.empty();) {
                        const scene::EntityId one = all.back();
                        all.pop_back();
                        for (const scene::EntityId child : s.children(one)) all.push_back(child);
                        const mat4 w = s.worldMatrix(one);
                        eachCorner(ctx, one, [&](vec3 p) { lowest = std::min(lowest, math::dot(math::transformPoint(w, p) - s.worldMatrix(e).cols[3].xyz(), hit->normal)); });
                    }
                    target = hit->point - hit->normal * (lowest < FLT_MAX ? lowest : 0.0f);
                } else if (part == kCornerPart) { // that corner to another object's, or in the view plane
                    const vec3 from = m_startWorld + m_cornerOffset;
                    vec3 to = from;
                    if (const auto near = cornerNear(ctx, v, mouse, 14.0f, false)) to = *near;
                    else if (const Ray r = mouseRay(ctx, v, mouse); const auto t = rayPlane(r, from, ctx.camera->forward())) to = r.origin + r.dir * *t;
                    target = m_startWorld + (to - from);
                    m_corner = to;
                } else if (part >= kPlanePart && part < kPlanePart + 3) {
                    const Ray r = mouseRay(ctx, v, mouse);
                    if (const auto t = rayPlane(r, m_startWorld, axes[part - kPlanePart])) {
                        const vec3 by = r.origin + r.dir * *t - m_startHit;
                        for (int k = 1; k <= 2; ++k) {
                            const int i = (part - kPlanePart + k) % 3;
                            float d = math::dot(by, axes[i]);
                            if (snapping) d = axes[i][i] > 0.9999f ? snap(m_startWorld[i] + d, kSnapMove) - m_startWorld[i] : snap(d, kSnapMove);
                            target = target + axes[i] * d;
                        }
                    }
                } else if (part == 3) { // free move: in the view plane
                    if (flat) {
                        const vec2 d = mouseWorld2D(ctx, v, mouse) - mouseWorld2D(ctx, v, m_dragStartMouse);
                        target = m_startWorld + vec3{d.x, d.y, 0.0f};
                    } else {
                        const Ray r = mouseRay(ctx, v, mouse);
                        if (const auto t = rayPlane(r, m_startWorld, ctx.camera->forward()))
                            target = m_startWorld + (r.origin + r.dir * *t - m_startHit);
                    }
                    if (snapping)
                        for (int i = 0; i < 3; ++i)
                            if (!flat || i < 2) target[i] = snap(target[i], kSnapMove);
                } else if (part < 3 && visible[part]) {
                    const ImVec2 axisPx{tips[part].x - o.x, tips[part].y - o.y};
                    const float pxLen = ImSqrt(ImLengthSqr(axisPx));
                    if (pxLen > 1.0f) {
                        const ImVec2 dir{axisPx.x / pxLen, axisPx.y / pxLen};
                        // The gizmo moves with the object: measure from the drag start.
                        const float movedPx = (mouse.x - m_dragStartMouse.x) * dir.x + (mouse.y - m_dragStartMouse.y) * dir.y;
                        float d = movedPx / pxLen * len;
                        if (snapping) // to the world's grid, or along a turned axis in steps from where it was
                            d = axes[part][part] > 0.9999f ? snap(m_startWorld[part] + d, kSnapMove) - m_startWorld[part] : snap(d, kSnapMove);
                        target = m_startWorld + axes[part] * d;
                    }
                }
                setWorldPosition(s, e, target);
                moveGroup(ctx, target - m_startWorld);
            } else if (mode == kRotate) {
                const float now = std::atan2(-(mouse.y - o.y), mouse.x - o.x);
                float angle = wrapAngle(now - m_startAngle);
                // On screen, counter-clockwise is positive when the axis points at the viewer.
                if (!flat && math::dot(axes[part], toViewer(ctx, origin)) < 0.0f) angle = -angle;
                if (snapping) angle = snap(angle, kSnapAngle);
                const quat parentRot = rotationOf(parentWorld(s, e));
                const quat delta = quat::fromAxisAngle(axes[part], angle);
                ctx.scene->transform(e).rotation = math::normalize(math::conjugate(parentRot) * delta * parentRot * m_startRotation);
            } else { // scale
                vec3 scale = m_startScale;
                if (part == 3) {
                    const float f = std::max(0.01f, 1.0f + ((mouse.x - m_dragStartMouse.x) - (mouse.y - m_dragStartMouse.y)) / 120.0f);
                    scale = m_startScale * f;
                    if (snapping)
                        for (int i = 0; i < 3; ++i) scale[i] = std::max(kSnapScale, snap(scale[i], kSnapScale));
                } else if (visible[part]) {
                    // Tip position at drag start (the gizmo doesn't move while scaling).
                    const ImVec2 axisPx{tips[part].x - o.x, tips[part].y - o.y};
                    const float pxLen = ImSqrt(ImLengthSqr(axisPx));
                    if (pxLen > 1.0f) {
                        const ImVec2 dir{axisPx.x / pxLen, axisPx.y / pxLen};
                        const float movedPx = (mouse.x - m_dragStartMouse.x) * dir.x + (mouse.y - m_dragStartMouse.y) * dir.y;
                        scale[part] = m_startScale[part] * std::max(0.01f, 1.0f + movedPx / pxLen);
                        if (snapping) scale[part] = std::max(kSnapScale, snap(scale[part], kSnapScale));
                    }
                }
                ctx.scene->transform(e).scale = scale;
            }
            const scene::Transform& after = ctx.scene->transform(e);
            if (!(math::nearlyEqual(after.position, before.position, 0.0f) &&
                  math::nearlyEqualRotation(after.rotation, before.rotation, 0.0f) &&
                  math::nearlyEqual(after.scale, before.scale, 0.0f)))
                ctx.commands->markEdit();
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        }
    }

    // Draw.
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    const ImU32 hotColor = c.gizmoCenter.u32();
    auto isHot = [&](int part) { return part == hovered || part == m_gizmoPart; };
    if (mode == kRotate) {
        for (int i = 0; i < 3; ++i) {
            if (rings[i].size() < 2) continue;
            dl->AddPolyline(rings[i].data(), static_cast<int>(rings[i].size()), isHot(i) ? hotColor : cols[i],
                            isHot(i) ? 3.5f : 2.0f, ImDrawFlags_None);
        }
        if (m_gizmoPart >= 0) dl->AddLine(o, mouse, c.textFaint.u32(), 1.0f);
        dl->AddCircleFilled(o, 4.0f, hotColor, 16);
    } else {
        for (int i = 0; i < 3; ++i)
            if (planeShown[i]) {
                const bool hot = isHot(kPlanePart + i);
                const ImVec4 tint = ImGui::ColorConvertU32ToFloat4(hot ? hotColor : cols[i]);
                dl->AddConvexPolyFilled(planes[i], 4, ImGui::ColorConvertFloat4ToU32({tint.x, tint.y, tint.z, hot ? 0.6f : 0.3f}));
                dl->AddPolyline(planes[i], 4, hot ? hotColor : cols[i], 1.5f, ImDrawFlags_Closed);
            }
        // Back-to-front by depth so the nearest axis is on top.
        int order[3] = {0, 1, 2};
        float depth[3];
        for (int i = 0; i < 3; ++i) depth[i] = math::transformDir(v.view, axes[i]).z;
        std::sort(order, order + 3, [&](int a, int b) { return depth[a] < depth[b]; });
        for (int k = 0; k < 3; ++k) {
            const int i = order[k];
            if (!visible[i]) continue;
            const ImU32 col = isHot(i) ? hotColor : cols[i];
            ImVec2 tip = tips[i];
            if (mode == kScale && m_gizmoPart == i) { // the handle follows the scale factor
                const float f = ctx.scene->transform(e).scale[i] / (std::abs(m_startScale[i]) > 1e-6f ? m_startScale[i] : 1.0f);
                tip = {o.x + (tips[i].x - o.x) * f, o.y + (tips[i].y - o.y) * f};
            }
            const ImVec2 d{tip.x - o.x, tip.y - o.y};
            const float l = ImSqrt(ImLengthSqr(d));
            if (l < 4.0f) continue;
            const ImVec2 u{d.x / l, d.y / l}, n{-u.y, u.x};
            if (mode == kScale) {
                dl->AddLine(o, tip, col, 3.0f);
                dl->AddRectFilled({tip.x - 5.5f, tip.y - 5.5f}, {tip.x + 5.5f, tip.y + 5.5f}, col, 1.5f);
            } else {
                const float head = 12.0f, half = 6.0f;
                const ImVec2 base{tip.x - u.x * head, tip.y - u.y * head};
                dl->AddLine(o, base, col, 3.0f);
                dl->AddTriangleFilled(tip, {base.x + n.x * half, base.y + n.y * half},
                                      {base.x - n.x * half, base.y - n.y * half}, col);
            }
        }
        const bool centerHot = isHot(3);
        if (mode == kScale)
            dl->AddRectFilled({o.x - 7.0f, o.y - 7.0f}, {o.x + 7.0f, o.y + 7.0f}, centerHot ? c.accent.u32() : hotColor, 2.0f);
        else
            dl->AddCircleFilled(o, centerHot ? 8.5f : 7.0f, centerHot ? c.accent.u32() : hotColor, 24);
        if (ImVec2 at; m_corner && v.toScreen(*m_corner, at)) { // the corner that's held
            dl->AddRectFilled({at.x - 4.5f, at.y - 4.5f}, {at.x + 4.5f, at.y + 4.5f}, c.accent.u32(), 1.0f);
            dl->AddRect({at.x - 4.5f, at.y - 4.5f}, {at.x + 4.5f, at.y + 4.5f}, hotColor, 1.0f, 1.5f);
        }
    }
    dl->PopClipRect();
    return hovered >= 0 || m_gizmoPart >= 0;
}

// --- Rect tool -----------------------------------------------------------------------

bool SceneViewPanel::drawRectTool(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    scene::Scene& s = *ctx.scene;
    const scene::EntityId e = ctx.selected;
    const ThemeColors& c = colors();
    const ViewInfo v = makeView(ctx, min, max);
    const bool flat = ctx.is2D();
    const mat4 world = s.worldMatrix(e);

    // The rectangle: a sprite's quad, else the unit square (a cube's front face) scaled with the object.
    vec3 center = world.cols[3].xyz();
    vec3 ax = world.cols[0].xyz(), ay = world.cols[1].xyz();
    vec2 half{math::length(ax) * 0.5f, math::length(ay) * 0.5f};
    ax = math::length(ax) > 1e-6f ? math::normalize(ax) : vec3{1, 0, 0};
    ay = math::length(ay) > 1e-6f ? math::normalize(ay) : vec3{0, 1, 0};
    if (const auto q = spriteQuad(ctx, e)) {
        half = q->half;
        center = q->center; // away from the object when the pivot isn't in the middle
    }
    if (m_rectPart >= 0) { // the frame of reference stays fixed while dragging
        ax = m_rectAxisX;
        ay = m_rectAxisY;
    }
    const vec3 normal = math::normalize(math::cross(ax, ay));
    auto mouseOnPlane = [&](ImVec2 mouse, vec3 point) -> std::optional<vec3> {
        if (flat) {
            const vec2 p = mouseWorld2D(ctx, v, mouse);
            return vec3{p.x, p.y, point.z};
        }
        const Ray r = mouseRay(ctx, v, mouse);
        const auto t = rayPlane(r, point, normal);
        if (!t) return std::nullopt;
        return r.origin + r.dir * *t;
    };

    // Handles: corners (signs), edges, then the inside.
    static constexpr float sx[8] = {-1, 1, 1, -1, 0, 1, 0, -1};
    static constexpr float sy[8] = {-1, -1, 1, 1, -1, 0, 1, 0};
    ImVec2 handle[8];
    for (int i = 0; i < 8; ++i)
        if (!v.toScreen(center + ax * (sx[i] * half.x) + ay * (sy[i] * half.y), handle[i])) return false;

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool overViewport = ctx.viewportHovered && GImGui->HoveredId == m_viewportId;
    int hovered = -1;
    if (m_rectPart < 0 && overViewport) {
        float best = 9.0f;
        for (int i = 0; i < 8; ++i) {
            const float d = ImSqrt(ImLengthSqr(ImVec2(mouse.x - handle[i].x, mouse.y - handle[i].y)));
            if (d < best) {
                best = d;
                hovered = i;
            }
        }
        if (hovered < 0) { // inside the (projected) quad
            bool inside = true;
            for (int i = 0; i < 4; ++i) {
                const ImVec2 a = handle[i], b = handle[(i + 1) % 4];
                const float cross = (b.x - a.x) * (mouse.y - a.y) - (b.y - a.y) * (mouse.x - a.x);
                const ImVec2 a2 = handle[(i + 2) % 4];
                const float ref = (b.x - a.x) * (a2.y - a.y) - (b.y - a.y) * (a2.x - a.x);
                if (cross * ref < 0.0f) inside = false;
            }
            if (inside) hovered = 8;
        }
    }

    if (hovered >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (const auto grab = mouseOnPlane(mouse, center)) {
            m_rectPart = hovered;
            m_rectCenter = center;
            m_rectAxisX = ax;
            m_rectAxisY = ay;
            m_rectHalf = half;
            m_rectGrab = *grab;
            m_startScale = s.transform(e).scale;
            m_startWorld = world.cols[3].xyz();
            captureGroup(ctx);
        }
    }

    if (m_rectPart >= 0) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || !s.exists(e)) {
            m_rectPart = -1;
        } else if (const auto now = mouseOnPlane(mouse, m_rectCenter)) {
            const ImGuiIO& io = ImGui::GetIO();
            const bool snapping = ctx.snapEnabled != io.KeyCtrl;
            const vec3 d = *now - m_rectGrab;
            const vec2 local{math::dot(d, ax), math::dot(d, ay)};
            const scene::Transform before = s.transform(e);
            if (m_rectPart == 8) { // move inside the plane
                vec3 target = m_startWorld + d;
                if (snapping)
                    for (int i = 0; i < 3; ++i)
                        if (!flat || i < 2) target[i] = snap(target[i], ctx.snapMove);
                setWorldPosition(s, e, target);
                moveGroup(ctx, target - m_startWorld);
            } else {
                const float signX = sx[m_rectPart], signY = sy[m_rectPart];
                const bool centered = io.KeyAlt;
                const vec2 size0{m_rectHalf.x * 2.0f, m_rectHalf.y * 2.0f};
                vec2 size = size0;
                const float k = centered ? 2.0f : 1.0f; // around the center both sides move
                if (signX != 0.0f) size.x = size0.x + signX * local.x * k;
                if (signY != 0.0f) size.y = size0.y + signY * local.y * k;
                if (snapping) {
                    if (signX != 0.0f) size.x = snap(size.x, ctx.snapMove);
                    if (signY != 0.0f) size.y = snap(size.y, ctx.snapMove);
                }
                if (io.KeyShift && signX != 0.0f && signY != 0.0f && size0.x > 1e-6f && size0.y > 1e-6f) {
                    const float f = std::max(size.x / size0.x, size.y / size0.y); // keep the aspect
                    size = {size0.x * f, size0.y * f};
                }
                const float minSize = 0.01f;
                size = {std::max(size.x, minSize), std::max(size.y, minSize)};
                // The opposite side stays where it was (or the center, with Alt).
                const vec2 shift = centered ? vec2{0, 0}
                                            : vec2{signX * (size.x - size0.x) * 0.5f, signY * (size.y - size0.y) * 0.5f};
                scene::Transform& t = s.transform(e);
                if (size0.x > 1e-6f) t.scale.x = m_startScale.x * size.x / size0.x;
                if (size0.y > 1e-6f) t.scale.y = m_startScale.y * size.y / size0.y;
                // The object sits at the pivot, whose distance from the center grows with the size.
                const vec3 fromCenter = m_startWorld - m_rectCenter;
                const float px = size0.x > 1e-6f ? math::dot(fromCenter, ax) * size.x / size0.x : 0.0f;
                const float py = size0.y > 1e-6f ? math::dot(fromCenter, ay) * size.y / size0.y : 0.0f;
                setWorldPosition(s, e, m_rectCenter + ax * (shift.x + px) + ay * (shift.y + py));
            }
            const scene::Transform& after = s.transform(e);
            if (!(math::nearlyEqual(after.position, before.position, 0.0f) && math::nearlyEqual(after.scale, before.scale, 0.0f)))
                ctx.commands->markEdit();
        }
    }

    // Draw: the outline, the handles, a center dot.
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    const int active = m_rectPart >= 0 ? m_rectPart : hovered;
    dl->AddPolyline(handle, 4, c.gizmoCenter.u32(), active == 8 ? 2.5f : 1.5f, ImDrawFlags_Closed);
    for (int i = 0; i < 8; ++i) {
        const float r = i < 4 ? 4.5f : 3.5f;
        const ImVec2 h = handle[i];
        dl->AddRectFilled({h.x - r, h.y - r}, {h.x + r, h.y + r}, i == active ? c.accent.u32() : c.gizmoCenter.u32(), 1.0f);
        dl->AddRect({h.x - r, h.y - r}, {h.x + r, h.y + r}, c.accent.u32(), 1.0f, 1.0f);
    }
    ImVec2 o;
    if (v.toScreen(center, o)) dl->AddCircle(o, 4.0f, c.accent.u32(), 16, 1.5f);
    dl->PopClipRect();
    if (active >= 0 && active < 8) {
        const bool diag = active < 4;
        const bool nwse = (sx[active] * sy[active]) > 0.0f;
        ImGui::SetMouseCursor(diag ? (nwse ? ImGuiMouseCursor_ResizeNESW : ImGuiMouseCursor_ResizeNWSE)
                                   : sx[active] != 0.0f ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
    } else if (active == 8) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }
    return active >= 0;
}

// Where each selected object is, while the Select tool is on: also of one that shows nothing (D-471).
void SceneViewPanel::drawSelectedDots(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    if (ctx.activeTool != kSelect || (ctx.is2D() && ctx.tileTool != kTileSelect)) return;
    const ViewInfo v = makeView(ctx, min, max);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    for (const scene::EntityId e : ctx.selectedEntities()) {
        ImVec2 p;
        if (!drawnInScene(ctx, e) || (!ctx.is2D() && hasIcon(*ctx.scene, e)) || !v.toScreen(ctx.scene->worldMatrix(e).cols[3].xyz(), p)) continue;
        dl->AddCircleFilled(p, 4.0f, colors().axisText.u32(), 16);
        dl->AddCircleFilled(p, 3.0f, colors().gizmoSelected.u32(), 16);
    }
    dl->PopClipRect();
}

// --- Icons --------------------------------------------------------------------------

void SceneViewPanel::drawSceneIcons(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    const ThemeColors& c = colors();
    const ViewInfo v = makeView(ctx, min, max);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    for (const scene::EntityId e : ctx.scene->all()) {
        if (!hasIcon(*ctx.scene, e) || !drawnInScene(ctx, e)) continue;
        ImVec2 p;
        if (!v.toScreen(ctx.scene->worldMatrix(e).cols[3].xyz(), p)) continue;
        const bool selected = ctx.isSelected(e);
        dl->AddCircleFilled(p, 12.0f, c.bgWindow.withAlpha(0.85f).u32(), 24);
        dl->AddCircle(p, 12.0f, selected ? c.gizmoSelected.u32() : c.borderControl.u32(), 24, selected ? 2.0f : 1.0f);
        ui::drawIcon(dl, entityIcon(*ctx.scene, e), p, 14.0f, entityIconColor(*ctx.scene, e));
    }
    dl->PopClipRect();
}

// --- Drop -------------------------------------------------------------------------

void SceneViewPanel::handleDrop(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    ui::debugRect("scene.view", min, max);
    if (!ImGui::BeginDragDropTarget()) return;
    const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadAsset);
    const ImGuiPayload* engine = p ? nullptr : ImGui::AcceptDragDropPayload(kPayloadBuiltin);
    if (p || engine) {
        const ImGuiPayload* dropped = p ? p : engine;
        const std::string path(static_cast<const char*>(dropped->Data), static_cast<usize>(dropped->DataSize));
        const assets::AssetInfo* a = p && ctx.assets ? ctx.assets->find(path) : nullptr;
        // Drop point: the cursor in 2D, the ground plane under it in 3D.
        const ViewInfo v = makeView(ctx, min, max);
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        vec3 at = ctx.commands->spawnPoint();
        if (v.flat) {
            const vec2 w = mouseWorld2D(ctx, v, mouse);
            at = {w.x, w.y, 0.0f};
        } else {
            const Ray r = mouseRay(ctx, v, mouse);
            if (const auto t = rayPlane(r, {0, 0, 0}, {0, 1, 0}); t && *t < 200.0f) at = r.origin + r.dir * *t;
        }
        if (engine || (a && a->type == assets::AssetType::Material)) { // a mesh is placed; a material goes on what's under the mouse
            if (!(engine && ctx.commands->createBuiltin(path, scene::kNoEntity, at) != scene::kNoEntity) &&
                !ctx.commands->setMaterial(pick(ctx, min, max, mouse), engine ? builtinMaterial(path) : path))
                log::info("Drop a material on an object that shows a mesh, or a style on one that it's for");
        } else if (a) { // every file that was dragged, beside each other
            std::vector<std::string> paths;
            for (const std::filesystem::path& f : ctx.draggedFiles) paths.push_back(ctx.assets->assetPath(f));
            if (std::ranges::find(paths, path) == paths.end()) paths = {path};
            if (paths.size() > 1) ctx.commands->beginStep(std::format("Place {} assets", paths.size()));
            for (const std::string& each : paths) {
                const assets::AssetInfo* asset = ctx.assets->find(each);
                if (!asset) continue;
                const vec3 where = at;
                at.x += 1.5f;
                switch (asset->type) {
                case assets::AssetType::Texture: ctx.commands->createSprite(each, scene::kNoEntity, where); break;
                case assets::AssetType::Audio: ctx.commands->createAudioSource(each); break;
                case assets::AssetType::Model: ctx.commands->createModel(each, scene::kNoEntity, where); break;
                case assets::AssetType::Prefab:
                case assets::AssetType::Ui: ctx.commands->instantiatePrefab(each, scene::kNoEntity, where); break;
                default: log::info("{} can't be placed in a scene", each);
                }
            }
            if (paths.size() > 1) ctx.commands->endStep();
        }
    }
    ImGui::EndDragDropTarget();
}

} // namespace ayana::editor
