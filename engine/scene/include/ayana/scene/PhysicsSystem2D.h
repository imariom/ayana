#pragma once

#include "ayana/physics/World2D.h"
#include "ayana/scene/Scene.h"

#include <array>
#include <functional>
#include <string>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace ayana::scene {

// What a game's physics starts with: the project's settings (D-041, D-129).
struct PhysicsSettings2D {
    math::vec2 gravity{0.0f, -20.0f};
    physics::LayerMasks layers = physics::allLayersCollide();
    std::array<std::string, physics::kLayerCount> layerNames{"Default"};
};

// Runs 2D physics for a scene: start() builds a physics world from the
// scene's RigidBody2D / Collider2D components and collision tile layers,
// step() advances it and writes dynamic poses back to the transforms.
class PhysicsSystem2D {
public:
    // `layers`: which collision layers collide (D-041); all of them by default.
    void start(Scene& scene, const PhysicsSettings2D& settings = {});
    void start(Scene& scene, math::vec2 gravity, const physics::LayerMasks& layers = physics::allLayersCollide());
    const PhysicsSettings2D& settings() const { return m_settings; }
    // The bit of the layer called `name` (case-sensitive), or 0.
    u16 layerBit(std::string_view name) const;
    void stop(Scene& scene);
    bool running() const { return m_world != nullptr; }

    // Advances in fixed 1/60 s steps. `fixedUpdate(step)` runs before each one (scripts' fixed update); the
    // bodies' poses are written to the transforms after each, so it reads where things are now.
    void step(Scene& scene, float dt, const std::function<void(float)>& fixedUpdate = {});
    // Makes physics match what's active: bodies for objects activated (or given a collider) since, none for
    // objects deactivated.
    void syncActive(Scene& scene);

    // Creates / destroys the bodies of one entity while running (spawn and
    // destroy from scripts). Descendants are not included.
    void addEntity(Scene& scene, EntityId id);
    void removeEntity(Scene& scene, EntityId id);
    // Moves an entity's bodies to its current transform (scripts setting position).
    void syncTransform(const Scene& scene, EntityId id);

    physics::World2D* world() { return m_world.get(); }
    const physics::World2D* world() const { return m_world.get(); }
    // Entity owning a body (tilemaps included), or kNoEntity.
    EntityId entityOf(physics::BodyId body) const;
    // Queries in scene terms: the objects found, skipping `ignore`'s bodies (D-129: triggers only when asked).
    struct RayHit {
        EntityId entity = kNoEntity;
        math::vec2 point{};
        math::vec2 normal{};
        float fraction = 0.0f;
    };
    std::optional<RayHit> raycast(math::vec2 from, math::vec2 to, u16 layers = 0xFFFF, bool triggers = false,
                                  EntityId ignore = kNoEntity) const;
    // Objects with a collider overlapping the circle / box, nearest (by position) first.
    std::vector<EntityId> overlapCircle(math::vec2 center, float radius, u16 layers = 0xFFFF, bool triggers = false,
                                        EntityId ignore = kNoEntity) const;
    std::vector<EntityId> overlapBox(math::vec2 center, math::vec2 size, float angle, u16 layers = 0xFFFF,
                                     bool triggers = false, EntityId ignore = kNoEntity) const;

    // The entity's main body (its rigid body or static collider), if any.
    physics::BodyId bodyOf(EntityId id) const;

private:
    std::unique_ptr<physics::World2D> m_world;
    std::unordered_map<EntityId, std::vector<physics::BodyId>> m_bodies;
    std::unordered_set<EntityId> m_added; // active objects already looked at (with or without a body)
    void writePoses(Scene& scene);
    PhysicsSettings2D m_settings;
    std::vector<EntityId> entitiesNearestFirst(const std::vector<physics::BodyId>& bodies, math::vec2 center) const;
};

} // namespace ayana::scene
