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
    void start(Scene& scene, math::vec2 gravity = {0.0f, -20.0f});
    void stop(Scene& scene);
    bool running() const { return m_world != nullptr; }

    void step(Scene& scene, float dt);

    physics::World2D* world() { return m_world.get(); }
    // Entity owning a body (kNoEntity for tilemap colliders or unknown bodies).
    EntityId entityOf(physics::BodyId body) const;

private:
    std::unique_ptr<physics::World2D> m_world;
};

} // namespace ayana::scene
