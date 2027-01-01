#include "InspectorPanel.h"
#include "TerrainEdit.h"
#include "SpriteSkinEdit.h"
#include "app/NavigationMeshes.h"
#include "ayana/assets/MapFile.h"
#include <ayana/render/Styles.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scene/Shape2D.h>
#include <ayana/scene/Procedural.h>
#include <ayana/scene/SceneFile.h>

#include "../app/Extensions.h"
#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/ObjectKinds.h"
#include "../app/ParticlePresets.h"
#include "../app/Widgets.h"
#include "HierarchyPanel.h"
#include "InspectorFields.h"
#include "ShaderSettings.h"
#include "InspectorUi.h"

#include "../app/UiKinds.h"

#include <ayana/core/Log.h>
#include <ayana/math/Math.h>
#include <ayana/scene/Sprites.h>
#include <ayana/scene/Ui.h>
#include <ayana/reflect/Registry.h>

#include <imgui_internal.h>

#include <algorithm>
#include <set>
#include <cctype>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>

namespace ayana::editor {

using namespace inspector;

namespace {

// Collider2D: the radius is for circles, the size for boxes and capsules.
bool colliderFieldVisible(const reflect::FieldInfo& f, const void* object) {
    const auto& c = *static_cast<const scene::Collider2D*>(object);
    if (f.name == "radius") return c.shape == scene::ColliderShape2D::Circle;
    if (f.name == "size") return c.shape == scene::ColliderShape2D::Box || c.shape == scene::ColliderShape2D::Capsule;
    if (f.name == "points") return c.shape == scene::ColliderShape2D::Polygon;
    return true;
}

bool shapeFieldVisible(const reflect::FieldInfo& f, const void* object) { // D-379
    const auto& s = *static_cast<const scene::Shape2D*>(object);
    using Kind = scene::ShapeKind;
    if (s.hole && (f.name == "filled" || f.name == "color" || f.name == "outline" || f.name == "glow" || f.name == "edges" || f.name == "gradient" || f.name == "texture" || f.name == "sortingLayer" || f.name == "order" ||
                   f.name == "ySortOffset" || f.name == "blend" || f.name == "emissive" || f.name == "brightness" || f.name == "gradientColor" || f.name == "gradientAngle" || f.name == "textureSize" || f.name == "outlineColor"))
        return false; // none of it is drawn (D-461)
    if (f.name == "gradient") return s.filled && scene::shapeCloses(s);
    if (f.name == "gradientColor") return s.filled && scene::shapeCloses(s) && s.gradient != scene::ShapeGradient::None;
    if (f.name == "gradientAngle") return s.filled && scene::shapeCloses(s) && s.gradient == scene::ShapeGradient::Linear;
    if (f.name == "size") return s.kind != Kind::Path;
    if (f.name == "rounding") return s.kind == Kind::Rectangle || s.kind == Kind::Star;
    if (f.name == "tips" || f.name == "inner") return s.kind == Kind::Star;
    if (f.name == "points" || f.name == "closed" || f.name == "edges") return s.kind == Kind::Path;
    if (f.name == "filled") return s.kind != Kind::Path || s.closed;
    if (f.name == "texture") return s.filled && scene::shapeCloses(s);
    if (f.name == "textureSize") return s.filled && scene::shapeCloses(s) && !s.texture.empty();
    if (f.name == "outlineColor") return s.outline > 0.0f;
    return true;
}

bool clothFieldVisible(const reflect::FieldInfo& f, const void* object) { // D-462
    const auto& c = *static_cast<const scene::Cloth*>(object);
    const bool modeled = !c.model.empty() || !c.part.empty();
    if (f.name == "size" || f.name == "columns" || f.name == "rows") return !modeled;
    if (f.name == "material") return !modeled && c.materialAsset.empty(); // a model has its own
    if (f.name == "pinDepth") return modeled && c.pin != scene::Cloth::Pin::Painted;
    if (f.name == "staysWithin") return c.model.empty() && !c.part.empty();
    return true;
}

bool collider3DFieldVisible(const reflect::FieldInfo& f, const void* object) {
    const auto& c = *static_cast<const scene::Collider3D*>(object);
    using Shape = scene::ColliderShape3D;
    if (f.name == "size") return c.shape == Shape::Box;
    if (f.name == "radius") return c.shape == Shape::Sphere || c.shape == Shape::Capsule;
    if (f.name == "height") return c.shape == Shape::Capsule;
    if (f.name == "model") return c.shape == Shape::Convex || c.shape == Shape::Mesh;
    if (f.name == "part") return (c.shape == Shape::Convex || c.shape == Shape::Mesh) && !c.model.empty();
    return true;
}

bool audioZoneFieldVisible(const reflect::FieldInfo& f, const void* object) { // D-366
    const auto& z = *static_cast<const scene::AudioZone*>(object);
    if (f.name == "size") return z.shape != scene::AudioZoneShape::Ball;
    if (f.name == "radius") return z.shape == scene::AudioZoneShape::Ball;
    if (f.name == "echoSeconds" || f.name == "brightness") return z.echo > 0.0f;
    return true;
}

bool joint3DFieldVisible(const reflect::FieldInfo& f, const void* object) { // D-364
    const auto& j = *static_cast<const scene::Joint3D*>(object);
    using Kind = scene::JointKind3D;
    const bool length = j.kind == Kind::Distance || j.kind == Kind::Spring || j.kind == Kind::Rope, hinge = j.kind == Kind::Hinge, slider = j.kind == Kind::Slider;
    if (f.name == "axis") return hinge || slider || (j.kind == Kind::Ball && j.useLimits);
    if (f.name == "autoConnect") return !length;
    if (f.name == "connectedAnchor") return length || !j.autoConnect;
    if (f.name == "autoLength") return length;
    if (f.name == "length") return length && !j.autoLength;
    if (f.name == "useLimits") return hinge || slider || j.kind == Kind::Ball;
    if (f.name == "lowerAngle") return hinge && j.useLimits;
    if (f.name == "upperAngle") return (hinge || j.kind == Kind::Ball) && j.useLimits;
    if (f.name == "lowerMove" || f.name == "upperMove") return slider && j.useLimits;
    if (f.name == "useMotor") return hinge || slider;
    if (f.name == "motorSpeed" || f.name == "maxMotorForce") return (hinge || slider) && j.useMotor;
    if (f.name == "springBack") return (hinge || slider) && !j.useMotor;
    if (f.name == "frequency" || f.name == "dampingRatio") return j.kind == Kind::Spring || ((hinge || slider) && j.springBack && !j.useMotor);
    return true;
}

bool animator3DFieldVisible(const reflect::FieldInfo& f, const void* object) {
    const auto& a = *static_cast<const scene::Animator3D*>(object);
    if (f.name == "clip" || f.name == "loop") return a.animator.empty(); // its states say them
    if (f.name == "rootJoint") return a.rootMotion;
    return true;
}

bool cameraFieldVisible(const reflect::FieldInfo& f, const void* object) {
    const auto& c = *static_cast<const scene::CameraComponent*>(object);
    const bool flat = c.mode == scene::CameraComponent::Mode::Orthographic2D, fixed = flat && c.drawsInto.empty() && c.resolution.x >= 1.0f && c.resolution.y >= 1.0f; // D-458
    if (f.name == "viewHeight") return (flat && !fixed) || c.mode == scene::CameraComponent::Mode::Orthographic3D;
    if (f.name == "pixelsPerUnit" || f.name == "pixelPerfect") return flat;
    if (f.name == "resolution") return flat && c.drawsInto.empty();
    if (f.name == "drawSmall") return fixed;
    if (f.name == "fovYDegrees") return !flat;
    return true;
}

bool postFieldVisible(const reflect::FieldInfo& f, const void* object) {
    const auto& p = *static_cast<const scene::PostProcessing3D*>(object);
    if (f.name == "smallestSize") return p.targetFps > 0.0f;
    return p.autoExposure || (f.name != "autoRange" && f.name != "autoSpeed");
}

bool lightFieldVisible(const reflect::FieldInfo& f, const void* object) {
    const auto& l = *static_cast<const scene::Light*>(object);
    const bool sun = l.kind == scene::Light::Kind::Directional;
    if (f.name == "range") return !sun;
    if (f.name == "spotAngle" || f.name == "spotSoftness") return l.kind == scene::Light::Kind::Spot;
    if (f.name == "shadowStrength") return l.shadows;
    if (f.name == "shadowStart") return !sun && l.shadows;
    if (f.name == "shadowDistance" || f.name == "shadowCascades") return sun && l.shadows;
    return true;
}

bool light2DFieldVisible(const reflect::FieldInfo& f, const void* object) { // D-356
    const auto& l = *static_cast<const scene::Light2D*>(object);
    if (f.name == "softness" || f.name == "shadowStrength") return l.shadows;
    if (f.name == "edge") return l.angle < 360.0f;
    if (f.name == "beamLayer" || f.name == "beamOrder") return l.beam > 0.0f;
    return true;
}
bool hazeFieldVisible(const reflect::FieldInfo& f, const void* object) {
    return (f.name != "patchSize" && f.name != "drift") || static_cast<const scene::Haze2D*>(object)->patches > 0.0f;
}

// The collision shape set up for the object's sprite (D-213); empty without one.
std::vector<math::vec2> spriteShapeOf(EditorContext& ctx, scene::EntityId e) {
    const scene::SpriteRenderer* sprite = ctx.scene->get<scene::SpriteRenderer>(e);
    const render::CachedTexture* texture = sprite && ctx.textures ? ctx.textures->get(sprite->texture) : nullptr;
    return texture && !texture->failed ? scene::spriteShape(*sprite, *texture) : std::vector<math::vec2>{};
}

// Whether an object lives in the 2D world: by its components, or for one without any that say, by the view it's edited in.
bool is2DObject(EditorContext& ctx, scene::EntityId e) {
    const scene::Scene& s = *ctx.scene;
    if (s.has<scene::MeshRenderer>(e) || s.has<scene::Light>(e)) return false;
    if (const auto* camera = s.get<scene::CameraComponent>(e)) return camera->mode == scene::CameraComponent::Mode::Orthographic2D;
    if (s.has<scene::SpriteRenderer>(e) || s.has<scene::Tilemap>(e)) return true;
    for (const reflect::TypeInfo* t : reflect::registry().components())
        if (t->name.ends_with("2D") && t->component->has(ctx.scene->world(), e)) return true;
    return ctx.is2D();
}

// Whether X, Y, one rotation and scale say it all: anything else that's set must not be hidden.
bool showsFlat(EditorContext& ctx, scene::EntityId e) {
    const scene::Transform& t = ctx.scene->transform(e);
    const auto none = [](float v) { return std::abs(v) < 1e-3f; };
    return is2DObject(ctx, e) && none(t.position.z) && none(t.rotation.x) && none(t.rotation.y) && none(t.scale.z - 1.0f);
}

std::optional<bool> transformRow2D(const reflect::FieldInfo& f, void* value, const char* label) {
    if (f.name == "rotation") {
        math::quat& q = *static_cast<math::quat*>(value);
        float degrees = math::degrees(math::toEuler(q).z);
        setRowAxis(2);
        const bool turned = floatRow(label, degrees, 0.5f, 0.0f, 0.0f, "%.1f", "Degrees, counter-clockwise");
        setRowAxis(0);
        if (!turned) return false;
        q = math::quat::fromEuler({0.0f, 0.0f, math::radians(degrees)});
        return true;
    }
    return vectorRow(label, &static_cast<math::vec3*>(value)->x, 2, f.name == "scale" ? 0.01f : 0.05f, "%.2f");
}

// A vector's axes, or a rotation's angles in radians. Nothing for other fields, and for colors, which are one value.
using AxisValues = std::array<float, 4>;
std::optional<AxisValues> axisValues(const reflect::FieldInfo& f, void* component) {
    using reflect::Kind;
    if (f.attributes.flag("Color")) return std::nullopt;
    const void* value = f.get(component);
    AxisValues out{};
    switch (f.type->kind) {
    case Kind::Vec2: std::memcpy(out.data(), value, 2 * sizeof(float)); return out;
    case Kind::Vec3: std::memcpy(out.data(), value, 3 * sizeof(float)); return out;
    case Kind::Vec4: std::memcpy(out.data(), value, 4 * sizeof(float)); return out;
    case Kind::Quat: {
        const math::vec3 e = math::toEuler(*static_cast<const math::quat*>(value));
        return AxisValues{e.x, e.y, e.z, 0.0f};
    }
    default: return std::nullopt;
    }
}

void copyChangedAxes(const reflect::FieldInfo& f, void* to, void* from, const AxisValues& before) {
    using reflect::Kind;
    const AxisValues now = *axisValues(f, from);
    AxisValues value = *axisValues(f, to);
    const bool turn = f.type->kind == Kind::Quat;
    const float least = turn ? 1e-4f : 0.0f; // angles come back from a quaternion a little off
    bool changed = false;
    for (usize i = 0; i < value.size(); ++i)
        if (std::fabs(now[i] - before[i]) > least || (touchedAxes() >> i & 1u)) {
            value[i] = now[i];
            changed = true;
        }
    if (!changed) return;
    if (turn) *static_cast<math::quat*>(f.get(to)) = math::quat::fromEuler({value[0], value[1], value[2]});
    else std::memcpy(f.get(to), value.data(), (f.type->kind == Kind::Vec2 ? 2 : f.type->kind == Kind::Vec3 ? 3 : 4) * sizeof(float));
}

} // namespace

InspectorPanel::InspectorPanel() : Panel("Inspector", "Inspector", icons::kBox) {}

std::vector<HeaderAction> InspectorPanel::headerActions() const {
    return {{icons::kLockOpen, m_locked ? "Unlock" : "Lock to current selection", m_locked}};
}

void InspectorPanel::onHeaderAction(EditorContext& ctx, int index) {
    if (index == 0) {
        m_locked = !m_locked;
        m_lockedEntity = ctx.selected;
    }
}

void InspectorPanel::draw(EditorContext& ctx) {
    // Looking at the past of a paused game (D-284): read only, as it goes when the game resumes.
    ImGui::BeginDisabled(ctx.timeTraveling);
    drawInspector(ctx);
    ImGui::EndDisabled();
}

void InspectorPanel::drawInspector(EditorContext& ctx) {
    finishMaterial(ctx); // whatever is shown now
    if (showsAsset(ctx)) {
        drawAsset(ctx);
        return;
    }
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const scene::EntityId id = m_locked ? m_lockedEntity : ctx.selected;
    scene::Scene& scn = *ctx.scene;
    if (!scn.exists(id)) {
        ui::emptyState(icons::kPointer, "Nothing selected", "Select an object or an asset to edit it.");
        return;
    }
    if (id != m_lastEntity) m_modelPicked = false; // "Model" chosen but no file picked yet: per selection
    m_lastEntity = id;
    ImGui::PushID(static_cast<int>(id.index));
    // A game UI element (polish 3.14): a type badge, no tag or layer, shorter section names.
    const bool uiElement = isUiElement(scn, id);
    const char* uiBadge = uiElement ? uiTypeName(scn, id) : nullptr;
    const float badgeW = uiBadge ? ui::textSize(fonts().medium, m.fontCaption, uiBadge).x + 18.0f : 0.0f;

    // A locked object or UI element (D-128, D-390): read only until unlocked.
    const bool locked = isLocked(scn, id);
    // What's changed here changes on every selected object, but for the locked ones.
    std::vector<scene::EntityId> selectedNow = ctx.selectedEntities();
    std::erase_if(selectedNow, [&](scene::EntityId o) { return o != id && isLocked(scn, o); });
    const auto anyOther = [&](auto&& unlike) { return selectedNow.size() > 1 && std::ranges::any_of(selectedNow, unlike); };
    // --- Header: active checkbox, name, copy ---
    {
        ImGui::BeginDisabled(locked);
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float h = m.fieldHeight;
        ImGui::SetCursorScreenPos({start.x, start.y + (h - m.checkboxSize) * 0.5f});
        const ui::Mixed mixedActive(anyOther([&](scene::EntityId o) { return scn.info(o).active != scn.info(id).active; }));
        if (ui::checkbox("##active", scn.info(id).active)) {
            for (const scene::EntityId o : selectedNow) scn.info(o).active = scn.info(id).active;
            ctx.commands->markEdit(); // a click on a ui::checkbox is a step of its own
        }
        ImGui::SetCursorScreenPos({start.x + m.checkboxSize + 10.0f, start.y});
        char name[128];
        std::snprintf(name, sizeof(name), "%s", scn.info(id).name.c_str());
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 40.0f - actionsWidth() - 4.0f - (uiBadge ? badgeW + 8.0f : 0.0f));
        ImGui::PushFont(fonts().semibold, m.fontTitle);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.0f, (h - m.fontTitle) * 0.5f});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m.radiusButton);
        ImGui::PushStyleColor(ImGuiCol_Border, c.borderControl.u32());
        if (ImGui::InputText("##name", name, sizeof(name))) scn.info(id).name = name;
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        ImGui::PopFont();
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 8.0f);
        if (uiBadge) { // mockup 09: "Text", "Button"
            const ImVec2 bp{ImGui::GetCursorScreenPos().x, start.y + (h - 20.0f) * 0.5f};
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(bp, {bp.x + badgeW, bp.y + 20.0f}, c.bgBadge.u32(), m.radiusChip);
            const ImVec2 bs = ui::textSize(fonts().medium, m.fontCaption, uiBadge);
            ui::drawText(dl, fonts().medium, m.fontCaption, {bp.x + 9.0f, IM_ROUND(bp.y + (20.0f - bs.y) * 0.5f)},
                         c.textSecondary.u32(), uiBadge);
            ImGui::Dummy({badgeW, h});
            ImGui::SameLine(0.0f, 8.0f);
        }
        ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, start.y});
        if (ui::iconButton("##copy", icons::kCopy, h, "Copy name", false, true)) ImGui::SetClipboardText(scn.info(id).name.c_str());
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, start.y});
        drawActions(ctx); // the lock (D-080)
        ImGui::SetCursorScreenPos({start.x, start.y + h + 8.0f});
    }

    // --- Tag / Layer (not for UI elements) ---
    ImGui::BeginDisabled(locked);
    if (!uiElement) {
        const float avail = ImGui::GetContentRegionAvail().x;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, "Tag");
        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi,
                     {p.x, IM_ROUND(p.y + (m.inputHeight - ts.y) * 0.5f)}, c.textSecondary.u32(), "Tag");
        ImGui::SetCursorScreenPos({p.x + 40.0f, p.y});
        const float fieldW = (avail - 40.0f - 52.0f - 8.0f) * 0.5f;
        // Tag: free text, with the common tags one click away.
        {
            char tag[64];
            std::snprintf(tag, sizeof(tag), "%s", scn.info(id).tag.c_str());
            // One field with a chevron at its right, as the dropdowns: typed in, or picked.
            constexpr float kPick = 22.0f;
            const ImVec2 field = ImGui::GetCursorScreenPos();
            ImGui::SetNextItemWidth(fieldW - kPick);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.0f, (m.inputHeight - m.fontUi) * 0.5f});
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m.radiusInput);
            ImGui::PushStyleColor(ImGuiCol_Border, 0);
            if (ImGui::InputTextWithHint("##tag", "Untagged", tag, sizeof(tag)))
                for (const scene::EntityId o : selectedNow) scn.info(o).tag = tag;
            {
                const ui::Mixed mixedTag(anyOther([&](scene::EntityId o) { return scn.info(o).tag != scn.info(id).tag; }));
                ui::mixedCover();
            }
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);
            ImGui::SameLine(0.0f, 0.0f);
            const ImVec2 end{field.x + fieldW, field.y + m.inputHeight};
            if (ImGui::InvisibleButton("##tags", {kPick, m.inputHeight})) ui::openMenu("##tagMenu", field, end);
            const bool over = ImGui::IsItemHovered();
            ImDrawList* tdl = ImGui::GetWindowDrawList();
            tdl->AddRectFilled({end.x - kPick - 2.0f, field.y}, end, c.bgInput.u32(), m.radiusInput);
            tdl->AddRect(field, end, (over ? c.borderDashed : c.borderControl).u32(), m.radiusInput);
            ui::drawIcon(tdl, icons::kChevronDown, {end.x - 12.0f, (field.y + end.y) * 0.5f}, 12.0f, (over ? c.textPrimary : c.textSecondary).u32());
            if (ui::beginPopup("##tagMenu")) {
                for (const char* t : {"", "Player", "Enemy", "Collectible", "Ground", "Hazard", "Goal", "MainCamera"})
                    if (ui::menuItem(*t ? t : "Untagged", nullptr, scn.info(id).tag == t)) {
                        for (const scene::EntityId o : selectedNow) scn.info(o).tag = t;
                        ctx.commands->markEdit();
                    }
                ui::endPopup();
            }
        }
        ImGui::SameLine(0.0f, 10.0f);
        const ImVec2 lp = ImGui::GetCursorScreenPos();
        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi,
                     {lp.x, IM_ROUND(lp.y + (m.inputHeight - ts.y) * 0.5f)}, c.textSecondary.u32(), "Layer");
        ImGui::SetCursorScreenPos({lp.x + 44.0f, lp.y});
        // Layer: the project's collision layers (D-041); unnamed slots stay hidden.
        auto layerName = [&](i32 l) -> std::string {
            const std::string& n = ctx.project && l >= 0 && l < 16 ? ctx.project->layerNames[static_cast<usize>(l)] : std::string();
            return !n.empty() ? n : l == 0 ? std::string("Default") : std::format("Layer {}", l);
        };
        const i32 current = scn.info(id).layer;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        const ui::Mixed mixedLayer(anyOther([&](scene::EntityId o) { return scn.info(o).layer != current; }));
        if (ui::beginCombo("##layer", layerName(current).c_str())) {
            for (i32 l = 0; l < 16; ++l) {
                const bool named = l == 0 || (ctx.project && !ctx.project->layerNames[static_cast<usize>(l)].empty());
                if (!named && l != current) continue;
                if (ui::comboItem(std::format("{}  {}", l, layerName(l)).c_str(), l == current) && (l != current || ui::mixed())) {
                    for (const scene::EntityId o : selectedNow) scn.info(o).layer = l;
                    ctx.commands->markEdit();
                }
            }
            ui::menuSeparator();
            if (ui::comboItem("Edit Layers...") && ctx.openProjectSettings) ctx.openProjectSettings(ProjectPage::CollisionLayers);
            ui::endCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Collision layer: which objects collide is set in Project Settings");
    }
    ImGui::EndDisabled();
    ImGui::Dummy({0, 4.0f}); // each section brings its own line

    // Prefab instance (D-037): the prefab, and Open / Select / Apply / Revert.
    const scene::EntityId prefabRoot = scene::instanceRoot(scn, id);
    const scene::Scene* prefab = nullptr;
    if (prefabRoot != scene::kNoEntity && ctx.prefabs) {
        const std::string path = scn.get<scene::PrefabLink>(id)->prefab;
        prefab = ctx.prefabs->get(path);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        const float bw = m.inputHeight + 4.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, {p.x + w - 4.0f * bw - 4.0f, p.y + m.inputHeight}, c.bgSelected.u32(), m.radiusInput);
        const bool map = assets::madeElsewhere(path), spine = path.ends_with(".json");
        ui::drawIcon(dl, spine ? icons::kUser : map ? icons::kMap : icons::kBox, {p.x + 14.0f, p.y + m.inputHeight * 0.5f}, m.iconSize, c.accentText.u32());
        const std::string label = path.substr(path.find_last_of('/') + 1) + (prefab ? "" : "  (missing)") +
                                  (prefabRoot != id ? "  · part" : "");
        const ImVec2 ts = ui::textSize(fonts().medium, m.fontUi, label);
        ui::drawText(dl, fonts().medium, m.fontUi, {p.x + 28.0f, IM_ROUND(p.y + (m.inputHeight - ts.y) * 0.5f)},
                     c.textOnSelected.u32(), label);
        ImGui::SetCursorScreenPos({p.x + w - 4.0f * bw, p.y});
        if (ui::iconButton("##openprefab", icons::kFolderOpen, m.inputHeight, spine ? "Open its file" : map ? "Open the map in its program" : "Open Prefab", false, true) && ctx.openSceneAsset)
            ctx.openSceneAsset(path);
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##selectprefab", icons::kSearch, m.inputHeight, "Select the prefab asset", false, true)) ctx.selectedAsset = path;
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::BeginDisabled(ctx.playing || !prefab || map); // only its own program writes such a file (D-376, D-378)
        if (ui::iconButton("##applyprefab", icons::kUpload, m.inputHeight, spine ? "It's changed in Spine" : map ? "A map is changed in the program it was made with" : "Apply: write this instance to the prefab", false, true))
            if (const std::string error = ctx.commands->applyPrefab(id); !error.empty()) log::error("Apply Prefab: {}", error);
        ImGui::EndDisabled();
        ImGui::BeginDisabled(ctx.playing || !prefab);
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##revertprefab", icons::kRotateCw, m.inputHeight, "Revert to the prefab's values", false, true))
            ctx.commands->revertPrefab(id);
        ImGui::EndDisabled();
        ImGui::SetCursorScreenPos({p.x, p.y + m.inputHeight + 8.0f});
        if (!scn.exists(id)) { // Revert can remove objects (not this one, but be safe)
            ImGui::PopID();
            return;
        }
        prefab = ctx.prefabs->get(scn.get<scene::PrefabLink>(id)->prefab); // Apply may have reloaded it
    }

    // Several objects selected: edits apply to each one that has the component.
    if (selectedNow.size() > 1) {
        const std::string note = std::format("{} objects selected · edits apply to all of them", selectedNow.size());
        ui::text(note.c_str(), fonts().regular, m.fontCaption, c.textMuted.u32());
        ImGui::Dummy({0, 4.0f});
    }

    if (locked) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, {p.x + w, p.y + m.inputHeight}, c.bgRaised.u32(), m.radiusInput);
        ui::drawIcon(dl, icons::kLock, {p.x + 14.0f, p.y + m.inputHeight * 0.5f}, m.iconSize, c.textSecondary.u32());
        const char* note = lockedSelf(scn, id) ? "Locked" : "Locked by a parent";
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, note);
        ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 28.0f, IM_ROUND(p.y + (m.inputHeight - ts.y) * 0.5f)},
                     c.textSecondary.u32(), note);
        if (lockedSelf(scn, id) && !ctx.playing) {
            ImGui::SetCursorScreenPos({p.x + w - 78.0f, p.y + 2.0f});
            if (ui::secondaryButton("##unlock", icons::kLockOpen, "Unlock", {76.0f, m.inputHeight - 4.0f}))
                toggleLocked(ctx, id);
        }
        ImGui::SetCursorScreenPos({p.x, p.y + m.inputHeight + 8.0f});
    }
    ImGui::BeginDisabled(locked && isLocked(scn, id)); // (Unlock may have just run)

    // --- Components: generated from reflection (D-035) ---
    const ThemeColors& tc = colors();
    ecs::World& world = scn.world();
    const reflect::TypeInfo* removeType = nullptr;
    bool paste = false;
    for (const reflect::TypeInfo* t : reflect::registry().components()) {
        if (t->attributes.flag("Hidden")) continue; // EntityInfo, Hierarchy
        void* comp = t->component->get(world, id);
        if (!comp) continue;
        const bool isTransform = t->id == reflect::typeId<scene::Transform>();
        if (isTransform && scn.kind(id) == scene::EntityKind::Ui) continue; // placed by its UI Rect (D-102)
        if (uiElement && (t->id == reflect::typeId<scene::UiNavigation>() || t->id == reflect::typeId<scene::UiEvents>()))
            continue; // the Navigation and Events sections show them
        if (t->id == reflect::typeId<scene::UiCanvas>() && scene::canvasOf(scn, id) != id)
            continue; // a UI component inside another UI: its canvas settings don't apply there (polish 3.18)
        // Header: enable flag, icon, title, badge.
        bool* enabled = nullptr;
        if (const reflect::FieldInfo* f = t->field("enabled"); f && f->type->kind == reflect::Kind::Bool)
            enabled = static_cast<bool*>(f->get(comp));
        const bool enabledBefore = enabled && *enabled;
        std::string title(t->displayName);
        // A UI element's sections drop the "UI " (mockup 09: Rect, Text, Button).
        if (uiElement && title.starts_with("UI ")) title = title.substr(3);
        const char* badge = nullptr;
        ImU32 badgeColor = 0;
        if (t->id == reflect::typeId<scene::Collider2D>() && static_cast<scene::Collider2D*>(comp)->sensor) title = "Trigger 2D";
        if (t->id == reflect::typeId<scene::Rotator>()) {
            badge = "C++";
            badgeColor = tc.iconCpp.u32();
        }
        bool& expanded = m_expanded.try_emplace(t->id, true).first->second;
        bool remove = false, pasteNew = false;
        const std::string headerId(t->name);
        // Play mode: "Keep Values After Play" copies this component back to the scene on Stop.
        const bool kept = ctx.playing && ctx.keepsOnStop(id, t->id);
        if (kept) {
            badge = "KEEP";
            badgeColor = tc.accentText.u32();
        }
        // A 2D object's Transform is X, Y, one rotation and scale (D-226).
        const std::vector<scene::EntityId> all = selectedNow.empty() ? std::vector<scene::EntityId>{id} : selectedNow;
        bool flat = false;
        if (isTransform) {
            if (m_fullFor != id) m_fullFor = scene::kNoEntity;
            // Not back to 2D as soon as Z is 0: a drag may be passing through it.
            if (!std::ranges::all_of(all, [&](scene::EntityId o) { return showsFlat(ctx, o); })) m_fullFor = id;
            flat = !m_allAxes && m_fullFor != id;
        }
        const std::function<void()> menuItems = [&] {
            if (isTransform && std::ranges::all_of(all, [&](scene::EntityId o) { return is2DObject(ctx, o); })) {
                if (ui::menuItem("Show All Axes", nullptr, m_allAxes)) m_allAxes = !m_allAxes;
                ui::debugRect("menu.Show All Axes");
                ui::menuSeparator();
            }
            if ((t->id == reflect::typeId<scene::ParticleEmitter2D>() || t->id == reflect::typeId<scene::ParticleEmitter3D>()) && !ctx.playing) { // starting points (D-139, D-287)
                if (ui::beginMenu("Start From")) {
                    for (const ParticlePreset p : particlePresets())
                        if (ui::menuItem(particlePresetName(p))) ctx.commands->applyEffectPreset(id, p);
                    ui::endMenu();
                }
                ui::menuSeparator();
            }
            // Every selected object's; what the Inspector doesn't show keeps its value.
            const auto setValues = [&](const void* from, const char* what) {
                for (const scene::EntityId o : all)
                    if (void* to = t->component->get(world, o))
                        for (const reflect::FieldInfo& f : t->fields)
                            if (!f.attributes.flag("Hidden") && !f.attributes.flag("ReadOnly")) reflect::copyValue(*f.type, f.get(to), f.get(from));
                ctx.commands->markEdit(std::format("{} {}", what, t->displayName));
            };
            if (ui::menuItem("Reset")) {
                const std::shared_ptr<void> fresh = copyOf(*t, comp);
                t->destruct(fresh.get());
                t->construct(fresh.get());
                setValues(fresh.get(), "Reset");
            }
            ui::menuSeparator();
            if (ui::menuItem("Remove Component", nullptr, false, !isTransform)) remove = true;
            ui::menuSeparator();
            if (ui::menuItem("Copy Component")) {
                ctx.componentClip = {t, nullptr, copyOf(*t, comp)};
                ctx.scriptClip.reset();
            }
            pasteNew = pasteAsNewItem(ctx, id);
            if (ui::menuItem("Paste Component Values", nullptr, false, ctx.componentClip.type == t)) setValues(ctx.componentClip.value.get(), "Paste");
            if (!ctx.playing) return;
            ui::menuSeparator();
            if (ui::menuItem("Keep Values After Play", nullptr, kept)) {
                for (const scene::EntityId o : selectedNow.empty() ? std::vector<scene::EntityId>{id} : selectedNow) {
                    if (!t->component->has(world, o)) continue;
                    const std::pair key{scn.guid(o), static_cast<const void*>(t->id)};
                    if (kept) std::erase(ctx.keepOnStop, key);
                    else if (std::find(ctx.keepOnStop.begin(), ctx.keepOnStop.end(), key) == ctx.keepOnStop.end())
                        ctx.keepOnStop.push_back(key);
                }
            }
        };
        if (componentHeader(headerId.c_str(), expanded, enabled, iconByName(t->attributes.text("Icon")), kindColor(componentKind(*t)).u32(),
                            title.c_str(), badge, badgeColor, icons::kEllipsisVertical, menuItems, {}, t->attributes.text("Tooltip"))) {
            ImGui::PushID(headerId.c_str());
            std::vector<const void*> copies; // the other selected objects' (D-391)
            for (const scene::EntityId o : selectedNow)
                if (o != id)
                    if (const void* other = t->component->get(world, o)) copies.push_back(other);
            const Others others(*t, comp, std::move(copies));
            if (t->id == reflect::typeId<scene::MeshRenderer>()) {
                std::vector<scene::MeshRenderer*> meshes;
                for (const scene::EntityId o : selectedNow)
                    if (scene::MeshRenderer* other = o != id ? scn.get<scene::MeshRenderer>(o) : nullptr) meshes.push_back(other);
                drawMeshRenderer(ctx, id, *static_cast<scene::MeshRenderer*>(comp), meshes);
            } else if (t->id == reflect::typeId<scene::Tilemap>()) {
                drawTilemap(ctx, *static_cast<scene::Tilemap*>(comp));
            } else {
                // Copy each changed field to the other selected objects with this component. Of a vector or a rotation only
                // the axes that changed: an X typed for several objects leaves each its own Y.
                std::vector<std::pair<const reflect::FieldInfo*, AxisValues>> axesBefore;
                if (selectedNow.size() > 1)
                    for (const reflect::FieldInfo& f : t->fields)
                        if (const std::optional<AxisValues> v = axisValues(f, comp)) axesBefore.emplace_back(&f, *v);
                const FieldChanged propagate = [&](const reflect::FieldInfo& f) {
                    const auto was = std::ranges::find(axesBefore, &f, &std::pair<const reflect::FieldInfo*, AxisValues>::first);
                    for (const scene::EntityId o : selectedNow)
                        if (o != id)
                            if (void* other = t->component->get(world, o)) {
                                if (was != axesBefore.end()) copyChangedAxes(f, other, comp, was->second);
                                else reflect::copyValue(*f.type, f.get(other), f.get(comp));
                            }
                };
                // Prefab instances: mark the fields that differ from the prefab.
                const FieldMarked overridden = [&](const reflect::FieldInfo& f) {
                    return scene::isOverridden(scn, id, *prefab, *t, &f);
                };
                // Play mode: remember what the user changed (amber outline, note below).
                const FieldChanged changed = [&](const reflect::FieldInfo& f) {
                    if (selectedNow.size() > 1) propagate(f);
                    if (t->id == reflect::typeId<scene::Collider2D>() && f.name == "shape") // a new polygon starts as the box (D-212)
                        for (const scene::EntityId o : selectedNow.empty() ? std::vector<scene::EntityId>{id} : selectedNow)
                            if (scene::Collider2D* c2 = scn.get<scene::Collider2D>(o);
                                c2 && c2->shape == scene::ColliderShape2D::Polygon && c2->points.empty()) {
                                c2->points = spriteShapeOf(ctx, o);
                                if (!c2->points.empty()) {
                                    c2->offset = {};
                                    continue;
                                }
                                const math::vec2 h = c2->size * 0.5f;
                                c2->points = {{-h.x, -h.y}, {h.x, -h.y}, {h.x, h.y}, {-h.x, h.y}};
                            }
                    if (t->id == reflect::typeId<scene::Shape2D>() && f.name == "kind") // a new path starts as the box it was
                        for (const scene::EntityId o : selectedNow.empty() ? std::vector<scene::EntityId>{id} : selectedNow)
                            if (scene::Shape2D* s2 = scn.get<scene::Shape2D>(o); s2 && s2->kind == scene::ShapeKind::Path && s2->points.empty()) {
                                const math::vec2 h = s2->size * 0.5f;
                                s2->points = {{{-h.x, -h.y}}, {{h.x, -h.y}}, {{h.x, h.y}}, {{-h.x, h.y}}};
                            }
                    if (!ctx.playing) return;
                    for (const scene::EntityId o : selectedNow.empty() ? std::vector<scene::EntityId>{id} : selectedNow) {
                        const EditorContext::LiveEdit edit{scn.guid(o), t->id, std::string(f.name)};
                        if (std::find(ctx.liveEdits.begin(), ctx.liveEdits.end(), edit) == ctx.liveEdits.end())
                            ctx.liveEdits.push_back(edit);
                    }
                };
                const FieldMarked live = [&](const reflect::FieldInfo& f) { return ctx.playing && ctx.editedLive(id, t->id, f.name); };
                const std::vector<scene::EntityId> targets = selectedNow.empty() ? std::vector<scene::EntityId>{id} : selectedNow;
                // Anchor presets (D-105, polish 3.14): the element stays where it is; its position and size are
                // worked out again.
                if (t->id == reflect::typeId<scene::UiRect>()) uiAnchorRow(ctx, *static_cast<scene::UiRect*>(comp), targets);
                FieldFilter filter = nullptr;
                if (t->id == reflect::typeId<scene::Collider2D>()) filter = colliderFieldVisible;
                if (t->id == reflect::typeId<scene::Shape2D>()) filter = shapeFieldVisible;
                if (t->id == reflect::typeId<scene::Collider3D>()) filter = collider3DFieldVisible;
                if (t->id == reflect::typeId<scene::Cloth>()) filter = clothFieldVisible;
                if (t->id == reflect::typeId<scene::AudioZone>()) filter = audioZoneFieldVisible;
                if (t->id == reflect::typeId<scene::Joint3D>()) filter = joint3DFieldVisible;
                if (t->id == reflect::typeId<scene::Light>()) filter = lightFieldVisible;
                if (t->id == reflect::typeId<scene::Light2D>()) filter = light2DFieldVisible;
                if (t->id == reflect::typeId<scene::Haze2D>()) filter = hazeFieldVisible;
                if (t->id == reflect::typeId<scene::MaterialValues>() && shadedMaterial(ctx, id))
                    filter = [](const reflect::FieldInfo& f, const void*) { return f.name != "values"; }; // rows of their own (D-355)
                if (t->id == reflect::typeId<scene::MorphTargets>()) filter = [](const reflect::FieldInfo& f, const void*) { return f.name != "values"; }; // the model's, by name (D-454)
                if (t->id == reflect::typeId<scene::SpriteSkin>()) // what it wears is picked in a row of its own, and Spine makes its own mesh (D-378)
                    filter = [](const reflect::FieldInfo& f, const void* skin) {
                        return f.name != "outfit" && (static_cast<const scene::SpriteSkin*>(skin)->slots.empty() || (f.name != "detail" && f.name != "outlineAlpha"));
                    };
                if (t->id == reflect::typeId<scene::CameraComponent>()) filter = cameraFieldVisible;
                if (t->id == reflect::typeId<scene::PostProcessing3D>()) filter = postFieldVisible;
                if (t->id == reflect::typeId<scene::Animator3D>()) filter = animator3DFieldVisible;
                if (t->id == reflect::typeId<scene::UiRect>()) filter = uiRectFieldVisible;
                if (t->id == reflect::typeId<scene::UiImage>()) filter = uiImageFieldVisible;
                if (uiElement && (t->id == reflect::typeId<scene::UiToggle>() || t->id == reflect::typeId<scene::UiSlider>() ||
                                  t->id == reflect::typeId<scene::UiTextInput>()))
                    filter = uiControlFieldVisible; // their calls are in the Events section
                const std::function<void()> openFonts = !ctx.openFontPicker ? std::function<void()>{} : [&] {
                    // The font picker (D-103): the choice goes to every selected text.
                    {
                        const auto& text = *static_cast<scene::UiText*>(comp);
                        std::vector<Guid> fontTargets;
                        for (const scene::EntityId o : targets) fontTargets.push_back(scn.guid(o));
                        ctx.openFontPicker(text.font, scn.name(id), !text.smooth,
                                           [&ctx, fontTargets](const std::string& asset, bool crisp) {
                                               for (const Guid& g : fontTargets)
                                                   if (scene::UiText* t2 = ctx.scene->get<scene::UiText>(ctx.scene->find(g))) {
                                                       t2->font = asset;
                                                       t2->smooth = !crisp;
                                                   }
                                               ctx.commands->markEdit("Set Font");
                                           });
                    }
                };
                const auto extras = [&] { // what it has beside its fields
                    if (t->id == reflect::typeId<scene::Collider2D>())
                        if (std::vector<math::vec2> shape = spriteShapeOf(ctx, id); !shape.empty()) { // D-213
                            auto& collider = *static_cast<scene::Collider2D*>(comp);
                            const bool same = collider.shape == scene::ColliderShape2D::Polygon && collider.points == shape && collider.offset == math::vec2{};
                            if (ui::secondaryButton("##spriteShape", icons::kImage, "Use Sprite's Shape",
                                                    {ImGui::GetContentRegionAvail().x, metrics().inputHeight}, same)) {
                                collider.shape = scene::ColliderShape2D::Polygon;
                                collider.points = std::move(shape);
                                collider.offset = {};
                                ctx.commands->markEdit("Use Sprite's Shape");
                            }
                            ui::debugRect("sprite-shape");
                        }
                    if (t->id == reflect::typeId<scene::SpriteRenderer>()) ownSettingsButton(ctx, id);
                    if (t->id == reflect::typeId<scene::MaterialValues>() && drawMaterialValues(ctx, id, *static_cast<scene::MaterialValues*>(comp))) changed(*t->field("values"));
                    if (t->id == reflect::typeId<scene::MorphTargets>() && drawMorphTargets(ctx, id, *static_cast<scene::MorphTargets*>(comp))) changed(*t->field("values"));
                    if (t->id == reflect::typeId<scene::UiImage>()) uiImageBorders(ctx, *static_cast<scene::UiImage*>(comp), targets);
                    if (ctx.playing) {
                        std::string names;
                        int count = 0;
                        for (const reflect::FieldInfo& f : t->fields)
                            if (ctx.editedLive(id, t->id, f.name)) {
                                names += (names.empty() ? "" : ", ") + std::string(f.displayName);
                                ++count;
                            }
                        if (count) {
                            ImGui::Dummy({0.0f, 2.0f});
                            ui::text(std::format("{} changed in play mode{}", names, kept ? " (kept on Stop)" : ""), fonts().regular,
                                     m.fontUi, tc.playTint.u32());
                        }
                    }
                    if (t->id == reflect::typeId<scene::AudioSource>())
                        drawAudioSourceExtras(ctx, *static_cast<scene::AudioSource*>(comp));
                    if (t->id == reflect::typeId<scene::NavigationMesh>())
                        drawNavigationExtras(ctx, id, *static_cast<scene::NavigationMesh*>(comp));
                    if (t->id == reflect::typeId<scene::WorldStreamer>())
                        drawWorldStreamerExtras(ctx, *static_cast<scene::WorldStreamer*>(comp));
                    if (t->id == reflect::typeId<scene::Scatter>()) drawScatterExtras(ctx, id, *static_cast<scene::Scatter*>(comp));
                    if (t->id == reflect::typeId<scene::SpriteSkin>()) drawSkinExtras(ctx, id, *static_cast<scene::SpriteSkin*>(comp));
                    if (t->id == reflect::typeId<scene::ParticleEmitter2D>())
                        drawParticleExtras(ctx, id, *static_cast<scene::ParticleEmitter2D*>(comp));
                };
                if (t->id == reflect::typeId<scene::Terrain3D>()) drawTerrainExtras(ctx, id, *static_cast<const scene::Terrain3D*>(comp)); // first: its layers are long
                if (t->id == reflect::typeId<scene::Foliage>()) drawFoliageExtras(ctx, id, *static_cast<const scene::Foliage*>(comp));
                if (t->id == reflect::typeId<scene::UiText>())
                    uiTextSection(ctx, *t, *static_cast<scene::UiText*>(comp), changed, openFonts), extras();
                else if (t->id == reflect::typeId<scene::UiButton>())
                    uiButtonSection(ctx, *t, *static_cast<scene::UiButton*>(comp), changed), extras();
                else
                    drawFields(ctx, *t, comp, filter, changed, prefab ? overridden : FieldMarked{}, live, flat ? FieldRow(transformRow2D) : FieldRow{}, extras);
            }
            ImGui::PopID();
            ImGui::Dummy({0, 2.0f});
        }
        if (enabled && *enabled != enabledBefore) { // the header's enable checkbox: to every selected object
            for (const scene::EntityId o : selectedNow)
                if (o != id)
                    if (void* other = t->component->get(world, o)) *static_cast<bool*>(t->field("enabled")->get(other)) = *enabled;
            ctx.commands->markEdit();
        }
        endSection();
        if (remove) removeType = t;
        if (pasteNew) paste = true;
    }
    if (uiElement && scn.has<scene::UiButton>(id)) { // keyboard and gamepad, then events (mockup 11)
        uiNavigationSection(ctx, id);
        endSection();
        uiEventsSection(ctx, id);
        endSection();
    }
    if (uiElement) { // how scripts reach it (mockup 09)
        uiScriptAccess(ctx, id);
        endSection();
    }
    if (removeType) { // after the loop: removing invalidates the pool being drawn
        for (const scene::EntityId o : selectedNow.empty() ? std::vector<scene::EntityId>{id} : selectedNow)
            removeType->component->remove(world, o);
        ctx.commands->markEdit();
    }

    if (paste) pasteAsNew(ctx, id); // after it too: adding can move what's drawn

    drawScripts(ctx, id, prefab);
    if (ctx.extensions) ctx.extensions->drawSections(id); // what packages show for these (D-407)
    if (!scn.exists(id)) { // one of them removed it
        ImGui::EndDisabled();
        ImGui::PopID();
        return;
    }

    ImGui::Dummy({0, 10.0f});
    addComponentMenu(ctx, id);
    ImGui::EndDisabled();
    ImGui::PopID();
}

