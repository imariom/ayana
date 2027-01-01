#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Project.h"
#include "ayana/physics/World2D.h" // LayerMasks, BodyType
#include "ayana/scene/Scene.h"
#include "ayana/scene/Simulation.h"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::scene {

// What a game's 3D physics starts with: the project's settings. The collision layers and materials are the 2D ones'.
struct PhysicsSettings3D {
    math::vec3 gravity{0.0f, -9.81f, 0.0f};
    physics::LayerMasks layers = physics::allLayersCollide();
    std::array<std::string, physics::kLayerCount> layerNames{"Default"};
    bool interpolate = true; // draw moving bodies between their last two steps (D-133)
    std::vector<assets::PhysicsMaterialSetting> materials;
    const assets::AssetDatabase* assets = nullptr; // where the models of Convex and Mesh colliders come from

    static PhysicsSettings3D from(const assets::Project& project, const assets::AssetDatabase* assets) {
        PhysicsSettings3D s;
        s.gravity = project.gravity3D;
        s.layers = project.layerMasks;
        s.layerNames = project.layerNames;
        s.materials = project.physicsMaterials;
        s.assets = assets;
        return s;
    }
};

// What a query looks at: which layers, whether triggers count, and an object to skip.
struct QueryFilter3D {
    u16 layers = 0xFFFF;
    bool triggers = false;
    EntityId ignore = kNoEntity;
};

// 3D physics as the rest of the engine knows it (TODO 2.8, D-252): what a Rigidbody 3D and a Collider 3D do. engine/physics3d
// implements it; a build can leave that out. Angles are in radians here.
class Physics3D : public SimulationSystem {
public:
    virtual void start(Scene& scene, const PhysicsSettings3D& settings) = 0;
    virtual const PhysicsSettings3D& settings() const = 0;
    virtual void setGravity(math::vec3 gravity) = 0; // wakes every body
    // The bit of the layer called `name` (case-sensitive), or 0.
    virtual u16 layerBit(std::string_view name) const = 0;

    virtual bool hasBody(EntityId id) const = 0;
    virtual math::vec3 velocity(const Scene& scene, EntityId id) const = 0;
    virtual void setVelocity(Scene& scene, EntityId id, math::vec3 velocity) = 0;
    virtual math::vec3 angularVelocity(EntityId id) const = 0;
    virtual void setAngularVelocity(EntityId id, math::vec3 velocity) = 0;
    virtual void applyImpulse(EntityId id, math::vec3 impulse, std::optional<math::vec3> at = std::nullopt) = 0;
    virtual void applyForce(EntityId id, math::vec3 force, std::optional<math::vec3> at = std::nullopt) = 0; // for the next step
    virtual void applyTorque(EntityId id, math::vec3 torque) = 0;                                            // for the next step
    // Breaks a Breakable (D-293) at a point in the world, its loose pieces pushed by `push` (units a second). False when
    // it has none, or no body to break. Broken already: the pieces still standing near the point come loose.
    virtual bool breakAt(Scene& scene, EntityId id, math::vec3 point, math::vec3 push = {}) = 0;
    // Cuts a Cloth (D-462) along the line between two points in the world. False when it has none, or the line doesn't cross it.
    virtual bool cutCloth(Scene& scene, EntityId id, math::vec3 from, math::vec3 to) = 0;
    virtual float mass(EntityId id) const = 0;
    // A Joint 3D's (D-364): how far a Hinge has turned from where it started, in radians; how far a Slider has moved, or how far apart the others' anchors are.
    virtual float jointAngle(EntityId id) const = 0;
    virtual float jointLength(EntityId id) const = 0;

    struct Hit {
        EntityId entity = kNoEntity;
        math::vec3 point{};
        math::vec3 normal{};
        float fraction = 0.0f;
    };
    using Filter = QueryFilter3D;
    // The first collider on the way from one point to another.
    virtual std::optional<Hit> raycast(math::vec3 from, math::vec3 to, const Filter& filter = {}) const = 0;
    virtual std::optional<Hit> castSphere(math::vec3 from, math::vec3 to, float radius, const Filter& filter = {}) const = 0;
    // The objects with a collider in a sphere or a turned box, nearest (by position) first.
    virtual std::vector<EntityId> overlapSphere(math::vec3 center, float radius, const Filter& filter = {}) const = 0;
    virtual std::vector<EntityId> overlapBox(math::vec3 center, math::vec3 size, math::quat rotation, const Filter& filter = {}) const = 0;

    // What an object touches now, the normal pushing it away.
    struct Contact {
        EntityId entity = kNoEntity;
        math::vec3 point{};
        math::vec3 normal{};
    };
    virtual std::vector<Contact> contacts(EntityId id) const = 0;
    // The surfaces of everything that doesn't move and isn't a trigger, in the world: three corners for each triangle.
    virtual std::vector<math::vec3> standingTriangles(const Scene& scene) const = 0;
};

// Null in a build without 3D physics (AYANA_PHYSICS_3D off).
std::unique_ptr<Physics3D> createPhysics3D();

// The smallest shape without dents around some points, as a Convex collider has it: three points for each of its triangles. Empty
// when there is none, or no 3D physics.
std::vector<math::vec3> convexHull(std::span<const math::vec3> points);

} // namespace ayana::scene
