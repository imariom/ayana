#pragma once

#include "ayana/math/Math.h"
#include "ayana/render/Camera.h"
#include "ayana/render/Camera2D.h"
#include "ayana/render/ModelCache.h"
#include "ayana/physics/World2D.h"
#include "ayana/render/RenderWorld.h"
#include "ayana/render/TextureCache.h"
#include "ayana/scene/Components.h"
#include "ayana/scene/Tilemap.h"

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// Minimal scene model for M0: a flat list of entities with a parent link
// and a fixed set of optional components. It will be replaced by the ECS
// with generated reflection (see docs/ROADMAP.md).

namespace ayana::scene {

using EntityId = u32;
inline constexpr EntityId kNoEntity = ~0u;

enum class EntityKind : u8 { Empty, Folder, Camera, Light, Mesh, Sprite, Tilemap };

struct Entity {
    EntityId id = kNoEntity;
    std::string name;
    std::string tag;   // free-form label for scripts ("Player", "Enemy", ...); empty = untagged
    EntityId parent = kNoEntity;
    bool active = true;
    Transform transform;
    std::optional<MeshRenderer> meshRenderer;
    std::optional<SpriteRenderer> sprite;
    std::optional<Tilemap> tilemap;
    std::optional<RigidBody2D> rigidBody2D;
    std::optional<Collider2D> collider2D;
    std::optional<Light> light;
    std::optional<CameraComponent> camera;
    std::optional<Rotator> rotator;
    std::optional<LuaScript> script;
    std::optional<AudioSource> audioSource;

    EntityKind kind() const;
};

class Scene {
public:
    explicit Scene(std::string name = "Untitled") : m_name(std::move(name)) {}

    const std::string& name() const { return m_name; }

    EntityId create(std::string name, EntityId parent = kNoEntity);
    Entity* get(EntityId id);
    const Entity* get(EntityId id) const;
    // All entities. Siblings appear in their display order (see setParent).
    const std::vector<Entity>& entities() const { return m_entities; }
    std::vector<EntityId> children(EntityId parent) const; // kNoEntity -> roots
    usize size() const { return m_entities.size(); }

    // Removes the entity and all its descendants.
    void destroy(EntityId id);
    // True when `id` is `ancestor` or below it.
    bool isDescendantOf(EntityId id, EntityId ancestor) const;
    // Moves `id` under `parent` (kNoEntity = root), placed just before the
    // sibling `before` (kNoEntity = last). Keeps the world transform when
    // `keepWorld` is set. Returns false (no change) if it would create a cycle.
    bool setParent(EntityId id, EntityId parent, EntityId before = kNoEntity, bool keepWorld = true);
    // The entity and its descendants (parents before children), e.g. for a clipboard.
    std::vector<Entity> subtree(EntityId id) const;
    // Adds copies of `entities` (from subtree()) with fresh ids; the first
    // one becomes a child of `parent`. Returns the new root's id.
    EntityId instantiate(const std::vector<Entity>& entities, EntityId parent);
    // Copies the entity with its children next to it, named "Name (1)" etc.
    EntityId duplicate(EntityId id);
    // A name not used by any sibling under `parent`: "Cube", "Cube (1)", ...
    std::string uniqueName(const std::string& base, EntityId parent) const;
    math::mat4 worldMatrix(EntityId id) const;
    // Sets the entity's world position (xy) and z-rotation, keeping its world z,
    // by solving for the local transform under its parents.
    void setWorldPose2D(EntityId id, math::vec2 position, float angle);
    bool isActiveInHierarchy(EntityId id) const;

    // Advances simple behaviours (Rotator).
    void update(float dt);

    // Fills `out` with draw items, sprites and the main light. Sprite textures
    // are resolved through `textures` (sprites are skipped without it).
    // Models are resolved through `models` (skipped without it).
    void buildRenderWorld(render::RenderWorld& out, render::TextureCache* textures = nullptr,
                          render::ModelCache* models = nullptr) const;

    // Copies the first enabled perspective camera's transform/lens into `camera`.
    bool applyMainCamera(render::Camera& camera) const;
    // The first enabled 2D camera as a render camera for a viewport of
    // `viewportHeightPoints` (zoom = height / viewHeight). False if there is none.
    bool mainCamera2D(render::Camera2D& out, float viewportHeightPoints) const;
    // True when the scene's game camera is 2D (the player and Game view render in 2D).
    bool hasCamera2D() const;

    // The M0 demo scene: camera, sun, spinning cube.
    static Scene makeDefault();

private:
    std::string m_name;
    void reindex();
    std::vector<Entity> m_entities;               // siblings in display order
    std::unordered_map<EntityId, u32> m_index;    // id -> position in m_entities
    EntityId m_nextId = 0;
};

} // namespace ayana::scene