// Paste Component as New: what was copied, on the objects that don't have one. True when it was chosen.
bool InspectorPanel::pasteAsNewItem(EditorContext& ctx, scene::EntityId id) {
    const reflect::TypeInfo* t = ctx.componentClip.type;
    return ui::menuItem("Paste Component as New", nullptr, false, ctx.scriptClip || (t && !t->component->has(ctx.scene->world(), id)));
}

void InspectorPanel::pasteAsNew(EditorContext& ctx, scene::EntityId id) {
    std::vector<scene::EntityId> targets = ctx.selectedEntities();
    if (targets.empty()) targets.push_back(id);
    if (ctx.scriptClip) {
        scene::ScriptEntry entry = *ctx.scriptClip;
        entry.id = scene::makeScript(entry.language, scene::scriptSource(entry)).id; // its own
        for (const scene::EntityId o : targets) scene::addScript(*ctx.scene, o, entry);
        ctx.commands->markEdit("Paste Script");
        return;
    }
    const reflect::TypeInfo& t = *ctx.componentClip.type;
    ecs::World& world = ctx.scene->world();
    for (const scene::EntityId o : targets)
        if (!t.component->has(world, o)) t.copy(t.component->add(world, o), ctx.componentClip.value.get());
    ctx.commands->markEdit(std::format("Paste {}", t.displayName));
}

