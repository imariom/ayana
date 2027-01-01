#include "EditorCommands.h"

#include "BuiltinAssets.h"

#include <ayana/render/Styles.h>

#include <ayana/scene/Ui.h>
#include <ayana/reflect/Registry.h>
#include <ayana/scene/SceneFile.h>

#include "EditorContext.h"
#include "UiKinds.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <filesystem>
#include <cstring>
#include <format>

namespace ayana::editor {

using scene::EntityId;
using scene::kNoEntity;

namespace fs = std::filesystem;

namespace {

std::optional<std::string> readText(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(f), {});
}

fs::path withMeta(const fs::path& p) { return fs::path(p) += assets::kMetaExtension; }

// Moves `from` to `to` (creating the parent folder) with its .meta sidecar when there is one.
bool moveWithMeta(const fs::path& from, const fs::path& to, std::string& error) {
    std::error_code ec;
    if (!fs::exists(from, ec)) {
        error = std::format("{} is missing", from.string());
        return false;
    }
    if (fs::exists(to, ec)) {
        error = std::format("{} already exists", to.string());
        return false;
    }
    fs::create_directories(to.parent_path(), ec);
    fs::rename(from, to, ec);
    if (ec) {
        error = std::format("{}: {}", from.string(), ec.message());
        return false;
    }
    if (fs::exists(withMeta(from), ec) && !fs::exists(withMeta(to), ec)) fs::rename(withMeta(from), withMeta(to), ec);
    return true;
}

} // namespace

namespace {

// First texture asset whose path contains `hint` (or any texture).
std::string findTexture(const EditorContext& ctx, const char* hint) {
    if (!ctx.assets) return {};
    std::string any;
    for (const assets::AssetInfo* a : ctx.assets->all()) {
        if (a->type != assets::AssetType::Texture) continue;
        if (a->path.find(hint) != std::string::npos) return a->path;
        if (any.empty()) any = a->path;
    }
    return any;
}

} // namespace

bool EditorCommands::playing() const { return m_ctx.playing; }

bool EditorCommands::hasSelection() const { return m_ctx.scene->exists(m_ctx.selected); }

void EditorCommands::select(EntityId id) { m_ctx.selectOnly(id); }

std::vector<Guid> EditorCommands::selectionGuids() const {
    std::vector<Guid> out;
    for (const EntityId e : m_ctx.selectedEntities())
        if (e != m_ctx.selected) out.push_back(m_ctx.scene->guid(e));
    if (m_ctx.scene->exists(m_ctx.selected)) out.push_back(m_ctx.scene->guid(m_ctx.selected)); // the primary last
    return out;
}

void EditorCommands::restoreSelection(const std::vector<Guid>& guids) {
    std::vector<EntityId> list;
    for (const Guid& g : guids)
        if (const EntityId e = m_ctx.scene->find(g); e != kNoEntity) list.push_back(e);
    m_ctx.setSelection(list, list.empty() ? kNoEntity : list.back());
}

math::vec3 EditorCommands::spawnPoint() const {
    if (m_ctx.is2D()) return {m_ctx.camera2D->position.x, m_ctx.camera2D->position.y, 0.0f};
    const render::Camera& cam = *m_ctx.camera;
    math::vec3 p = cam.position + cam.forward() * 5.0f;
    // Snap to the 0.5 grid like the Scene view's snap chip.
    for (int i = 0; i < 3; ++i) p[i] = std::round(p[i] * 2.0f) * 0.5f;
    return p;
}

// A scrollbar for `view` (3.22): a thin track on its right (vertical) or bottom edge, with a handle.
EntityId EditorCommands::addScrollbar(scene::Scene& s, EntityId view, scene::UiScrollbarDirection dir) {
    const bool vertical = dir == scene::UiScrollbarDirection::Vertical;
    const EntityId bar = s.create(s.uniqueName(vertical ? "Scrollbar" : "Horizontal Scrollbar", view), view);
    scene::UiRect r;
    r.anchorMin = vertical ? math::vec2{1, 0} : math::vec2{0, 1};
    r.anchorMax = {1, 1};
    r.pivot = vertical ? math::vec2{1, 0.5f} : math::vec2{0.5f, 1};
    r.position = vertical ? math::vec2{-4, 0} : math::vec2{0, -4};
    r.size = vertical ? math::vec2{10, -8} : math::vec2{-8, 10};
    s.set(bar, r);
    scene::UiImage track;
    track.color = {0.05f, 0.05f, 0.08f, 0.6f};
    s.set(bar, track);
    s.set<scene::UiButton>(bar);
    const EntityId handle = s.create("Handle", bar);
    scene::UiRect hr;
    hr.anchorMin = {0, 0};
    hr.anchorMax = {1, 1};
    hr.size = {0, 0};
    s.set(handle, hr);
    scene::UiImage h;
    h.color = {0.62f, 0.62f, 0.72f, 0.9f};
    s.set(handle, h);
    scene::UiScrollbar sb;
    sb.scrollView = view;
    sb.direction = dir;
    sb.handle = handle;
    s.set(bar, sb);
    return bar;
}

EntityId EditorCommands::createEffect(ParticlePreset preset, EntityId parent) {
    const EntityId id = create(m_ctx.is2D() ? Create::ParticleEmitter : Create::ParticleEmitter3D, parent); // the view's kind (D-287)
    scene::Scene& s = *m_ctx.scene;
    if (scene::ParticleEmitter2D* e = s.get<scene::ParticleEmitter2D>(id)) applyParticlePreset(*e, preset);
    if (scene::ParticleEmitter3D* e = s.get<scene::ParticleEmitter3D>(id)) applyParticlePreset(*e, preset);
    s.info(id).name = s.uniqueName(particlePresetName(preset), s.parent(id));
    markEdit(std::string("Create ") + particlePresetName(preset));
    return id;
}

void EditorCommands::applyEffectPreset(EntityId id, ParticlePreset preset) {
    scene::Scene& s = *m_ctx.scene;
    scene::ParticleEmitter2D* e = s.exists(id) ? s.get<scene::ParticleEmitter2D>(id) : nullptr;
    scene::ParticleEmitter3D* e3 = s.exists(id) ? s.get<scene::ParticleEmitter3D>(id) : nullptr;
    if (!e && !e3) return;
    beginCommand(std::string("Start From ") + particlePresetName(preset));
    if (e) applyParticlePreset(*e, preset);
    if (e3) applyParticlePreset(*e3, preset);
}

static constexpr std::pair<EditorCommands::Create, render::MeshId> kMeshes[] = {
    {EditorCommands::Create::Plane, render::MeshId::Plane},       {EditorCommands::Create::Cube, render::MeshId::Cube},
    {EditorCommands::Create::Sphere, render::MeshId::Sphere},     {EditorCommands::Create::Capsule, render::MeshId::Capsule},
    {EditorCommands::Create::Cylinder, render::MeshId::Cylinder}, {EditorCommands::Create::Cone, render::MeshId::Cone},
    {EditorCommands::Create::Rock, render::MeshId::Rock},
};

EntityId EditorCommands::createBuiltin(std::string_view name, EntityId parent, std::optional<math::vec3> at) {
    const BuiltinAsset* b = findBuiltin(name);
    if (!b || b->kind != BuiltinAsset::Kind::Mesh) return kNoEntity;
    for (const auto& [what, mesh] : kMeshes)
        if (mesh == b->mesh) return create(what, parent, at);
    return kNoEntity;
}

bool EditorCommands::setMaterial(EntityId id, const std::string& materialPath) {
    scene::Scene& s = *m_ctx.scene;
    scene::MeshRenderer* mesh = s.exists(id) ? s.get<scene::MeshRenderer>(id) : nullptr;
    scene::SpriteRenderer* sprite = s.exists(id) ? s.get<scene::SpriteRenderer>(id) : nullptr;
    const render::Style* style = render::findStyle(materialPath);
    if (style && !style->mesh) mesh = nullptr;
    if (style && !style->sprite) sprite = nullptr;
    if (!mesh && !sprite) return false;
    beginCommand(std::format("Set Material of {}", s.name(id)));
    if (sprite) sprite->material = materialPath;
    if (mesh) mesh->materialAsset = materialPath;
    if (mesh && materialPath.empty()) mesh->material = {};
    select(id);
    return true;
}

