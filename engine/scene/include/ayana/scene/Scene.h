#pragma once

#include "ayana/math/Math.h"
#include "ayana/render/Camera.h"
#include "ayana/render/Camera2D.h"
#include "ayana/render/ModelCache.h"
#include "ayana/physics/World2D.h"
#include "ayana/render/RenderWorld.h"
#include "ayana/render/TextureCache.h"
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

struct Transform {
    math::vec3 position{};
    math::quat rotation{};
    math::vec3 scale{1.0f, 1.0f, 1.0f};
    math::mat4 local() const { return math::trs(position, rotation, scale); }
};

// A built-in mesh, or a model asset when `model` is set. For models the
// imported materials are used and `material.baseColor` tints them.
struct MeshRenderer {
    bool enabled = true;
    render::MeshId mesh = render::MeshId::Cube;
    std::string model;            // asset path, e.g. "Models/tree.gltf"
    render::Material material;
};

// Directional light; shines along the entity's local -Z axis.
struct Light {
    bool enabled = true;
    math::vec3 color{1.0f, 0.95f, 0.88f};
    float intensity = 2.2f;
};

// A game camera. Perspective cameras use the entity's transform; 2D cameras
// look down -Z at the entity's (x, y) and show `viewHeight` world units
// vertically (pixel-perfect: the nearest integer art-pixel scale).
struct CameraComponent {
    enum class Mode : u8 { Perspective, Orthographic2D };
    bool enabled = true;
    Mode mode = Mode::Perspective;
    float viewHeight = 11.0f;     // 2D: world units visible vertically
    float pixelsPerUnit = 16.0f;  // 2D: art pixels per world unit
    bool pixelPerfect = true;     // 2D
    float fovYDegrees = 60.0f;
    float nearPlane = 0.05f;
    float farPlane = 500.0f;
};

// A 2D sprite drawn from a texture asset. The texture is a sprite sheet of
// columns x rows equal cells; `frameCount` cells starting at `firstFrame`
// (row-major) play at `fps` (0 = a still image of `firstFrame`).
struct SpriteRenderer {
    bool enabled = true;
    std::string texture;              // asset path, e.g. "Textures/player.png"
    i32 columns = 1;
    i32 rows = 1;
    i32 firstFrame = 0;
    i32 frameCount = 1;
    float fps = 0.0f;
    float time = 0.0f;                // animation clock (advanced by Scene::update)
    math::vec4 color{1, 1, 1, 1};     // sRGB tint, alpha
    i32 order = 0;                    // draw order: lower first
    bool flipX = false;
    float pixelsPerUnit = 16.0f;      // art pixels per world unit

    i32 currentFrame() const;
};

// 2D physics body. Entities with a Collider2D but no RigidBody2D are static.
struct RigidBody2D {
    bool enabled = true;             // off: no body is created (the entity doesn't move)
    physics::BodyType type = physics::BodyType::Dynamic;
    float gravityScale = 1.0f;
    float linearDamping = 0.0f;
    bool fixedRotation = true;
    physics::BodyId body; // runtime handle while physics runs
};

enum class ColliderShape2D : u8 { Box, Circle, Capsule };
const char* toString(ColliderShape2D shape);

// 2D collision shape, in the entity's local space (scaled by its transform).
struct Collider2D {
    bool enabled = true;
    ColliderShape2D shape = ColliderShape2D::Box;
    math::vec2 size{1.0f, 1.0f};  // box: width x height; capsule: width x total height
    float radius = 0.5f;          // circle
    math::vec2 offset{};
    float friction = 0.6f;
    float restitution = 0.0f;
    float density = 1.0f;
    bool sensor = false;          // trigger: reports overlaps, doesn't collide
};

// Plays a sound asset (engine/audio). Started by the script system on Play when
// `playOnStart` is set, or from Lua with self:play_sound().
struct AudioSource {
    bool enabled = true;
    std::string clip;      // asset path, e.g. "Audio/music.wav"
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool playOnStart = true;
    u32 voice = 0;         // runtime: playing voice id (0 = none)
};

// A Luau script asset attached to the entity (engine/scripting runs it in Play mode).
struct LuaScript {
    std::string path;     // asset path, e.g. "Scripts/player.lua"
    bool enabled = true;
};

// Spins the entity around `axis` (placeholder for scripting).
struct Rotator {
    bool enabled = true;
    math::vec3 axis{0.0f, 1.0f, 0.0f};
    float degreesPerSecond = 30.0f;
};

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
