#include "EditorCommands.h"

#include <ayana/reflect/Registry.h>
#include <ayana/scene/SceneFile.h>

#include "EditorContext.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <filesystem>
#include <cstring>
#include <format>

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
    beginCommand();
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
    fs::create_directories(m_ctx.assets->absolutePath("Prefabs"), ec);
    std::string base = s.name(root).empty() ? std::string("Prefab") : s.name(root);
    std::erase_if(base, [](char c) { return std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos; });
    std::string path = "Prefabs/" + base + ".prefab";
    for (int i = 1; fs::exists(m_ctx.assets->absolutePath(path)); ++i) path = std::format("Prefabs/{} {}.prefab", base, i);
    beginCommand("Create Prefab " + path.substr(8));
    const scene::Scene prefab = scene::makePrefab(s, root, path);
    std::string error;
    if (!scene::saveSceneFile(prefab, m_ctx.assets->absolutePath(path), &error, m_ctx.assets, m_ctx.prefabs)) {
        for (const EntityId e : scene::instanceEntities(s, root)) s.remove<scene::PrefabLink>(e);
        return error;
    }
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
    std::string error;
    if (!scene::saveSceneFile(prefab, m_ctx.assets->absolutePath(path), &error, m_ctx.assets, m_ctx.prefabs)) return error;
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
    if (!m_sessionOpen && !m_editedThisFrame) return;
    m_sessionOpen = false;
    m_editedThisFrame = false;
    commit();
}

void EditorCommands::beginCommand(std::string_view name) {
    if (playing()) return;
    flushEdit();
    m_pendingName = name;
    m_editedThisFrame = true;
}

void EditorCommands::commit() {
    if (!m_baseline) {
        resetBaseline();
        return;
    }
    scene::SceneDelta delta = scene::diffScenes(*m_baseline, *m_ctx.scene);
    if (!delta.empty()) {
        Step step;
        step.name = m_pendingName.empty() ? describe(delta) : m_pendingName;
        step.delta = std::move(delta);
        step.selectionBefore = m_baselineSelection;
        step.selectionAfter = selectionGuids();
        m_undo.push_back(std::move(step));
        if (m_undo.size() > kMaxHistory) m_undo.erase(m_undo.begin());
        m_redo.clear();
    }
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
        m_sessionOpen = true;
    }
    // The edit lasts while a widget or the viewport is held (drags, typing).
    const bool held = GImGui->ActiveId != 0;
    if (m_sessionOpen && !held) {
        m_sessionOpen = false;
        commit();
    }
}

void EditorCommands::undo() {
    flushEdit(); // finish the edit in progress first, so it's what gets undone
    if (!canUndo()) return;
    Step step = std::move(m_undo.back());
    m_undo.pop_back();
    scene::applyStates(*m_ctx.scene, step.delta.before);
    restoreSelection(step.selectionBefore);
    m_redo.push_back(std::move(step));
    m_dirty = true;
    resetBaseline();
}

void EditorCommands::redo() {
    if (!canRedo()) return;
    Step step = std::move(m_redo.back());
    m_redo.pop_back();
    scene::applyStates(*m_ctx.scene, step.delta.after);
    restoreSelection(step.selectionAfter);
    m_undo.push_back(std::move(step));
    m_dirty = true;
    resetBaseline();
}

void EditorCommands::jumpTo(usize applied) {
    while (m_undo.size() > applied && canUndo()) undo();
    while (m_undo.size() < applied && canRedo()) redo();
}

void EditorCommands::clearHistory() {
    m_dirty = false;
    m_undo.clear();
    m_redo.clear();
    m_baseline.reset();
    m_sessionOpen = false;
    m_pendingName.clear();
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

} // namespace ayana::editor