EntityId EditorCommands::create(Create what, EntityId parent, std::optional<math::vec3> at) {
    if (what == Create::Terrain && !inStep() && !playing()) { // the object and its file: one step
        beginStep("Create Terrain");
        const EntityId made = create(what, parent, at.value_or(math::vec3{})); // in the middle of the world, unless a place was picked
        endStep();
        return made;
    }
    scene::Scene& s = *m_ctx.scene;
    const char* base = "GameObject";
    switch (what) {
    case Create::Empty: base = "GameObject"; break;
    case Create::Plane: base = "Plane"; break;
    case Create::Cube: base = "Cube"; break;
    case Create::Capsule: base = "Capsule"; break;
    case Create::Cylinder: base = "Cylinder"; break;
    case Create::Cone: base = "Cone"; break;
    case Create::Water: base = "Water"; break;
    case Create::Fluid: base = "Fluid"; break;
    case Create::Cloth: base = "Cloth"; break;
    case Create::Hair: base = "Hair"; break;
    case Create::Road: base = "Road"; break;
    case Create::Scatter: base = "Scatter"; break;
    case Create::NavigationMesh: base = "Navigation Mesh"; break;
    case Create::WorldStreamer: base = "World Streamer"; break;
    case Create::GlobalIllumination: base = "Global Illumination"; break;
    case Create::ReflectionProbe: base = "Reflection Probe"; break;
    case Create::Decal: base = "Decal"; break;
    case Create::PhysicsCube: base = "Physics Cube"; break;
    case Create::Character: base = "Character"; break;
    case Create::BreakableWall: base = "Breakable Wall"; break;
    case Create::Water2D: base = "Water 2D"; break;
    case Create::Haze2D: base = "Haze 2D"; break;
    case Create::PixelWorld: base = "Pixel World"; break;
    case Create::GlobalIllumination2D: base = "Global Illumination 2D"; break;
    case Create::Sphere: base = "Sphere"; break;
    case Create::Rock: base = "Rock"; break;
    case Create::Sprite: base = "Sprite"; break;
    case Create::Tilemap: base = "Tilemap"; break;
    case Create::Shape2D: base = "Shape"; break;
    case Create::Ground2D: base = "Ground"; break;
    case Create::DirectionalLight: base = "Directional Light"; break;
    case Create::PointLight: base = "Point Light"; break;
    case Create::SpotLight: base = "Spot Light"; break;
    case Create::Environment: base = "Sky and Fog"; break;
    case Create::Weather: base = "Weather"; break;
    case Create::PostProcessing: base = "Post Processing"; break;
    case Create::Camera: base = "Camera"; break;
    case Create::AudioSource: base = "Audio Source"; break;
    case Create::AudioZone: base = "Audio Zone"; break;
    case Create::Terrain: base = "Terrain"; break;
    case Create::Light2D: base = "Light 2D"; break;
    case Create::ParticleEmitter: base = "Particles"; break;
    case Create::ParticleEmitter3D: base = "Particles 3D"; break;
    case Create::UiCanvas: base = "Canvas"; break;
    case Create::UiPanel: base = "Panel"; break;
    case Create::UiImage: base = "Image"; break;
    case Create::UiText: base = "Text"; break;
    case Create::UiRow: base = "Row"; break;
    case Create::UiColumn: base = "Column"; break;
    case Create::UiGrid: base = "Grid"; break;
    case Create::UiButton: base = "Button"; break;
    case Create::UiToggle: base = "Toggle"; break;
    case Create::UiSlider: base = "Slider"; break;
    case Create::UiProgressBar: base = "Progress Bar"; break;
    case Create::UiScrollView: base = "Scroll View"; break;
    case Create::UiTextInput: base = "Text Input"; break;
    case Create::UiScrollbar: base = "Scrollbar"; break;
    case Create::UiKeyboard: base = "On-Screen Keyboard"; break;
    }
    beginCommand();
    // A UI element goes under the selected element or canvas, else the scene's first canvas, else a new one.
    const bool element = what == Create::UiPanel || what == Create::UiImage || what == Create::UiText ||
                         what == Create::UiRow || what == Create::UiColumn || what == Create::UiGrid ||
                         what == Create::UiButton || what == Create::UiToggle || what == Create::UiSlider ||
                         what == Create::UiProgressBar || what == Create::UiScrollView ||
                         what == Create::UiTextInput || what == Create::UiScrollbar || what == Create::UiKeyboard;
    if (element && !(s.exists(parent) && (s.has<scene::UiCanvas>(parent) || s.has<scene::UiRect>(parent)))) {
        parent = kNoEntity;
        for (const EntityId c : s.all())
            if (s.has<scene::UiCanvas>(c)) {
                parent = c;
                break;
            }
        if (parent == kNoEntity) {
            parent = s.create(s.uniqueName("Canvas", kNoEntity), kNoEntity);
            s.set<scene::UiCanvas>(parent);
        }
    }
    const EntityId id = s.create(s.uniqueName(base, parent), parent);
    const EntityId e = id;
    // Position given in world space: convert to the parent's space.
    const math::vec3 world = at ? *at : spawnPoint();
    const math::mat4 parentWorld = parent != kNoEntity ? s.worldMatrix(parent) : math::mat4::identity();
    s.transform(e).position = math::transformPoint(math::inverse(parentWorld), world);
    switch (what) {
    case Create::Empty: break;
    case Create::Plane:
    case Create::Cube:
    case Create::Sphere:
    case Create::Capsule:
    case Create::Cylinder:
    case Create::Cone:
    case Create::Rock: {
        scene::MeshRenderer mr;
        for (const auto& [kind, mesh] : kMeshes)
            if (kind == what) mr.mesh = mesh;
        s.set(e, mr);
        if (what == Create::Plane) s.transform(e).scale = {10.0f, 1.0f, 10.0f}; // a floor to stand things on
        break;
    }
    case Create::Water: s.set<scene::Water3D>(e); break;
    case Create::Fluid: s.set<scene::Fluid>(e); break;
    case Create::Cloth: s.set<scene::Cloth>(e); break;
    case Create::Hair: s.set<scene::Hair>(e); break;
    case Create::Road: s.set<scene::Road>(e); break;
    case Create::Scatter: s.set<scene::Scatter>(e); break;
    case Create::NavigationMesh: s.set<scene::NavigationMesh>(e); break;
    case Create::WorldStreamer: s.set<scene::WorldStreamer>(e); break;
    case Create::GlobalIllumination: s.set<scene::GlobalIllumination>(e); break;
    case Create::ReflectionProbe: s.set<scene::ReflectionProbe>(e); break;
    case Create::Decal: // onto the ground below it (D-360)
        s.set<scene::Decal>(e);
        for (EntityId up = parent; s.exists(up) && !s.get<scene::Decal>(e)->onCharacter; up = s.parent(up)) s.get<scene::Decal>(e)->onCharacter = s.has<scene::Animator3D>(up);
        if (!s.get<scene::Decal>(e)->onCharacter) s.transform(e).rotation = math::quat::fromAxisAngle({1, 0, 0}, -math::kPi * 0.5f); // on a character (D-460) from its front
        break;
    case Create::PhysicsCube:
        s.set<scene::MeshRenderer>(e);
        s.set<scene::Collider3D>(e);
        s.set<scene::RigidBody3D>(e);
        break;
    case Create::Character: { // ready to be moved by a script
        s.set<scene::MeshRenderer>(e, {.mesh = render::MeshId::Capsule});
        scene::Collider3D body;
        body.shape = scene::ColliderShape3D::Capsule;
        s.set(e, body);
        s.set<scene::CharacterController3D>(e);
        break;
    }
    case Create::BreakableWall: {
        s.set<scene::MeshRenderer>(e);
        s.set<scene::Collider3D>(e);
        s.set<scene::Breakable>(e);
        s.transform(e).scale = {3.0f, 2.0f, 0.3f};
        break;
    }
    case Create::Water2D: s.set<scene::Water2D>(e); break;
    case Create::Haze2D: s.set<scene::Haze2D>(e); break;
    case Create::PixelWorld: s.set<scene::PixelWorld>(e); break;
    case Create::GlobalIllumination2D: s.set<scene::GlobalIllumination2D>(e); break;
    case Create::Sprite: {
        scene::SpriteRenderer sr;
        sr.texture = findTexture(m_ctx, "player");
        s.set(e, sr);
        break;
    }
    case Create::Tilemap: {
        scene::Tilemap tm;
        tm.tileset = findTexture(m_ctx, "tileset");
        if (const render::CachedTexture* t = m_ctx.textures ? m_ctx.textures->get(tm.tileset) : nullptr) {
            tm.columns = std::max<i32>(1, static_cast<i32>(t->width / 16));
            tm.rows = std::max<i32>(1, static_cast<i32>(t->height / 16));
        }
        scene::TileLayer ground;
        ground.name = "Ground";
        ground.collision = true;
        tm.layers.push_back(std::move(ground));
        s.set(e, std::move(tm));
        break;
    }
    case Create::Shape2D: s.set<scene::Shape2D>(e, {.rounding = 0.25f}); break;
    case Create::Ground2D: { // a hill to stand on, shaped with the Edit Shape tool (D-379)
        using enum scene::PathJoint;
        scene::Shape2D ground;
        ground.kind = scene::ShapeKind::Path;
        ground.points = {{{-6.0f, -2.0f}}, {{6.0f, -2.0f}}, {{6.0f, 0.0f}}, {{2.5f, 0.9f}, Smooth}, {{-2.0f, 0.1f}, Smooth}, {{-6.0f, 0.4f}}};
        ground.color = {0.45f, 0.33f, 0.24f, 1.0f};
        ground.outline = 0.12f;
        ground.outlineColor = {0.36f, 0.62f, 0.28f, 1.0f};
        s.set(e, std::move(ground));
        s.set<scene::Collider2D>(e, {.shape = scene::ColliderShape2D::Outline});
        break;
    }
    case Create::DirectionalLight:
        s.set<scene::Light>(e);
        s.transform(e).rotation = math::quat::fromEuler({math::radians(-50.0f), math::radians(30.0f), 0.0f});
        break;
    case Create::PointLight:
    case Create::SpotLight: { // bright enough to see at once, the spot shining down
        const bool spot = what == Create::SpotLight;
        s.set<scene::Light>(e, {.kind = spot ? scene::Light::Kind::Spot : scene::Light::Kind::Point, .intensity = 12.0f, .range = spot ? 12.0f : 8.0f});
        if (spot) s.transform(e).rotation = math::quat::fromEuler({math::radians(-90.0f), 0.0f, 0.0f});
        break;
    }
    case Create::Environment: s.set<scene::Environment3D>(e, {.fogOnEffects = true}); break;
    case Create::Weather: s.set<scene::Weather>(e); break;
    case Create::PostProcessing: s.set<scene::PostProcessing3D>(e); break;
    case Create::Camera: s.set<scene::CameraComponent>(e); break;
    case Create::AudioSource: s.set<scene::AudioSource>(e); break;
    case Create::Terrain: { // with a ground of its own, and to stand on (D-367)
        scene::Terrain3D t;
        if (m_ctx.assetOps.newTerrain && !playing()) t.asset = m_ctx.assetOps.newTerrain("");
        s.set<scene::Terrain3D>(e, t);
        s.set<scene::Collider3D>(e, {.shape = scene::ColliderShape3D::Terrain});
        break;
    }
    case Create::AudioZone: { // flat in a 2D scene (D-366)
        const scene::EntityId camera = s.mainCamera();
        const scene::CameraComponent* cam = camera != scene::kNoEntity ? s.get<scene::CameraComponent>(camera) : nullptr;
        const bool flat = cam && cam->mode == scene::CameraComponent::Mode::Orthographic2D;
        s.set<scene::AudioZone>(e, {.shape = flat ? scene::AudioZoneShape::Rectangle2D : scene::AudioZoneShape::Box});
        break;
    }
    case Create::Light2D: s.set<scene::Light2D>(e); break; // warm, radius 4
    case Create::ParticleEmitter: {
        // Something visible at once: soft warm sparks drifting up, drawn above ordinary sprites.
        scene::ParticleEmitter2D emitter;
        emitter.rate = 14.0f;
        emitter.spawnArea = {0.4f, 0.1f};
        emitter.lifetime = {0.8f, 1.6f};
        emitter.speed = {0.6f, 1.4f};
        emitter.startColor = {1.0f, 0.85f, 0.45f, 1.0f};
        emitter.endColor = {1.0f, 0.35f, 0.1f, 0.0f};
        emitter.blend = render::SpriteBlend::Additive;
        emitter.order = 100;
        s.set(e, std::move(emitter));
        break;
    }
    case Create::ParticleEmitter3D: s.set<scene::ParticleEmitter3D>(e); break; // warm sparks rising (D-287)
    case Create::UiCanvas: s.set<scene::UiCanvas>(e); break;
    case Create::UiPanel: {
        scene::UiRect r;
        r.size = {480.0f, 320.0f};
        s.set(e, r);
        scene::UiImage panel;
        panel.color = {0.09f, 0.09f, 0.12f, 0.85f};
        s.set(e, panel);
        break;
    }
    case Create::UiImage: s.set<scene::UiRect>(e); s.set<scene::UiImage>(e); break;
    case Create::UiText: {
        scene::UiRect r;
        r.size = {400.0f, 60.0f};
        s.set(e, r);
        scene::UiText t;
        t.text = "New Text";
        s.set(e, t);
        break;
    }
    case Create::UiButton: {
        // A rounded-looking plate with a label (D-107).
        scene::UiRect r;
        r.size = {280.0f, 72.0f};
        s.set(e, r);
        scene::UiImage plate;
        plate.color = {0.32f, 0.30f, 0.62f, 1.0f};
        s.set(e, plate);
        s.set<scene::UiButton>(e);
        const EntityId label = s.create("Label", e);
        scene::UiRect fill;
        fill.anchorMin = {0.0f, 0.0f};
        fill.anchorMax = {1.0f, 1.0f};
        fill.size = {0.0f, 0.0f};
        s.set(label, fill);
        scene::UiText t;
        t.text = "Button";
        t.align = render::TextAlign::Center;
        t.verticalAlign = render::TextVAlign::Middle;
        s.set(label, t);
        break;
    }
    case Create::UiToggle: {
        // A checkbox with a label; the whole row takes presses (D-109).
        scene::UiRect r;
        r.size = {320.0f, 56.0f};
        s.set(e, r);
        scene::UiImage plate;
        plate.color = {1.0f, 1.0f, 1.0f, 0.0f}; // invisible: the row is just the place to press
        s.set(e, plate);
        s.set<scene::UiButton>(e);
        const EntityId box = s.create("Box", e);
        scene::UiRect br;
        br.anchorMin = br.anchorMax = br.pivot = {0.0f, 0.5f};
        br.size = {40.0f, 40.0f};
        br.position = {8.0f, 0.0f};
        s.set(box, br);
        scene::UiImage boxImage;
        boxImage.color = {0.16f, 0.16f, 0.22f, 1.0f};
        s.set(box, boxImage);
        const EntityId check = s.create("Checkmark", box);
        scene::UiRect cr;
        cr.anchorMin = {0.0f, 0.0f};
        cr.anchorMax = {1.0f, 1.0f};
        cr.size = {-16.0f, -16.0f};
        s.set(check, cr);
        scene::UiImage checkImage;
        checkImage.color = {0.55f, 0.52f, 0.98f, 1.0f};
        s.set(check, checkImage);
        const EntityId label = s.create("Label", e);
        scene::UiRect lr;
        lr.anchorMin = {0.0f, 0.0f};
        lr.anchorMax = {1.0f, 1.0f};
        lr.size = {-64.0f, 0.0f};
        lr.position = {32.0f, 0.0f};
        s.set(label, lr);
        scene::UiText t;
        t.text = "Toggle";
        t.verticalAlign = render::TextVAlign::Middle;
        s.set(label, t);
        scene::UiToggle toggle;
        toggle.checkmark = check;
        s.set(e, toggle);
        break;
    }
    case Create::UiSlider:
    case Create::UiProgressBar: {
        // A track, a fill and (a slider) a handle (D-109).
        const bool slider = what == Create::UiSlider;
        scene::UiRect r;
        r.size = {400.0f, slider ? 16.0f : 28.0f};
        s.set(e, r);
        scene::UiImage track;
        track.color = {0.16f, 0.16f, 0.22f, 1.0f};
        s.set(e, track);
        const EntityId fill = s.create("Fill", e);
        scene::UiRect fr;
        fr.anchorMin = {0.0f, 0.0f};
        fr.anchorMax = {1.0f, 1.0f};
        fr.size = {0.0f, 0.0f};
        s.set(fill, fr);
        scene::UiImage fillImage;
        fillImage.color = {0.55f, 0.52f, 0.98f, 1.0f};
        s.set(fill, fillImage);
        if (slider) {
            s.set<scene::UiButton>(e);
            const EntityId handle = s.create("Handle", e);
            scene::UiRect hr;
            hr.anchorMin = hr.anchorMax = hr.pivot = {0.0f, 0.5f};
            hr.size = {28.0f, 40.0f};
            s.set(handle, hr);
            scene::UiImage handleImage;
            handleImage.color = {0.94f, 0.94f, 0.98f, 1.0f};
            s.set(handle, handleImage);
            scene::UiSlider sl;
            sl.fill = fill;
            sl.handle = handle;
            s.set(e, sl);
        } else {
            scene::UiProgressBar bar;
            bar.fill = fill;
            s.set(e, bar);
        }
        break;
    }
    case Create::UiTextInput: {
        // A field with its text inside, inset from the edges (D-111).
        scene::UiRect r;
        r.size = {420.0f, 64.0f};
        s.set(e, r);
        scene::UiImage field;
        field.color = {0.12f, 0.12f, 0.16f, 1.0f};
        s.set(e, field);
        s.set<scene::UiButton>(e);
        const EntityId text = s.create("Text", e);
        scene::UiRect tr;
        tr.anchorMin = {0.0f, 0.0f};
        tr.anchorMax = {1.0f, 1.0f};
        tr.size = {-32.0f, 0.0f};
        s.set(text, tr);
        scene::UiText t;
        t.text = "";
        t.size = 28.0f;
        t.verticalAlign = render::TextVAlign::Middle;
        s.set(text, t);
        scene::UiTextInput input;
        input.textElement = text;
        s.set(e, input);
        break;
    }
    case Create::UiScrollView: {
        // A panel with a Content column that fits its items, and a few items to scroll through (D-110).
        scene::UiRect r;
        r.size = {480.0f, 360.0f};
        s.set(e, r);
        scene::UiImage panel;
        panel.color = {0.09f, 0.09f, 0.12f, 0.85f};
        s.set(e, panel);
        const EntityId content = s.create("Content", e);
        scene::UiRect cr;
        cr.anchorMin = {0.0f, 0.0f};
        cr.anchorMax = {1.0f, 0.0f};
        cr.pivot = {0.5f, 0.0f};
        cr.size = {0.0f, 0.0f};
        s.set(content, cr);
        scene::UiLayout column;
        column.mode = scene::UiLayoutMode::Column;
        column.align = scene::UiAlign::Stretch;
        column.padding = {12.0f, 12.0f, 12.0f, 12.0f};
        column.fitContent = true;
        s.set(content, column);
        for (int i = 1; i <= 8; ++i) {
            const EntityId item = s.create(std::format("Item {}", i), content);
            scene::UiRect ir;
            ir.size = {0.0f, 56.0f};
            s.set(item, ir);
            scene::UiImage plate;
            plate.color = {0.16f, 0.16f, 0.22f, 1.0f};
            s.set(item, plate);
            const EntityId label = s.create("Label", item);
            scene::UiRect lr;
            lr.anchorMin = {0.0f, 0.0f};
            lr.anchorMax = {1.0f, 1.0f};
            lr.size = {-32.0f, 0.0f};
            s.set(label, lr);
            scene::UiText t;
            t.text = std::format("Item {}", i);
            t.size = 26.0f;
            t.verticalAlign = render::TextVAlign::Middle;
            s.set(label, t);
        }
        scene::UiScrollView sv;
        sv.content = content;
        s.set(e, sv);
        // Room on the right for its scrollbar (3.22).
        scene::UiRect& contentRect = *s.get<scene::UiRect>(content);
        contentRect.size.x = -20.0f;
        contentRect.position.x = -10.0f;
        addScrollbar(s, e, scene::UiScrollbarDirection::Vertical);
        break;
    }
    case Create::UiKeyboard: {
        // A keyboard along the bottom of its canvas (3.26): digits, three rows of letters, and Shift, punctuation,
        // Space, Backspace and Done; hidden until a gamepad starts typing. Sized to the canvas's resolution.
        const EntityId cv = scene::canvasOf(s, e);
        const float unit = cv != kNoEntity && s.has<scene::UiCanvas>(cv) ? s.get<scene::UiCanvas>(cv)->resolution.y / 1080.0f : 1.0f;
        scene::UiRect r;
        r.anchorMin = {0, 1};
        r.anchorMax = {1, 1};
        r.pivot = {0.5f, 1};
        r.size = {0, 0};
        s.set(e, r);
        scene::UiImage panel;
        panel.color = {0.07f, 0.07f, 0.1f, 0.94f};
        s.set(e, panel);
        scene::UiLayout column;
        column.mode = scene::UiLayoutMode::Column;
        column.spacing = 8 * unit;
        column.padding = {16 * unit, 16 * unit, 16 * unit, 20 * unit};
        column.align = scene::UiAlign::Center;
        column.fitContent = true;
        s.set(e, column);
        s.set<scene::UiKeyboard>(e);
        const auto row = [&](const char* name) {
            const EntityId rowE = s.create(name, e);
            scene::UiRect rr;
            rr.size = {10, 10};
            s.set(rowE, rr);
            scene::UiLayout l;
            l.mode = scene::UiLayoutMode::Row;
            l.spacing = 8 * unit;
            l.fitContent = true;
            s.set(rowE, l);
            return rowE;
        };
        const auto key = [&](EntityId rowE, const std::string& name, const std::string& label, scene::UiKeyAction action,
                             const std::string& text, float width) {
            const EntityId k = s.create(name, rowE);
            scene::UiRect kr;
            kr.size = {width * unit, 64 * unit};
            s.set(k, kr);
            scene::UiImage plate;
            plate.color = action == scene::UiKeyAction::Character ? math::vec4{0.2f, 0.2f, 0.26f, 1} : math::vec4{0.28f, 0.27f, 0.42f, 1};
            s.set(k, plate);
            scene::UiButton b;
            b.focusedColor = {1.45f, 1.35f, 1.0f, 1}; // the focused key stands out
            b.focusedScale = 1.08f;
            s.set(k, b);
            s.set(k, scene::UiKeyboardKey{action, text});
            const EntityId l = s.create("Label", k);
            scene::UiRect lr;
            lr.anchorMin = {0, 0};
            lr.anchorMax = {1, 1};
            lr.size = {0, 0};
            s.set(l, lr);
            scene::UiText t;
            t.text = label;
            t.size = 30 * unit;
            t.align = render::TextAlign::Center;
            t.verticalAlign = render::TextVAlign::Middle;
            s.set(l, t);
        };
        const char* rows[] = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"};
        for (int i = 0; i < 4; ++i) {
            const EntityId rowE = row(std::format("Row {}", i + 1).c_str());
            for (const char ch : std::string_view(rows[i])) {
                const std::string c(1, ch);
                key(rowE, "Key " + c, c, scene::UiKeyAction::Character, c, 72);
            }
            if (i == 3) key(rowE, "Backspace", "\xe2\x8c\xab", scene::UiKeyAction::Backspace, "", 120);
        }
        const EntityId last = row("Row 5");
        key(last, "Shift", "Shift", scene::UiKeyAction::Shift, "", 120);
        for (const char* p : {",", ".", "-", "'", "!", "?"}) key(last, std::string("Key ") + p, p, scene::UiKeyAction::Character, p, 72);
        key(last, "Space", "Space", scene::UiKeyAction::Space, "", 280);
        key(last, "Done", "Done", scene::UiKeyAction::Done, "", 140);
        s.info(e).active = false; // shown when a gamepad starts typing
        break;
    }
    case Create::UiScrollbar: {
        // For the selected scroll view (or the one above the selection); a bare track otherwise.
        scene::EntityId view = kNoEntity;
        for (EntityId up = parent; s.exists(up) && s.has<scene::UiRect>(up); up = s.parent(up))
            if (s.has<scene::UiScrollView>(up)) {
                view = up;
                break;
            }
        const scene::UiScrollbarDirection dir = view != kNoEntity && !s.get<scene::UiScrollView>(view)->vertical &&
                                                        s.get<scene::UiScrollView>(view)->horizontal
                                                    ? scene::UiScrollbarDirection::Horizontal
                                                    : scene::UiScrollbarDirection::Vertical;
        s.destroy(e); // made by addScrollbar, under the scroll view
        const EntityId bar = view != kNoEntity ? addScrollbar(s, view, dir) : addScrollbar(s, parent, dir);
        if (view == kNoEntity) s.get<scene::UiScrollbar>(bar)->scrollView = scene::kNoEntity;
        m_ctx.selectOnly(bar);
        return bar;
    }
    case Create::UiRow:
    case Create::UiColumn:
    case Create::UiGrid: {
        // A container that fits what it holds (D-106).
        scene::UiRect r;
        r.size = {300.0f, 100.0f};
        s.set(e, r);
        scene::UiLayout l;
        l.mode = what == Create::UiRow ? scene::UiLayoutMode::Row
                 : what == Create::UiColumn ? scene::UiLayoutMode::Column
                                            : scene::UiLayoutMode::Grid;
        l.fitContent = true;
        s.set(e, l);
        break;
    }
    }
    select(id);
    return id;
}