void InspectorPanel::addComponentMenu(EditorContext& ctx, scene::EntityId id) {
    const ThemeMetrics& m = metrics();
    if (ui::dashedButton("##addcomp", icons::kPlus, "Add Component", m.fieldHeight + 10.0f))
        ui::openMenu("##addComponent");
    ui::debugRect("add");
    if (std::exchange(ctx.addComponentRequest, false)) { // from another panel's menu: at the top, wherever the button is
        const ImGuiWindow* w = ImGui::GetCurrentWindow();
        ui::openMenu("##addComponent", {ImGui::GetItemRectMin().x, w->Pos.y}, {ImGui::GetItemRectMax().x, w->Pos.y + 40.0f});
    }
    if (!ui::beginPopup("##addComponent", ImGui::GetItemRectSize().x)) return;
    // Typing finds a component or script by name; the list alone is longer than some windows.
    if (ImGui::IsWindowAppearing()) {
        m_addSearch[0] = '\0';
        ImGui::SetKeyboardFocusHere();
    }
    ui::searchField("##search", m_addSearch, sizeof(m_addSearch), "Search", ImGui::GetContentRegionAvail().x, m.inputHeight);
    const std::string_view search = m_addSearch;
    const auto matches = [&](std::string_view name) {
        return std::ranges::search(name, search, {}, [](char c) { return std::tolower(static_cast<unsigned char>(c)); },
                                   [](char c) { return std::tolower(static_cast<unsigned char>(c)); }).begin() != name.end() || search.empty();
    };
    // Every reflected component, grouped by its Category (in registration order).
    std::vector<std::string_view> categories;
    const auto all = reflect::registry().components();
    for (const reflect::TypeInfo* t : all) {
        if (t->attributes.flag("Hidden") || t->id == reflect::typeId<scene::Transform>()) continue;
        const std::string_view cat = t->attributes.text("Category");
        if (std::find(categories.begin(), categories.end(), cat) == categories.end()) categories.push_back(cat);
    }
    ecs::World& world = ctx.scene->world();
    const reflect::TypeInfo* added = nullptr;
    for (usize i = 0; i < categories.size(); ++i) {
        if (std::ranges::none_of(all, [&](const reflect::TypeInfo* t) {
                return !t->attributes.flag("Hidden") && t->id != reflect::typeId<scene::Transform>() && t->attributes.text("Category") == categories[i] &&
                       matches(t->displayName);
            }))
            continue;
        ui::menuSeparator();
        ui::menuHeading(categories[i].empty() ? "Other" : categories[i]);
        for (const reflect::TypeInfo* t : all) {
            if (t->attributes.flag("Hidden") || t->id == reflect::typeId<scene::Transform>() ||
                t->attributes.text("Category") != categories[i] || !matches(t->displayName))
                continue;
            const std::string label(t->displayName);
            if (ui::menuItem(label.c_str(), nullptr, false, !t->component->has(world, id))) added = t;
            if (const std::string_view help = t->attributes.text("Tooltip"); !help.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ui::helpTooltip(help);
            ui::debugRect("add." + label);
        }
    }
    if (added) {
        std::vector<scene::EntityId> targets = ctx.selectedEntities();
        if (targets.empty()) targets.push_back(id);
        for (const scene::EntityId o : targets) {
            if (added->component->has(world, o)) continue;
            void* c = added->component->add(world, o);
            if (added->id == reflect::typeId<scene::Tilemap>()) { // start with one layer to paint into
                auto& tm = *static_cast<scene::Tilemap*>(c);
                tm.layers.push_back({});
                tm.layers.back().name = "Ground";
                tm.layers.back().collision = true;
            }
            if (added->id == reflect::typeId<scene::CameraFollow2D>()) { // D-218: a 2D camera, and the player if there's one
                if (!ctx.scene->has<scene::CameraComponent>(o)) ctx.scene->set<scene::CameraComponent>(o);
                ctx.scene->get<scene::CameraComponent>(o)->mode = scene::CameraComponent::Mode::Orthographic2D;
                for (const scene::EntityId e : ctx.scene->all())
                    if (e != o && ctx.scene->info(e).tag == "Player") {
                        ctx.scene->get<scene::CameraFollow2D>(o)->target = e;
                        break;
                    }
            }
            if (added->id == reflect::typeId<scene::CharacterController2D>()) { // D-215: what it can't move without
                if (!ctx.scene->has<scene::RigidBody2D>(o)) ctx.scene->set<scene::RigidBody2D>(o);
                ctx.scene->get<scene::RigidBody2D>(o)->type = physics::BodyType::Kinematic;
                if (!ctx.scene->has<scene::Collider2D>(o)) {
                    scene::Collider2D body; // a capsule around the sprite
                    body.shape = scene::ColliderShape2D::Capsule;
                    if (const scene::SpriteRenderer* sr = ctx.scene->get<scene::SpriteRenderer>(o); sr && ctx.textures)
                        if (const render::CachedTexture* t = ctx.textures->get(sr->texture); t && !t->failed) {
                            const scene::SpriteRect r = scene::spriteRect(*sr, *t);
                            body.size = r.size;
                            body.offset = r.offset;
                        }
                    ctx.scene->set(o, body);
                }
            }
            if (added->id == reflect::typeId<scene::CharacterController3D>() && !ctx.scene->has<scene::Collider3D>(o)) // what it can't move without
                ctx.scene->set<scene::Collider3D>(o, {.shape = scene::ColliderShape3D::Capsule, .radius = 0.35f, .height = 1.8f, .offset = {0.0f, 0.9f, 0.0f}});
            if (added->id == reflect::typeId<scene::Collider2D>()) { // D-213: the shape set up for the sprite, if any
                if (ctx.scene->has<scene::Shape2D>(o)) { // D-379
                    static_cast<scene::Collider2D*>(c)->shape = scene::ColliderShape2D::Outline;
                } else if (std::vector<math::vec2> shape = spriteShapeOf(ctx, o); !shape.empty()) {
                    auto& collider = *static_cast<scene::Collider2D*>(c);
                    collider.shape = scene::ColliderShape2D::Polygon;
                    collider.points = std::move(shape);
                }
            }
            if (added->id == reflect::typeId<scene::ShadowCaster2D>()) { // D-141
                // The collider's shape when there is one; else its own box, the size of the sprite's frame.
                auto& caster = *static_cast<scene::ShadowCaster2D*>(c);
                caster.useCollider = ctx.scene->has<scene::Collider2D>(o);
                if (const scene::SpriteRenderer* sr = ctx.scene->get<scene::SpriteRenderer>(o); sr && ctx.textures)
                    if (const render::CachedTexture* t = ctx.textures->get(sr->texture); t && !t->failed) {
                        const scene::SpriteRect r = scene::spriteRect(*sr, *t);
                        caster.size = r.size;
                        caster.offset = r.offset;
                    }
                const math::vec2 h = caster.size * 0.5f; // a polygon starts as the same rectangle (5.5)
                caster.points = {{-h.x, -h.y}, {h.x, -h.y}, {h.x, h.y}, {-h.x, h.y}};
            }
            if (added->id == reflect::typeId<scene::Water2D>()) { // D-143: on a water sprite, its frame
                auto& water = *static_cast<scene::Water2D*>(c);
                if (const scene::SpriteRenderer* sr = ctx.scene->get<scene::SpriteRenderer>(o); sr && ctx.textures)
                    if (const render::CachedTexture* t = ctx.textures->get(sr->texture); t && !t->failed) {
                        const scene::SpriteRect r = scene::spriteRect(*sr, *t);
                        water.size = r.size;
                        water.offset = r.offset;
                        water.sortingLayer = sr->sortingLayer;
                        water.order = sr->order; // over the sprite itself
                    }
            }
        }
        m_expanded[added->id] = true;
        ctx.commands->markEdit();
    }
    addScriptMenu(ctx, id);
    ui::endPopup();
}

void InspectorPanel::drawMeshRenderer(EditorContext& ctx, scene::EntityId id, scene::MeshRenderer& mr, const std::vector<scene::MeshRenderer*>& others) {
    // A row's change goes to the other selected objects. Its values may differ (D-391), so also when it's what this one had.
    const auto differ = [&](auto scene::MeshRenderer::*... field) { return std::ranges::any_of(others, [&](const scene::MeshRenderer* o) { return ((o->*field != mr.*field) || ...); }); };
    const auto give = [&](auto scene::MeshRenderer::*... field) {
        for (scene::MeshRenderer* o : others) ((o->*field = mr.*field), ...);
        ctx.commands->markEdit();
    };
    using MR = scene::MeshRenderer;
    const bool isModel = !mr.model.empty() || m_modelPicked;
    using render::MeshId;
    static constexpr MeshId kMeshes[] = {MeshId::Cube, MeshId::Sphere, MeshId::Plane, MeshId::Capsule, MeshId::Cylinder, MeshId::Cone, MeshId::Rock};
    constexpr int kModel = static_cast<int>(std::size(kMeshes));
    const auto at = std::ranges::find(kMeshes, mr.mesh);
    int mesh = isModel ? kModel : at == std::end(kMeshes) ? 0 : static_cast<int>(at - std::begin(kMeshes));
    const auto picked = [](bool mixed, auto&& row) { // whether the row was given a value
        const ui::Mixed look(mixed);
        const bool changed = row();
        return look.chosen() || changed;
    };
    if (picked(differ(&MR::mesh, &MR::model), [&] { return choiceRow("Mesh", mesh, {"Cube", "Sphere", "Plane", "Capsule", "Cylinder", "Cone", "Rock", "Model"}); })) {
        m_modelPicked = mesh == kModel;
        if (mesh < kModel) {
            mr.model.clear();
            mr.part.clear();
            mr.mesh = kMeshes[mesh];
        } else {
            mr.material.baseColor = {1.0f, 1.0f, 1.0f}; // models: base color is a tint
        }
        if (mesh < kModel || !mr.model.empty()) give(&MR::mesh, &MR::model, &MR::part);
        ctx.commands->markEdit();
    }
    if (isModel) {
        if (const std::string was = mr.model; picked(differ(&MR::model), [&] { return assetField(ctx, "Model", mr.model, assets::AssetType::Model); })) {
            if (mr.model != was) mr.part.clear();
            give(&MR::model, &MR::part);
        }
        if (!mr.model.empty() && picked(differ(&MR::part), [&] { return modelPartField(ctx, mr.model, mr.part); })) give(&MR::part);
        const render::CachedModel* cm = ctx.models && !mr.model.empty() ? ctx.models->get(mr.model, mr.part) : nullptr;
        if (!cm && !mr.part.empty()) ui::text("The model has no such part.", fonts().regular, metrics().fontCaption, colors().statusError.u32());
        if (cm) {
            const std::string info = cm->failed ? std::string("Failed to load (see Console)")
                                                : std::to_string(cm->parts.size()) + " materials · " +
                                                      std::to_string(cm->triangles) + " triangles";
            readonlyRow("Imported", icons::kBox, info.c_str());
            ownShapeButton(ctx, id);
        }
    }
    if (const reflect::TypeInfo* t = reflect::registry().get<scene::MeshRenderer>())
        if (const reflect::FieldInfo* f = t->field("castShadows"); f && drawField(ctx, *f, *f->type, f->get(&mr), "Cast Shadows")) give(&MR::castShadows);
    // A material file takes the place of the settings below, so they aren't shown with one.
    if (picked(differ(&MR::materialAsset), [&] {
            return assetField(ctx, "Material", mr.materialAsset, assets::AssetType::Material,
                              "A material file, shared by every object that names it, or one of the engine's styles, on top of the settings here or the model's own", render::ShaderUse::Mesh);
        }))
        give(&MR::materialAsset);
    const ThemeMetrics& m = metrics();
    const float wide = ImGui::GetContentRegionAvail().x;
    const bool style = render::findStyle(mr.materialAsset) != nullptr; // over the settings below
    ownSettingsButton(ctx, id);
    if (!mr.materialAsset.empty() && !style) {
        const bool there = ctx.materials && ctx.materials->get(mr.materialAsset);
        if (!there) ui::text("It isn't in the project.", fonts().regular, m.fontCaption, colors().statusError.u32());
        if (ui::secondaryButton("##editMaterial", icons::kPaintBucket, "Edit Material", {wide, m.inputHeight}, !there)) ctx.selectedAsset = mr.materialAsset;
        ui::debugRect("edit-material");
        return;
    }
    if (isModel) {
        const bool tints = std::ranges::any_of(others, [&](const MR* o) { return o->material.baseColor != mr.material.baseColor; });
        if (picked(tints, [&] { return colorRow("Tint", mr.material.baseColor); }))
            for (MR* o : others) o->material.baseColor = mr.material.baseColor;
    } else if (const reflect::TypeInfo* mat = reflect::registry().get<render::Material>()) {
        std::vector<const void*> materials;
        for (const MR* o : others) materials.push_back(&o->material);
        const Others look(*mat, &mr.material, std::move(materials));
        drawFields(ctx, *mat, &mr.material, nullptr, [&](const reflect::FieldInfo& f) {
            for (MR* o : others) reflect::copyValue(*f.type, f.get(&o->material), f.get(&mr.material));
        });
    }
    if (ui::secondaryButton("##newMaterial", icons::kPlus, "New Material File", {wide, m.inputHeight}, !ctx.assetOps.newMaterial || ctx.playing)) {
        // It starts with what the object looks like now.
        render::MaterialAsset made;
        made.baseColor = mr.material.baseColor;
        if (!isModel) {
            made.metallic = mr.material.metallic;
            made.roughness = mr.material.roughness;
        }
        if (style) made.shader = mr.materialAsset;
        if (const std::string path = ctx.assetOps.newMaterial(ctx.currentAssetFolder, made); !path.empty()) {
            mr.materialAsset = path;
            give(&MR::materialAsset);
        }
    }
    ui::debugRect("new-material");
}

void InspectorPanel::drawTilemap(EditorContext& ctx, scene::Tilemap& tm) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const auto tilesetField = [&ctx](std::string& path, i32& columns, i32& rows, std::string_view tooltip) {
        if (!assetField(ctx, "Tileset", path, assets::AssetType::Texture, tooltip) || !ctx.textures) return;
        // 16 px tiles (the sample art); per-tileset tile size arrives with tileset assets.
        if (const render::CachedTexture* t = ctx.textures->get(path); t && !t->failed) {
            columns = std::max<i32>(1, static_cast<i32>(t->width / 16));
            rows = std::max<i32>(1, static_cast<i32>(t->height / 16));
        }
    };
    tilesetField(tm.tileset, tm.columns, tm.rows, {});
    assetField(ctx, "Normal Map", tm.normalMap, assets::AssetType::Texture, "2D lighting: which way each pixel of the tileset faces, laid out as it is. Its import settings say it holds a normal map");
    const std::string grid = std::to_string(tm.columns) + " × " + std::to_string(tm.rows) + " tiles";
    readonlyRow("Tiles", icons::kGrid2x2, grid.c_str());
    const render::CachedTexture* sheet = ctx.textures && !tm.tileset.empty() ? ctx.textures->get(tm.tileset) : nullptr;
    if (sheet && sheet->failed) sheet = nullptr;
    const auto tilePixels = [&] { // of the map's own tileset
        return math::vec2{static_cast<float>(sheet->width) / static_cast<float>(std::max(1, tm.columns)), static_cast<float>(sheet->height) / static_cast<float>(std::max(1, tm.rows))};
    };
    // Tiles keep the shape they have in the picture, as wide as a cell; a square cell is filled.
    const auto fitTiles = [&] {
        for (scene::TileLayer& layer : tm.layers) {
            math::vec2 pixels{static_cast<float>(layer.tileWidth), static_cast<float>(layer.tileHeight)};
            if (layer.tileset.empty()) {
                if (!sheet) continue;
                pixels = tilePixels();
            } else if (pixels.x <= 0.0f || pixels.y <= 0.0f) {
                const render::CachedTexture* own = ctx.textures ? ctx.textures->get(layer.tileset) : nullptr;
                if (!own || own->failed) continue;
                pixels = {static_cast<float>(own->width) / static_cast<float>(std::max(1, layer.columns)), static_cast<float>(own->height) / static_cast<float>(std::max(1, layer.rows))};
            }
            layer.tileSize = tm.grid == scene::TileGridShape::Square ? math::vec2{1.0f, 1.0f} : math::vec2{1.0f, pixels.y / std::max(1.0f, pixels.x)};
        }
    };
    if (sheet) {
        math::vec2 pixels = tilePixels();
        if (vectorRow("Tile Pixels", &pixels.x, 2, 0.2f, "%.0f", "The size of a tile in the tileset's picture")) {
            tm.columns = std::max(1, static_cast<i32>(static_cast<float>(sheet->width) / std::max(1.0f, std::round(pixels.x))));
            tm.rows = std::max(1, static_cast<i32>(static_cast<float>(sheet->height) / std::max(1.0f, std::round(pixels.y))));
            if (tm.grid != scene::TileGridShape::Square) fitTiles();
        }
    }
    int shape = static_cast<int>(tm.grid);
    if (choiceRow("Grid", shape, {"Square", "Isometric", "Hexagonal", "Hexagonal Flat"}, "The shape of a cell. Hexagonal has a point on top, Hexagonal Flat a side")) {
        tm.grid = static_cast<scene::TileGridShape>(shape);
        fitTiles();
        ctx.commands->markEdit();
    }
    if (tm.grid != scene::TileGridShape::Square)
        floatRow("Cell Height", tm.cellHeight, 0.01f, 0.0f, 2.0f, "%.3f", "Of a cell that's 1 wide. 0 is the usual: 0.5 for isometric, a regular hexagon's");

    // Layers (top first), like the Hierarchy: click to paint into it, eye to hide.
    ImGui::Dummy({0, 4.0f});
    propertyLabel("Layers");
    ImGui::NewLine();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 2.0f});
    for (i32 i = static_cast<i32>(tm.layers.size()) - 1; i >= 0; --i) {
        scene::TileLayer& layer = tm.layers[static_cast<usize>(i)];
        ImGui::PushID(i);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        const float rh = m.rowHeight;
        if (ImGui::InvisibleButton("##layer", {w - 30.0f, rh})) tm.activeLayer = i;
        const bool hovered = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const bool active = tm.activeLayer == i;
        ui::rowBackground(dl, p, {p.x + w, p.y + rh}, active, hovered);
        const float cy = p.y + rh * 0.5f;
        ui::drawIcon(dl, icons::kLayers2, {p.x + 14.0f, cy}, m.iconSize, c.iconDefault.u32());
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, layer.name);
        ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 30.0f, IM_ROUND(cy - ts.y * 0.5f)},
                     active ? c.textOnSelected.u32() : c.textPrimary.u32(), layer.name);
        const std::string info = "z " + std::to_string(layer.order) + "  ·  " + std::to_string(layer.size()) + " tiles";
        const ImVec2 is = ui::textSize(fonts().regular, m.fontCaption, info);
        ui::drawText(dl, fonts().regular, m.fontCaption, {p.x + w - is.x - 38.0f, IM_ROUND(cy - is.y * 0.5f)},
                     c.textFaint.u32(), info);
        ImGui::SetCursorScreenPos({p.x + w - 28.0f, p.y + (rh - 26.0f) * 0.5f});
        if (ui::iconButton("##vis", layer.visible ? icons::kEye : icons::kEyeOff, 26.0f,
                           layer.visible ? "Hide layer" : "Show layer"))
            layer.visible = !layer.visible;
        ImGui::SetCursorScreenPos({p.x, p.y + rh + 2.0f});
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    ImGui::Dummy({0, 4.0f});
    if (ui::secondaryButton("##addlayer", icons::kPlus, "Layer", {0.0f, m.inputHeight})) {
        scene::TileLayer layer;
        layer.name = "Layer " + std::to_string(tm.layers.size() + 1);
        layer.order = tm.layers.empty() ? 0 : tm.layers.back().order + 5;
        tm.layers.push_back(std::move(layer));
        tm.activeLayer = static_cast<i32>(tm.layers.size()) - 1;
    }
    ImGui::SameLine(0.0f, 8.0f);
    const bool canRemove = tm.layers.size() > 1 && tm.active();
    if (ui::secondaryButton("##removelayer", icons::kTrash, "Remove", {0.0f, m.inputHeight}, !canRemove) &&
        canRemove) {
        tm.layers.erase(tm.layers.begin() + tm.activeLayer);
        tm.activeLayer = std::min(tm.activeLayer, static_cast<i32>(tm.layers.size()) - 1);
    }
    // Active layer settings.
    if (scene::TileLayer* layer = tm.active()) {
        ImGui::Dummy({0, 6.0f});
        ImGui::PushID("activeLayer");
        propertyLabel("Layer Name");
        char name[64];
        std::snprintf(name, sizeof(name), "%s", layer->name.c_str());
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        {
            FieldStyle fs;
            if (ImGui::InputText("##name", name, sizeof(name))) layer->name = name;
        }
        tilesetField(layer->tileset, layer->columns, layer->rows, "This layer's own; empty is the tilemap's");
        if (!layer->tileset.empty()) assetField(ctx, "Normal Map", layer->normalMap, assets::AssetType::Texture, "2D lighting: which way each pixel of this layer's tileset faces");
        propertyLabel("Sorting Layer", "Project Settings lists the layers, from back to front");
        if (sortingLayerCombo(ctx, layer->sortingLayer)) ctx.commands->markEdit();
        float order = static_cast<float>(layer->order);
        if (floatRow("Order", order, 0.1f, -1000.0f, 1000.0f, "%.0f"))
            layer->order = static_cast<i32>(std::lround(order));
        propertyLabel("Collision");
        if (ui::checkboxField("##collision", layer->collision)) ctx.commands->markEdit();
        propertyLabel("Casts Shadows", "Blocks the light of Light 2Ds with Shadows on");
        if (ui::checkboxField("##castsShadows", layer->castsShadows)) ctx.commands->markEdit();
        floatRow("Opacity", layer->opacity, 0.01f, 0.0f, 1.0f, "%.2f");
        // How this layer's own picture is cut (D-376); Columns and Rows alone do for one without gaps.
        if (!layer->tileset.empty()) {
            const auto pixels = [](const char* label, i32& value, const char* tooltip) {
                float v = static_cast<float>(value);
                if (floatRow(label, v, 0.1f, 0.0f, 4096.0f, "%.0f", tooltip)) value = static_cast<i32>(std::lround(v));
            };
            pixels("Tile Width", layer->tileWidth, "In the picture's pixels; 0 divides it evenly");
            pixels("Tile Height", layer->tileHeight, "In the picture's pixels; 0 divides it evenly");
            pixels("Margin", layer->margin, "Pixels around all the tiles");
            pixels("Spacing", layer->spacing, "Pixels between two tiles");
        }
        if (vectorRow("Tile Size", &layer->tileSize.x, 2, 0.1f, "%.2f",
                      "In cells, from the cell's bottom left: 1 x 2 for tiles that are twice as tall"))
            layer->tileSize = {std::max(layer->tileSize.x, 0.01f), std::max(layer->tileSize.y, 0.01f)};
        vectorRow("Tile Offset", &layer->tileOffset.x, 2, 0.05f, "%.2f", "Moves the pictures, not the cells: for blocks whose top is the cell");
        ImGui::PopID();
    }
}

