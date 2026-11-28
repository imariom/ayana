#include "EditorCommands.h"

#include <ayana/scene/SceneFile.h>

#include "EditorContext.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <cstring>

namespace ayana::editor {

using scene::EntityId;
using scene::kNoEntity;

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

void EditorCommands::select(EntityId id) { m_ctx.selected = id; }

math::vec3 EditorCommands::spawnPoint() const {
    if (m_ctx.is2D()) return {m_ctx.camera2D->position.x, m_ctx.camera2D->position.y, 0.0f};
    const render::Camera& cam = *m_ctx.camera;
    math::vec3 p = cam.position + cam.forward() * 5.0f;
    // Snap to the 0.5 grid like the Scene view's snap chip.
    for (int i = 0; i < 3; ++i) p[i] = std::round(p[i] * 2.0f) * 0.5f;
    return p;
}

EntityId EditorCommands::create(Create what, EntityId parent, std::optional<math::vec3> at) {
    scene::Scene& s = *m_ctx.scene;
    const char* base = "GameObject";
    switch (what) {
    case Create::Empty: base = "GameObject"; break;
    case Create::Cube: base = "Cube"; break;
    case Create::Sphere: base = "Sphere"; break;
    case Create::Sprite: base = "Sprite"; break;
    case Create::Tilemap: base = "Tilemap"; break;
    case Create::DirectionalLight: base = "Directional Light"; break;
    case Create::Camera: base = "Camera"; break;
    case Create::AudioSource: base = "Audio Source"; break;
    }
    markEdit();
    const EntityId id = s.create(s.uniqueName(base, parent), parent);
    const EntityId e = id;
    // Position given in world space: convert to the parent's space.
    const math::vec3 world = at ? *at : spawnPoint();
    const math::mat4 parentWorld = parent != kNoEntity ? s.worldMatrix(parent) : math::mat4::identity();
    s.transform(e).position = math::transformPoint(math::inverse(parentWorld), world);
    switch (what) {
    case Create::Empty: break;
    case Create::Cube:
    case Create::Sphere: {
        scene::MeshRenderer mr;
        mr.mesh = what == Create::Cube ? render::MeshId::Cube : render::MeshId::Sphere;
        s.set(e, mr);
        break;
    }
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
    case Create::DirectionalLight:
        s.set<scene::Light>(e);
        s.transform(e).rotation = math::quat::fromEuler({math::radians(-50.0f), math::radians(30.0f), 0.0f});
        break;
    case Create::Camera: s.set<scene::CameraComponent>(e); break;
    case Create::AudioSource: s.set<scene::AudioSource>(e); break;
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
        if (!t->failed && t->height > 0 && t->width > t->height && t->width % t->height == 0) {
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
    markEdit();
    m_ctx.scene->destroy(m_ctx.selected);
    select(kNoEntity);
}

void EditorCommands::duplicateSelected() {
    if (!hasSelection()) return;
    markEdit();
    select(m_ctx.scene->duplicate(m_ctx.selected));
}

void EditorCommands::copySelected() {
    if (hasSelection()) m_clipboard = m_ctx.scene->subtree(m_ctx.selected);
}

void EditorCommands::cutSelected() {
    copySelected();
    deleteSelected();
}

void EditorCommands::paste(EntityId parent) {
    if (!m_clipboard || m_clipboard->roots().empty()) return;
    markEdit();
    scene::Scene& s = *m_ctx.scene;
    if (!s.exists(parent)) parent = kNoEntity;
    const EntityId id = s.instantiate(*m_clipboard, parent);
    s.info(id).name = s.uniqueName(m_clipboard->name(m_clipboard->roots().front()), parent);
    select(id);
}

void EditorCommands::rename(EntityId id, const std::string& name) {
    scene::Scene& s = *m_ctx.scene;
    if (!s.exists(id) || name.empty() || s.name(id) == name) return;
    markEdit();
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
    markEdit();
    s = std::move(probe);
    return true;
}

// --- Undo -------------------------------------------------------------------------

bool EditorCommands::imguiEditedScene() const {
    const ImGuiContext& g = *GImGui;
    if (!g.ActiveIdHasBeenEditedThisFrame || !g.ActiveIdWindow) return false;
    // Only edits in the Inspector (or popups opened from it, e.g. combos) change the scene.
    for (const ImGuiWindow* w = g.ActiveIdWindow; w; w = w->ParentWindow)
        if (std::strstr(w->Name, "###Inspector")) return true;
    return false;
}

void EditorCommands::endFrame() {
    if (playing()) { // Play mode edits are discarded on Stop: no history
        m_editedThisFrame = false;
        m_sessionOpen = false;
        m_stable.reset();
        return;
    }
    const bool edited = m_editedThisFrame || imguiEditedScene();
    m_editedThisFrame = false;
    if (edited) m_dirty = true;
    if (edited && !m_sessionOpen) {
        if (m_stable) {
            m_undo.push_back(std::move(*m_stable));
            if (m_undo.size() > kMaxHistory) m_undo.erase(m_undo.begin());
        }
        m_redo.clear();
        m_stable.reset();
        m_sessionOpen = true;
    }
    // The edit lasts while a widget or the viewport is held (drags, typing).
    const bool held = GImGui->ActiveId != 0;
    if (held && m_sessionOpen) return;
    m_sessionOpen = false;
    m_stable = Snapshot{*m_ctx.scene, m_ctx.selected};
}

void EditorCommands::undo() {
    if (!canUndo()) return;
    m_dirty = true;
    m_redo.push_back({*m_ctx.scene, m_ctx.selected});
    Snapshot s = std::move(m_undo.back());
    m_undo.pop_back();
    *m_ctx.scene = std::move(s.scene);
    select(m_ctx.scene->exists(s.selected) ? s.selected : kNoEntity);
    m_stable.reset();
    m_sessionOpen = false;
}

void EditorCommands::redo() {
    if (!canRedo()) return;
    m_dirty = true;
    m_undo.push_back({*m_ctx.scene, m_ctx.selected});
    Snapshot s = std::move(m_redo.back());
    m_redo.pop_back();
    *m_ctx.scene = std::move(s.scene);
    select(m_ctx.scene->exists(s.selected) ? s.selected : kNoEntity);
    m_stable.reset();
    m_sessionOpen = false;
}

void EditorCommands::clearHistory() {
    m_dirty = false;
    m_undo.clear();
    m_redo.clear();
    m_stable.reset();
    m_sessionOpen = false;
}

void EditorCommands::renameAssetReferences(std::string_view from, std::string_view to) {
    for (Snapshot& s : m_undo) scene::renameAssetReferences(s.scene, from, to);
    for (Snapshot& s : m_redo) scene::renameAssetReferences(s.scene, from, to);
    if (m_stable) scene::renameAssetReferences(m_stable->scene, from, to);
}

} // namespace ayana::editor