EntityId EditorCommands::createSprite(const std::string& texturePath, EntityId parent, std::optional<math::vec3> at) {
    const EntityId id = create(Create::Sprite, parent, at);
    scene::Scene& s = *m_ctx.scene;
    const EntityId e = id;
    std::string name = texturePath.substr(texturePath.find_last_of('/') + 1);
    name = name.substr(0, name.find_last_of('.'));
    if (!name.empty()) {
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        s.info(e).name = m_ctx.scene->uniqueName(name, parent);
    }
    scene::SpriteRenderer& sr = *s.get<scene::SpriteRenderer>(e);
    sr.texture = texturePath;
    // A horizontal strip of square frames (e.g. 96 x 16) becomes a sprite sheet.
    if (const render::CachedTexture* t = m_ctx.textures ? m_ctx.textures->get(texturePath) : nullptr) {
        if (!t->failed && t->frames.empty() && t->height > 0 && t->width > t->height && t->width % t->height == 0) {
            sr.columns = static_cast<i32>(t->width / t->height);
            sr.frameCount = sr.columns;
            sr.fps = 8.0f;
        }
    }
    return id;
}

EntityId EditorCommands::createModel(const std::string& path, EntityId parent, std::optional<math::vec3> at) {
    const EntityId id = create(Create::Cube, parent, at);
    scene::Scene& s = *m_ctx.scene;
    const EntityId e = id;
    s.get<scene::MeshRenderer>(e)->model = path;
    s.get<scene::MeshRenderer>(e)->material.baseColor = {1.0f, 1.0f, 1.0f}; // no tint
    std::string name = path.substr(path.find_last_of('/') + 1);
    name = name.substr(0, name.find_last_of('.'));
    if (!name.empty()) {
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        s.info(e).name = m_ctx.scene->uniqueName(name, parent);
    }
    return id;
}