void InspectorPanel::drawParticleExtras(EditorContext& ctx, scene::EntityId id, scene::ParticleEmitter2D& e) {
    const ThemeMetrics& m = metrics();
    const ThemeColors& tc = colors();
    // Preview controls (E5, E6): Restart replays a burst or a one-shot; Pause holds the edit-mode preview.
    propertyLabel("Preview");
    if (ui::secondaryButton("##restart", icons::kRefreshCw, "Restart", {0.0f, m.inputHeight}))
        ctx.scene->restartParticles(id);
    if (!ctx.playing) {
        ImGui::SameLine(0.0f, m.unit * 1.5f);
        if (ui::secondaryButton("##pause", ctx.particlesPaused ? icons::kPlay : icons::kPause,
                                ctx.particlesPaused ? "Play" : "Pause", {0.0f, m.inputHeight}))
            ctx.particlesPaused = !ctx.particlesPaused;
    }
    ImGui::SameLine(0.0f, m.unit * 3.0f);
    ImGui::AlignTextToFramePadding();
    ui::text(std::format("{} / {}", e.state.particles.size(), e.maxParticles), fonts().regular, m.fontUi,
             tc.textMuted.u32());
    // Max Particles too low for the rate and lifetime (E7).
    const int need = particlesNeeded(e);
    if (e.enabled && need > e.maxParticles) {
        ImGui::Dummy({0.0f, 2.0f});
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
        ImGui::PushStyleColor(ImGuiCol_Text, tc.textMuted.u32());
        ImGui::PushFont(fonts().regular, m.fontUi);
        ImGui::TextWrapped("%s", std::format("Max Particles is {}: this rate and lifetime need about {}, so the "
                                             "effect is thinner than set.", e.maxParticles, need).c_str());
        ImGui::PopFont();
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }
}

