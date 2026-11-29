#pragma once

#include "ayana/physics/World2D.h"
#include "ayana/scene/Scene.h"

#include <memory>
#include <unordered_map>

namespace ayana::scene {

// Runs 2D physics for a scene: start() builds a physics world from the
// scene's RigidBody2D / Collider2D components and collision tile layers,
// step() advances it and writes dynamic poses back to the transforms.
class PhysicsSystem2D {
public:
    // `layers`: which collision layers collide (D-041); all of them by default.
    void start(Scene& scene, math::vec2 gravity = {0.0f, -20.0f}, const physics::LayerMasks& layers = physics::allLayersCollide());
    void stop(Scene& scene);
    bool running() const { return m_world != nullptr; }

    void step(Scene& scene, float dt);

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
    // The entity's main body (its rigid body or static collider), if any.
    physics::BodyId bodyOf(EntityId id) const;

private:
    std::unique_ptr<physics::World2D> m_world;
    std::unordered_map<EntityId, std::vector<physics::BodyId>> m_bodies;
    physics::LayerMasks m_layers = physics::allLayersCollide();
};

} // namespace ayana::scene