EntityId EditorCommands::createAudioSource(const std::string& clip, EntityId parent, std::optional<math::vec3> at) {
    const EntityId id = create(Create::AudioSource, parent, at);
    scene::Scene& s = *m_ctx.scene;
    const EntityId e = id;
    s.get<scene::AudioSource>(e)->clip = clip;
    std::string name = clip.substr(clip.find_last_of('/') + 1);
    name = name.substr(0, name.find_last_of('.'));
    if (!name.empty()) {
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        s.info(e).name = m_ctx.scene->uniqueName(name, parent);
    }
    return id;
}

void EditorCommands::deleteSelected() {
    if (!hasSelection()) return;
    beginCommand();
    for (const EntityId e : m_ctx.selectedRoots()) m_ctx.scene->destroy(e);
    select(kNoEntity);
}

void EditorCommands::duplicateSelected() {
    if (!hasSelection()) return;
    const std::vector<EntityId> roots = m_ctx.selectedRoots();
    beginCommand(roots.size() == 1 ? "Duplicate " + m_ctx.scene->name(roots[0])
                                   : std::format("Duplicate {} objects", roots.size()));
    std::vector<EntityId> copies;
    for (const EntityId e : roots) copies.push_back(m_ctx.scene->duplicate(e));
    m_ctx.setSelection(copies, copies.back());
}