void InspectorPanel::drawNavigationExtras(EditorContext& ctx, scene::EntityId id, const scene::NavigationMesh& nav) {
    if (ctx.playing) return;
    const ThemeMetrics& m = metrics();
    propertyLabel("");
    if (ui::secondaryButton("##build-nav", icons::kRefreshCw, nav.file.empty() ? "Build" : "Build Again", {0.0f, m.inputHeight})) {
        m_navigationError = buildNavigation(ctx, id);
        m_navigationFor = id;
        if (!m_navigationError.empty()) log::warn("Navigation Mesh of '{}': {}", ctx.scene->name(id), m_navigationError);
    }
    ui::debugRect("navigation.build");
    if (m_navigationFor == id && !m_navigationError.empty()) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
        ImGui::PushStyleColor(ImGuiCol_Text, colors().textMuted.u32());
        ImGui::PushFont(fonts().regular, m.fontUi);
        ImGui::TextWrapped("%s", std::format("Not built: {}.", m_navigationError).c_str());
        ImGui::PopFont();
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }
}

// A Scatter's brush (D-296): Paint makes dragging in the Scene view paint where it places things (Alt erases); how many
// cells are painted; and Clear, which makes it place them all over its box again.
void InspectorPanel::drawScatterExtras(EditorContext& ctx, scene::EntityId id, scene::Scatter& sc) {
    if (ctx.playing) return;
    const ThemeMetrics& m = metrics();
    const bool mine = ctx.scatterPaint && ctx.selected == id;
    propertyLabel("Brush");
    if (ui::secondaryButton("##scatter-paint", icons::kPaintbrush, mine ? "Stop Painting" : "Paint", {0.0f, m.inputHeight})) ctx.scatterPaint = !mine;
    ImGui::SameLine();
    const bool none = std::ranges::none_of(sc.painted, [](u8 c) { return c != 0; });
    if (ui::secondaryButton("##scatter-clear", icons::kTrash, "Clear", {0.0f, m.inputHeight}, none && !sc.paintedOnly)) {
        sc.painted.clear();
        sc.paintedOnly = false;
        ctx.commands->markEdit("Clear Scatter Paint");
    }
    ui::debugRect("scatter.brush");
    if (mine) {
        propertyLabel("Brush Size");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##scatter-brush", &ctx.scatterBrush, 0.25f, 20.0f, "%.2f");
    }
    const auto painted = std::ranges::count_if(sc.painted, [](u8 c) { return c != 0; });
    const auto [nx, nz] = scene::scatterCells(sc);
    usize placed = 0;
    for (const scene::EntityId c : ctx.scene->children(id))
        if (ctx.scene->has<scene::Generated>(c)) ++placed;
    readonlyRow("Placed", icons::kBox,
                std::format("{} objects · {} of {} cells painted{}", placed, painted, nx * nz, sc.paintedOnly ? "" : " (not used)").c_str());
}

