#pragma once

#include "ayana/math/Math.h"
#include "ayana/render/Camera.h"
#include "ayana/render/RenderWorld.h"

#include <optional>
#include <string>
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

struct MeshRenderer {
    render::MeshId mesh = render::MeshId::Cube;
    render::Material material;
};

// Directional light; shines along the entity's local -Z axis.
struct Light {
    math::vec3 color{1.0f, 0.95f, 0.88f};
    float intensity = 2.2f;
};

struct CameraComponent {
    float fovYDegrees = 60.0f;
    float nearPlane = 0.05f;
    float farPlane = 500.0f;
};

// Spins the entity around `axis` (placeholder for scripting).
struct Rotator {
    math::vec3 axis{0.0f, 1.0f, 0.0f};
    float degreesPerSecond = 30.0f;
};

enum class EntityKind : u8 { Empty, Folder, Camera, Light, Mesh };

struct Entity {
    EntityId id = kNoEntity;
    std::string name;
    EntityId parent = kNoEntity;
    bool active = true;
    Transform transform;
    std::optional<MeshRenderer> meshRenderer;
    std::optional<Light> light;
    std::optional<CameraComponent> camera;
    std::optional<Rotator> rotator;

    EntityKind kind() const;
};

class Scene {
public:
    explicit Scene(std::string name = "Untitled") : m_name(std::move(name)) {}

    const std::string& name() const { return m_name; }

    EntityId create(std::string name, EntityId parent = kNoEntity);
    Entity* get(EntityId id);
    const Entity* get(EntityId id) const;
    const std::vector<Entity>& entities() const { return m_entities; }
    std::vector<EntityId> children(EntityId parent) const; // kNoEntity -> roots
    math::mat4 worldMatrix(EntityId id) const;
    bool isActiveInHierarchy(EntityId id) const;

    // Advances simple behaviours (Rotator).
    void update(float dt);

    // Fills `out` with draw items and the main light.
    void buildRenderWorld(render::RenderWorld& out) const;

    // Copies the first camera entity's transform/lens into `camera`.
    bool applyMainCamera(render::Camera& camera) const;

    // The M0 demo scene: camera, sun, spinning cube.
    static Scene makeDefault();

private:
    std::string m_name;
    std::vector<Entity> m_entities; // index == id (no deletion in M0)
};

} // namespace ayana::scene