void EditorCommands::selectAll() {
    std::vector<EntityId> all = m_ctx.scene->all();
    std::erase_if(all, [&](EntityId e) { return isLocked(*m_ctx.scene, e) || hiddenInScene(*m_ctx.scene, e); }); // out of the way (D-390)
    m_ctx.setSelection(all, all.empty() ? kNoEntity : all.back());
}

void EditorCommands::deselectAll() { m_ctx.selectOnly(kNoEntity); }

void EditorCommands::invertSelection() {
    std::vector<EntityId> others;
    for (const EntityId e : m_ctx.scene->all())
        if (!m_ctx.isSelected(e)) others.push_back(e);
    const EntityId last = others.empty() ? kNoEntity : others.back();
    m_ctx.setSelection(std::move(others), last);
}

void EditorCommands::selectChildren() {
    const std::vector<EntityId> parents = m_ctx.selectedEntities();
    std::vector<EntityId> below;
    for (const EntityId e : m_ctx.scene->all())
        if (std::ranges::any_of(parents, [&](EntityId p) { return p != e && m_ctx.scene->isDescendantOf(e, p); })) below.push_back(e);
    if (below.empty()) return;
    const EntityId last = below.back();
    m_ctx.setSelection(std::move(below), last);
}

EntityId EditorCommands::createEmptyParent() {
    const std::vector<EntityId> roots = m_ctx.selectedRoots();
    if (roots.empty()) return kNoEntity;
    scene::Scene& s = *m_ctx.scene;
    beginCommand("Create Empty Parent");
    const EntityId above = s.parent(roots.front());
    const math::vec3 at = s.worldMatrix(roots.front()).cols[3].xyz();
    const EntityId made = s.create(s.uniqueName("GameObject", above), above);
    s.setParent(made, above, roots.front()); // in the first one's place
    placeAt(made, at);
    for (const EntityId e : roots) s.setParent(e, made);
    select(made);
    return made;
}

bool EditorCommands::canPlaceSelection() const {
    const std::vector<EntityId> roots = m_ctx.selectedRoots();
    return !roots.empty() && std::ranges::none_of(roots, [&](EntityId e) { return m_ctx.scene->kind(e) == scene::EntityKind::Ui || isLocked(*m_ctx.scene, e); });
}