// The world's cells as a map (D-288): a filled square for each cell scene in its folder, an empty one around them. A
// click opens a cell's scene to edit, or makes a new one, empty.
void InspectorPanel::drawWorldStreamerExtras(EditorContext& ctx, const scene::WorldStreamer& w) {
    if (ctx.playing || !ctx.assets) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const std::string prefix = w.folder + "/cell_";
    std::set<std::pair<i32, i32>> cells;
    for (const assets::AssetInfo* a : ctx.assets->all()) {
        i32 x = 0, z = 0;
        if (a->path.starts_with(prefix) && a->path.ends_with(".scene") && std::sscanf(a->path.c_str() + prefix.size(), "%d_%d", &x, &z) == 2)
            cells.insert({x, z});
    }
    i32 x0 = 0, x1 = 0, z0 = 0, z1 = 0;
    for (const auto& [x, z] : cells) x0 = std::min(x0, x), x1 = std::max(x1, x), z0 = std::min(z0, z), z1 = std::max(z1, z);
    --x0, ++x1, --z0, ++z1; // a ring of new ones around
    x1 = std::min(x1, x0 + 31), z1 = std::min(z1, z0 + 31);
    propertyLabel("Cells");
    const float gap = 2.0f; // the squares fit the room there is, 16 points at most
    const float size = std::clamp((ImGui::GetContentRegionAvail().x - 4.0f) / static_cast<float>(x1 - x0 + 1) - gap, 6.0f, 16.0f);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (i32 z = z1; z >= z0; --z) // north up
        for (i32 x = x0; x <= x1; ++x) {
            const ImVec2 p{at.x + static_cast<float>(x - x0) * (size + gap), at.y + static_cast<float>(z1 - z) * (size + gap)};
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(x * 4096 + z);
            const bool pressed = ImGui::InvisibleButton("##cell", {size, size});
            ImGui::PopID();
            const bool hovered = ImGui::IsItemHovered(), here = cells.contains({x, z});
            dl->AddRectFilled(p, {p.x + size, p.y + size}, here ? (hovered ? c.accentText.u32() : c.accent.u32()) : (hovered ? c.bgHover.u32() : c.bgRaised.u32()), m.radiusSmall);
            dl->AddRect(p, {p.x + size, p.y + size}, c.borderControl.u32(), m.radiusSmall);
            const std::string path = std::format("{}{}_{}.scene", prefix, x, z);
            ui::debugRect(std::format("world-cell.{}_{}", x, z));
            if (hovered) ImGui::SetTooltip("%s", (here ? std::format("Cell {}, {}: click to edit it", x, z) : std::format("Cell {}, {}: click to make it", x, z)).c_str());
            if (!pressed) continue;
            if (here) {
                if (ctx.openSceneAsset) ctx.openSceneAsset(path);
            } else if (ctx.assetOps.writeText) {
                const std::string error = ctx.assetOps.writeText(path, scene::writeScene(scene::Scene(std::format("Cell {}, {}", x, z)), ctx.assets),
                                                                 std::format("New Cell {}, {}", x, z));
                if (!error.empty()) log::error("{}", error);
            }
        }
    ImGui::SetCursorScreenPos({at.x, at.y + static_cast<float>(z1 - z0 + 1) * (size + gap)});
    ImGui::Dummy({0.0f, 2.0f});
    propertyLabel("");
    ui::text(std::format("{} cells of {} x {} units in {}", cells.size(), w.cellSize, w.cellSize, w.folder), fonts().regular, m.fontUi, c.textMuted.u32());
}

void InspectorPanel::drawAudioSourceExtras(EditorContext& ctx, scene::AudioSource& src) {
    // Preview in the editor (Play mode drives the real voice).
    if (!ctx.audio || ctx.playing) return;
    const ThemeMetrics& m = metrics();
    propertyLabel("");
    const bool previewing = ctx.audio->isPlaying(m_preview);
    if (ui::secondaryButton("##preview", previewing ? icons::kSquare : icons::kPlay, previewing ? "Stop" : "Preview",
                            {0.0f, m.inputHeight}, src.clip.empty())) {
        ctx.audio->stop(m_preview);
        m_preview = previewing ? audio::Voice{} : ctx.audio->play(src.clip, {.volume = src.volume, .pitch = src.pitch, .pan = src.space == scene::SoundSpace::Everywhere ? src.pan : 0.0f});
    }
}

} // namespace ayana::editor