// In the world; its rotation and scale stay.
void EditorCommands::placeAt(EntityId id, math::vec3 at) {
    scene::Scene& s = *m_ctx.scene;
    scene::Transform* t = s.get<scene::Transform>(id);
    if (!t) return;
    const EntityId parent = s.parent(id);
    t->position = s.exists(parent) ? math::transformPoint(math::inverse(s.worldMatrix(parent)), at) : at;
}

void EditorCommands::moveToView() {
    if (!canPlaceSelection()) return;
    beginCommand("Move to View");
    math::vec3 to = spawnPoint();
    const math::vec3 from = m_ctx.scene->worldMatrix(m_ctx.selected).cols[3].xyz();
    if (m_ctx.is2D()) to.z = from.z; // its depth is its own
    for (const EntityId e : m_ctx.selectedRoots()) placeAt(e, m_ctx.scene->worldMatrix(e).cols[3].xyz() + to - from);
}

void EditorCommands::alignWithView() {
    if (!canPlaceSelection() || m_ctx.is2D()) return;
    beginCommand("Align with View");
    for (const EntityId e : m_ctx.selectedRoots()) {
        placeAt(e, m_ctx.camera->position);
        m_ctx.scene->setWorldRotation(e, m_ctx.camera->rotation);
    }
}

void EditorCommands::moveToGrid() {
    if (!canPlaceSelection() || m_ctx.snapMove <= 0.0f) return;
    beginCommand("Move to Grid");
    for (const EntityId e : m_ctx.selectedRoots()) {
        math::vec3 p = m_ctx.scene->worldMatrix(e).cols[3].xyz();
        for (int i = 0; i < (m_ctx.is2D() ? 2 : 3); ++i) p[i] = std::round(p[i] / m_ctx.snapMove) * m_ctx.snapMove;
        placeAt(e, p);
    }
}

void EditorCommands::resetTransform(ResetPart part) {
    if (!canPlaceSelection()) return;
    static constexpr const char* kNames[] = {"Reset Position", "Reset Rotation", "Reset Scale", "Reset Transform"};
    beginCommand(kNames[static_cast<int>(part)]);
    for (const EntityId e : m_ctx.selectedEntities())
        if (scene::Transform* t = m_ctx.scene->get<scene::Transform>(e)) {
            const scene::Transform fresh;
            if (part == ResetPart::Position || part == ResetPart::All) t->position = fresh.position;
            if (part == ResetPart::Rotation || part == ResetPart::All) t->rotation = fresh.rotation;
            if (part == ResetPart::Scale || part == ResetPart::All) t->scale = fresh.scale;
        }
}

void EditorCommands::copySelected() {
    if (!hasSelection()) return;
    scene::Scene clip(m_ctx.scene->name());
    for (const EntityId e : m_ctx.selectedRoots()) clip.instantiate(m_ctx.scene->subtree(e), kNoEntity);
    m_clipboard = std::move(clip);
}

void EditorCommands::cutSelected() {
    copySelected();
    deleteSelected();
}

void EditorCommands::paste(EntityId parent) {
    if (!m_clipboard || m_clipboard->roots().empty()) return;
    const std::vector<EntityId>& roots = m_clipboard->roots();
    beginCommand(roots.size() == 1 ? "Paste " + m_clipboard->name(roots.front())
                                   : std::format("Paste {} objects", roots.size()));
    scene::Scene& s = *m_ctx.scene;
    if (!s.exists(parent)) parent = kNoEntity;
    std::vector<EntityId> pasted;
    for (const EntityId root : roots) {
        const EntityId id = s.instantiate(m_clipboard->subtree(root), parent);
        s.info(id).name = s.uniqueName(m_clipboard->name(root), parent);
        pasted.push_back(id);
    }
    m_ctx.setSelection(pasted, pasted.back());
}

// --- Prefabs (D-037) ---------------------------------------------------------------

EntityId EditorCommands::instantiatePrefab(const std::string& path, EntityId parent, std::optional<math::vec3> at) {
    if (!m_ctx.prefabs) return kNoEntity;
    std::string error;
    const scene::Scene* prefab = m_ctx.prefabs->get(path, &error);
    if (!prefab) {
        log::error("Can't instantiate {}: {}", path, error);
        return kNoEntity;
    }
    scene::Scene& s = *m_ctx.scene;
    if (!s.exists(parent)) parent = kNoEntity;
    beginCommand("Instantiate " + path.substr(path.find_last_of('/') + 1));
    const EntityId id = scene::instantiatePrefab(s, *prefab, path, parent);
    if (id == kNoEntity) return kNoEntity;
    const math::vec3 world = at ? *at : spawnPoint();
    const math::mat4 parentWorld = parent != kNoEntity ? s.worldMatrix(parent) : math::mat4::identity();
    s.transform(id).position = math::transformPoint(math::inverse(parentWorld), world);
    s.info(id).name = s.uniqueName(s.name(id), parent);
    select(id);
    return id;
}

std::string EditorCommands::createPrefab(EntityId root) {
    scene::Scene& s = *m_ctx.scene;
    if (!s.exists(root) || !m_ctx.assets || !m_ctx.assets->isOpen()) return "no project";
    namespace fs = std::filesystem;
    std::error_code ec;
    // A canvas becomes a UI document (D-104), anything else a prefab.
    const bool ui = s.has<scene::UiCanvas>(root);
    const std::string folder = ui ? "UI" : "Prefabs", ext = ui ? ".ui" : ".prefab";
    fs::create_directories(m_ctx.assets->absolutePath(folder), ec);
    std::string base = s.name(root).empty() ? std::string(ui ? "UI" : "Prefab") : s.name(root);
    std::erase_if(base, [](char c) { return std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos; });
    std::string path = folder + "/" + base + ext;
    for (int i = 1; fs::exists(m_ctx.assets->absolutePath(path)); ++i) path = std::format("{}/{} {}{}", folder, base, i, ext);
    if (ui && scene::canvasOf(s, root) == root) scene::makeUiRoot(s, root); // a component inside a UI keeps its place
    beginCommand((ui ? "Create UI Document " : "Create Prefab ") + path.substr(folder.size() + 1));
    const scene::Scene prefab = scene::makePrefab(s, root, path);
    std::string error;
    if (!scene::saveSceneFile(prefab, m_ctx.assets->absolutePath(path), &error, m_ctx.assets, m_ctx.prefabs)) {
        for (const EntityId e : scene::instanceEntities(s, root)) s.remove<scene::PrefabLink>(e);
        return error;
    }
    recordCreated(m_ctx.assets->absolutePath(path)); // undo removes the new prefab file too (D-052)
    if (m_ctx.assetOps.refresh) m_ctx.assetOps.refresh();
    log::info("Created {}", path);
    return {};
}

std::string EditorCommands::applyPrefab(EntityId e) {
    scene::Scene& s = *m_ctx.scene;
    const EntityId root = scene::instanceRoot(s, e);
    if (root == kNoEntity || !m_ctx.prefabs || !m_ctx.assets) return "not a prefab instance";
    const std::string path = s.get<scene::PrefabLink>(root)->prefab;
    m_ctx.prefabs->get(path); // cache the current version: the asset-change handler merges from it
    beginCommand("Apply Prefab " + path.substr(path.find_last_of('/') + 1));
    const scene::Scene prefab = scene::prefabFromInstance(s, root);
    const fs::path file = m_ctx.assets->absolutePath(path);
    std::optional<std::string> before = readText(file);
    std::string error;
    if (!scene::saveSceneFile(prefab, file, &error, m_ctx.assets, m_ctx.prefabs)) return error;
    recordWrite(file, std::move(before), readText(file)); // undo restores the prefab file too (D-052)
    // The refresh reports the prefab as modified; EditorApp::applyAssetChanges updates the other instances.
    if (m_ctx.assetOps.refresh) m_ctx.assetOps.refresh();
    log::info("Applied {}", path);
    return {};
}

void EditorCommands::revertPrefab(EntityId e) {
    scene::Scene& s = *m_ctx.scene;
    const EntityId root = scene::instanceRoot(s, e);
    if (root == kNoEntity || !m_ctx.prefabs) return;
    const scene::Scene* prefab = m_ctx.prefabs->get(s.get<scene::PrefabLink>(root)->prefab);
    if (!prefab) return;
    beginCommand("Revert " + s.name(root));
    scene::revertInstance(s, root, *prefab);
}

void EditorCommands::unpackPrefab(EntityId e) {
    scene::Scene& s = *m_ctx.scene;
    const EntityId root = scene::instanceRoot(s, e);
    if (root == kNoEntity) return;
    beginCommand("Unpack " + s.name(root));
    for (const EntityId part : scene::instanceEntities(s, root)) s.remove<scene::PrefabLink>(part);
}

void EditorCommands::rename(EntityId id, const std::string& name) {
    scene::Scene& s = *m_ctx.scene;
    if (!s.exists(id) || name.empty() || s.name(id) == name) return;
    beginCommand(std::format("Rename {} to {}", s.name(id), name));
    s.info(id).name = name;
}

bool EditorCommands::reparent(EntityId id, EntityId parent, EntityId before) {
    scene::Scene& s = *m_ctx.scene;
    if (!s.exists(id)) return false;
    // Dropping onto its own position is a no-op (no undo step).
    if (s.parent(id) == parent && before != kNoEntity) {
        const std::vector<EntityId> sib = s.children(parent);
        for (usize i = 0; i < sib.size(); ++i)
            if (sib[i] == before && i > 0 && sib[i - 1] == id) return false;
    }
    scene::Scene probe = s; // check first so a rejected drop doesn't record an undo step
    if (!probe.setParent(id, parent, before)) return false;
    beginCommand("Reparent " + s.name(id));
    s = std::move(probe);
    return true;
}

// --- Undo (D-036) -------------------------------------------------------------------

bool EditorCommands::imguiEditedScene() const {
    const ImGuiContext& g = *GImGui;
    if (!g.ActiveIdHasBeenEditedThisFrame || !g.ActiveIdWindow) return false;
    // Only edits in the Inspector (or popups opened from it, e.g. combos) change the scene.
    for (const ImGuiWindow* w = g.ActiveIdWindow; w; w = w->ParentWindow)
        if (std::strstr(w->Name, "###Inspector")) return true;
    return false;
}

void EditorCommands::resetBaseline() {
    m_baseline = *m_ctx.scene;
    m_baselineSelection = selectionGuids();
    m_pendingName.clear();
}

std::string EditorCommands::describe(const scene::SceneDelta& d) const {
    usize created = 0, deleted = 0;
    for (usize i = 0; i < d.before.size(); ++i) {
        created += !d.before[i].exists;
        deleted += !d.after[i].exists;
    }
    auto nameIn = [](const scene::EntityState& s) -> std::string {
        for (const scene::ComponentValue& c : s.components)
            if (c.type().id == reflect::typeId<scene::EntityInfo>())
                return static_cast<const scene::EntityInfo*>(c.data())->name;
        return "object";
    };
    // Created / deleted objects: count the top ones (children come along).
    if (created && !deleted) {
        usize roots = 0;
        std::string first;
        for (const scene::EntityState& s : d.after) {
            const bool isNew = std::any_of(d.before.begin(), d.before.end(),
                                           [&](const scene::EntityState& o) { return o.guid == s.guid && !o.exists; });
            const bool parentNew = std::any_of(d.before.begin(), d.before.end(),
                                               [&](const scene::EntityState& o) { return o.guid == s.parent && !o.exists; });
            if (isNew && !parentNew && ++roots == 1) first = nameIn(s);
        }
        return roots == 1 ? "Create " + first : std::format("Create {} objects", roots);
    }
    if (deleted && !created) {
        usize roots = 0;
        std::string first;
        for (usize i = 0; i < d.before.size(); ++i) {
            const scene::EntityState& s = d.before[i];
            if (!s.exists || d.after[i].exists) continue; // only the deleted ones
            bool parentAlsoDeleted = false;
            for (usize j = 0; j < d.before.size(); ++j)
                parentAlsoDeleted |= d.before[j].guid == s.parent && d.before[j].exists && !d.after[j].exists;
            if (!parentAlsoDeleted && ++roots == 1) first = nameIn(s);
        }
        return roots == 1 ? "Delete " + first : std::format("Delete {} objects", roots);
    }
    if (d.before.size() == 1 && d.before[0].exists && d.after[0].exists) {
        const scene::EntityState& b = d.before[0];
        const scene::EntityState& a = d.after[0];
        const std::string who = nameIn(a);
        if (b.parent != a.parent || b.nextSibling != a.nextSibling) return "Move " + who + " in the Hierarchy";
        // Which component changed (or was added / removed)?
        std::vector<std::string> changed;
        auto find = [](const scene::EntityState& s, const reflect::TypeInfo& t) -> const scene::ComponentValue* {
            for (const scene::ComponentValue& c : s.components)
                if (&c.type() == &t) return &c;
            return nullptr;
        };
        for (const scene::ComponentValue& c : a.components) {
            const scene::ComponentValue* old = find(b, c.type());
            if (!old) return std::format("Add {} to {}", c.type().displayName, who);
            if (!scene::sameComponentValues(c.type(), old->data(), c.data())) changed.emplace_back(c.type().displayName);
        }
        for (const scene::ComponentValue& c : b.components)
            if (!find(a, c.type())) return std::format("Remove {} from {}", c.type().displayName, who);
        if (changed.size() == 1) {
            if (changed[0] == "Entity Info") return "Rename / tag " + who;
            return std::format("Change {} on {}", changed[0], who);
        }
        return "Edit " + who;
    }
    return std::format("Edit {} objects", d.before.size());
}

void EditorCommands::flushEdit() {
    if (m_stepDepth > 0) return; // a step in progress collects everything until endStep
    if (!m_sessionOpen && !m_editedThisFrame && m_pendingFiles.empty()) return;
    m_sessionOpen = false;
    m_editedThisFrame = false;
    commit();
}

void EditorCommands::beginCommand(std::string_view name) {
    if (playing()) return;
    if (m_stepDepth > 0) { // part of the step; it keeps its own name
        m_editedThisFrame = true;
        return;
    }
    flushEdit();
    m_pendingName = name;
    m_editedThisFrame = true;
}

void EditorCommands::beginStep(std::string_view name) {
    if (playing()) return;
    if (m_stepDepth == 0) {
        flushEdit(); // what was edited before is its own step (before the depth goes up: flushEdit waits for steps)
        m_stepName = name;
    }
    ++m_stepDepth;
}

void EditorCommands::endStep() {
    if (m_stepDepth == 0) return;
    if (--m_stepDepth > 0) return;
    m_pendingName = m_stepName;
    m_stepName.clear();
    m_sessionOpen = false;
    m_editedThisFrame = false;
    commit();
}

void EditorCommands::markIfChanged(std::string_view name) {
    if (!m_baseline || !scene::diffScenes(*m_baseline, *m_ctx.scene).empty()) markEdit(name);
}

void EditorCommands::commit() {
    if (!m_baseline) {
        resetBaseline();
        return;
    }
    scene::SceneDelta delta = scene::diffScenes(*m_baseline, *m_ctx.scene);
    if (!delta.empty() || !m_pendingFiles.empty()) {
        Step step;
        step.name = !m_pendingName.empty() ? m_pendingName : !delta.empty() ? describe(delta) : "Change files";
        step.delta = std::move(delta);
        step.files = std::move(m_pendingFiles);
        m_pendingFiles.clear();
        step.selectionBefore = m_baselineSelection;
        step.selectionAfter = selectionGuids();
        if (step.delta.empty()) m_dirty = m_dirtyBefore; // files only: the scene is as it was
        m_undo.push_back(std::move(step));
        if (m_undo.size() > kMaxHistory) m_undo.erase(m_undo.begin());
        m_redo.clear();
    }
    m_dirtyBefore = m_dirty;
    resetBaseline();
}

void EditorCommands::endFrame() {
    if (playing()) { // Play mode edits are discarded on Stop (or kept as one step, see EditorApp::stop)
        m_editedThisFrame = false;
        m_sessionOpen = false;
        return;
    }
    if (!m_baseline) resetBaseline();
    const bool edited = m_editedThisFrame || imguiEditedScene();
    m_editedThisFrame = false;
    if (edited) {
        m_dirty = true;
        // The widget that made the edit: on Tab, a field applies its value in the frame the next field is already
        // active, so last frame's item is the one.
        if (!m_sessionOpen) m_sessionWidget = m_previousActive != 0 ? m_previousActive : GImGui->ActiveId;
        m_sessionOpen = true;
    }
    m_previousActive = GImGui->ActiveId;
    // The edit lasts while a widget or the viewport is held (drags, typing). Focus moving straight to another
    // widget (Tab between fields) ends it too, so each field is its own step (D-084).
    const bool held = GImGui->ActiveId != 0;
    if (m_stepDepth > 0) return; // endStep commits
    if (!m_sessionOpen && !m_pendingFiles.empty()) m_sessionOpen = true; // a file change without a scene edit
    if (m_sessionOpen && (!held || (m_sessionWidget != 0 && GImGui->ActiveId != m_sessionWidget))) {
        m_sessionOpen = false;
        m_sessionWidget = 0;
        commit();
    }
    // Selecting something isn't an edit, but undo restores the selection as it was when the step began: keep the
    // baseline's selection current while nothing is being edited (D-084).
    if (!edited && !m_sessionOpen) m_baselineSelection = selectionGuids();
}

void EditorCommands::undo() {
    flushEdit(); // finish the edit in progress first, so it's what gets undone
    if (!canUndo() || m_stepDepth > 0) return;
    Step step = std::move(m_undo.back());
    m_undo.pop_back();
    applyFiles(step.files, true); // files first: the asset refresh may rewrite references in the scene
    scene::applyStates(*m_ctx.scene, step.delta.before);
    restoreSelection(step.selectionBefore);
    if (!step.delta.empty()) m_dirty = true; // undoing a file change leaves the scene as it is
    m_dirtyBefore = m_dirty;
    m_redo.push_back(std::move(step));
    resetBaseline();
}

void EditorCommands::redo() {
    if (!canRedo() || m_stepDepth > 0) return;
    Step step = std::move(m_redo.back());
    m_redo.pop_back();
    applyFiles(step.files, false);
    scene::applyStates(*m_ctx.scene, step.delta.after);
    restoreSelection(step.selectionAfter);
    if (!step.delta.empty()) m_dirty = true;
    m_dirtyBefore = m_dirty;
    m_undo.push_back(std::move(step));
    resetBaseline();
}

void EditorCommands::jumpTo(usize applied) {
    while (m_undo.size() > applied && canUndo()) undo();
    while (m_undo.size() < applied && canRedo()) redo();
}

void EditorCommands::clearHistory() {
    m_dirty = m_dirtyBefore = false;
    m_undo.clear();
    m_redo.clear();
    m_baseline.reset();
    m_sessionOpen = false;
    m_pendingName.clear();
    m_pendingFiles.clear();
    m_stepDepth = 0;
    m_stepName.clear();
}

void EditorCommands::renameAssetReferences(std::string_view from, std::string_view to) {
    auto inStates = [&](std::vector<scene::EntityState>& states) {
        for (scene::EntityState& s : states)
            for (scene::ComponentValue& c : s.components) scene::renameAssetReferences(c.type(), c.data(), from, to);
    };
    for (std::vector<Step>* list : {&m_undo, &m_redo})
        for (Step& step : *list) {
            inStates(step.delta.before);
            inStates(step.delta.after);
        }
    if (m_baseline) scene::renameAssetReferences(*m_baseline, from, to);
}

// --- File changes (D-052) ---------------------------------------------------------------


fs::path EditorCommands::stagingDir() const {
    if (!m_ctx.project) return {};
    return m_ctx.project->root / "Library" / "Deleted";
}

void EditorCommands::recordMove(const fs::path& from, const fs::path& to) {
    if (onFileMoved) onFileMoved(from, to);
    if (playing()) return;
    FileOp op;
    op.kind = FileOp::Kind::Move;
    op.from = from;
    op.to = to;
    m_pendingFiles.push_back(std::move(op));
}

void EditorCommands::recordCreated(const fs::path& path) {
    const fs::path dir = stagingDir();
    if (dir.empty()) return;
    // Undoing a creation moves the new file into staging; redo brings it back.
    static u64 counter = 0;
    recordMove(dir / std::format("{}-{}-{}", std::chrono::system_clock::now().time_since_epoch().count(), ++counter,
                                 path.filename().string()),
               path);
}

void EditorCommands::recordWrite(const fs::path& path, std::optional<std::string> before, std::optional<std::string> after) {
    if (playing()) return;
    for (FileOp& op : m_pendingFiles)
        if (op.kind == FileOp::Kind::Write && op.path == path) {
            op.after = std::move(after); // typing in a field: one change from the first `before`
            return;
        }
    FileOp op;
    op.kind = FileOp::Kind::Write;
    op.path = path;
    op.before = std::move(before);
    op.after = std::move(after);
    m_pendingFiles.push_back(std::move(op));
}

std::string EditorCommands::removeToStaging(const fs::path& path) {
    const fs::path dir = stagingDir();
    if (dir.empty()) return "no project";
    std::error_code ec;
    if (!fs::exists(dir, ec)) {
        fs::create_directories(dir, ec);
        // Library/ is the editor's per-machine folder: keep it out of version control.
        std::ofstream(dir.parent_path() / ".gitignore") << "# Ayana editor cache (per machine)\n*\n";
    }
    static u64 counter = 0;
    const fs::path staged = dir / std::format("{}-{}-{}", std::chrono::system_clock::now().time_since_epoch().count(),
                                              ++counter, path.filename().string());
    std::string error;
    if (!moveWithMeta(path, staged, error)) return error;
    recordMove(path, staged);
    return {};
}

void EditorCommands::purgeStaging(const std::function<bool(const std::string&)>& trash) {
    const fs::path dir = stagingDir();
    std::error_code ec;
    if (dir.empty() || !fs::exists(dir, ec)) return;
    usize n = 0;
    for (const fs::directory_entry& e : fs::directory_iterator(dir, ec)) {
        if (!trash || !trash(e.path().string())) fs::remove_all(e.path(), ec);
        ++n;
    }
    if (n) log::info("Moved {} deleted item(s) to the Trash", n);
}

bool EditorCommands::takeRestored(const fs::path& path) {
    const auto it = std::find(m_restored.begin(), m_restored.end(), path);
    if (it == m_restored.end()) return false;
    m_restored.erase(it);
    return true;
}

void EditorCommands::applyFiles(const std::vector<FileOp>& ops, bool undo) {
    if (ops.empty()) return;
    const auto apply = [&](const FileOp& op) {
        std::string error;
        if (op.kind == FileOp::Kind::Move) {
            const fs::path& a = undo ? op.to : op.from;
            const fs::path& b = undo ? op.from : op.to;
            if (!moveWithMeta(a, b, error)) log::error("{} failed: {}", undo ? "Undo" : "Redo", error);
            else if (onFileMoved) onFileMoved(a, b);
            return;
        }
        const std::optional<std::string>& text = undo ? op.before : op.after;
        std::error_code ec;
        if (text) {
            std::ofstream f(op.path, std::ios::binary | std::ios::trunc);
            f << *text;
            if (!f) log::error("{} failed: couldn't write {}", undo ? "Undo" : "Redo", op.path.string());
        } else {
            fs::remove(op.path, ec);
        }
        m_restored.push_back(op.path);
        if (onFileRestored) onFileRestored(op.path);
    };
    if (undo)
        for (auto it = ops.rbegin(); it != ops.rend(); ++it) apply(*it);
    else
        for (const FileOp& op : ops) apply(op);
    if (m_ctx.assetOps.refresh) m_ctx.assetOps.refresh();
    m_restored.clear(); // the refresh consumed what it needed
}

} // namespace ayana::editor
