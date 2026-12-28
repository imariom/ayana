#pragma once

#include "ayana/assets/Project.h"
#include "ayana/physics/World2D.h"
#include "ayana/scene/Scene.h"
#include "ayana/scene/Simulation.h"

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
    // Draw moving bodies between their last two steps (D-133). Off in the headless player, whose reports read the
    // bodies' own positions.
    bool interpolate = true;
    std::vector<assets::PhysicsMaterialSetting> materials; // by name, for colliders' Material (D-187)

    static PhysicsSettings2D from(const assets::Project& project) {
        PhysicsSettings2D s{project.gravity, project.layerMasks, project.layerNames};
        s.materials = project.physicsMaterials;
        return s;
    }
};

// Runs 2D physics for a scene: start() builds a physics world from the
// scene's RigidBody2D / Collider2D components and collision tile layers,
// step() advances it and writes dynamic poses back to the transforms after
// each step, so scripts' fixed update reads where things are now.
class PhysicsSystem2D final : public SimulationSystem {
public:
    // `layers`: which collision layers collide (D-041); all of them by default.
    void start(Scene& scene, const PhysicsSettings2D& settings = {});
    void start(Scene& scene, math::vec2 gravity, const physics::LayerMasks& layers = physics::allLayersCollide());
    const PhysicsSettings2D& settings() const { return m_settings; }
    // Changes gravity while running and wakes every body, so resting ones feel it too.
    void setGravity(math::vec2 gravity);
    // The bit of the layer called `name` (case-sensitive), or 0.
    u16 layerBit(std::string_view name) const;
    void stop(Scene& scene) override;
    bool running() const override { return m_world != nullptr; }

    // Makes physics match the scene: bodies for objects activated (or given a collider) since, none for objects
    // deactivated, and every change made since to a Rigidbody 2D, a Collider 2D, a layer, a scale or a pose by
    // anything but physics (the Inspector, scripts, undo; D-131).
    void syncActive(Scene& scene) override;

    // Creates / destroys the bodies of one entity while running.
    void addEntity(Scene& scene, EntityId id) override;
    void removeEntity(Scene& scene, EntityId id) override;
    // Makes an object's bodies again from its components (a tilemap whose tiles changed, M3-G step 16).
    void rebuild(Scene& scene, EntityId id) override;
    // Moves an entity's bodies to its current transform (scripts setting position).
    void syncTransform(const Scene& scene, EntityId id) override;
    void eachEvent(const std::function<void(const PhysicsEvent&)>& f) const override;

    // An object's velocity as scripts see it: its character controller's (D-215), or its body's.
    math::vec2 velocity(const Scene& scene, EntityId id) const;
    void setVelocity(Scene& scene, EntityId id, math::vec2 velocity);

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
    // Shape casts (M3-G step 15): the first object a circle or box moving from `from` to `to` touches.
    std::optional<RayHit> castCircle(math::vec2 from, math::vec2 to, float radius, u16 layers = 0xFFFF,
                                     bool triggers = false, EntityId ignore = kNoEntity) const;
    std::optional<RayHit> castBox(math::vec2 from, math::vec2 to, math::vec2 size, float angle, u16 layers = 0xFFFF,
                                  bool triggers = false, EntityId ignore = kNoEntity) const;
    // What the object's body touches now: the other object, the point, and the normal pushing this one away.
    struct Contact {
        EntityId entity = kNoEntity;
        math::vec2 point{};
        math::vec2 normal{};
    };
    std::vector<Contact> contacts(EntityId id) const;

    // The entity's main body (its rigid body or static collider), if any.
    physics::BodyId bodyOf(EntityId id) const;
    // A physics material by name (Project Settings), or null.
    const assets::PhysicsMaterialSetting* material(std::string_view name) const;

private:
    void beginFrame(Scene& scene, int steps) override;
    void beginStep(Scene& scene) override;
    void stepOnce(Scene& scene) override;
    void endFrame(Scene& scene, float fraction) override;

    // What an object's bodies were made from, to see what changed since (D-131).
    struct Built {
        bool hasBody = false;
        bool hasCollider = false;
        RigidBody2D body;
        Collider2D collider;
        bool outline = false; // of the object's Shape 2D (D-379)
        i32 layer = 0;
        math::vec2 scale{1.0f, 1.0f};
        math::vec2 position{};
        float angle = 0.0f;
        bool skipped = false; // no bodies: its pose or scale wasn't a number
    };
    Built describe(const Scene& scene, EntityId id) const;
    void syncChanges(Scene& scene);
    void rememberPose(const Scene& scene, EntityId id);

    std::unique_ptr<physics::World2D> m_world;
    std::unordered_map<EntityId, Built> m_built;
    std::unordered_map<EntityId, std::vector<physics::BodyId>> m_bodies;
    std::unordered_set<EntityId> m_added; // active objects already looked at (with or without a body)
    // Joints (M3-G step 15, D-187): what each Joint 2D was made from, to make it again when that changes.
    struct BuiltJoint {
        physics::JointId joint;
        Joint2D from;
        physics::BodyId a, b;
        float length = 0.0f; // the length used (Auto Length: measured when it was made)
    };
    std::unordered_map<EntityId, BuiltJoint> m_joints;
    // Pixel worlds (D-298): a static body for each chunk with solid cells, made again when they change (a few a step);
    // and each body's velocity last step, to tell when one hit them hard enough to break them.
    struct PixelBodies {
        std::vector<physics::BodyId> bodies;
        std::vector<u32> built; // each chunk's solid count it was made from
        u32 generation = ~0u;
    };
    std::unordered_map<EntityId, PixelBodies> m_pixelWorlds;
    std::unordered_map<u64, math::vec2> m_lastVelocity;
    void pixelWorlds(Scene& scene);
    // Solid Shadows 2D (D-351): two kinematic bodies each, one along each edge of the shadow.
    struct ShadowBodies {
        std::array<physics::BodyId, 2> bodies;
        std::array<std::vector<math::vec2>, 2> points; // the shapes they have
        physics::ShapeDef def;
    };
    std::unordered_map<EntityId, ShadowBodies> m_shadows;
    std::unordered_set<EntityId> m_warnedShadows; // told once which layer doesn't exist
    void solidShadows(Scene& scene);
    std::unordered_set<EntityId> m_warnedJoints; // told once why a joint can't be made
    void syncJoints(Scene& scene);
    void breakJoints(Scene& scene);
    void writePoses(Scene& scene);
    void capturePrevious(Scene& scene);
    void writeBlended(Scene& scene, float fraction);
    struct Pose {
        math::vec2 position{};
        float angle = 0.0f;
    };
    std::unordered_map<EntityId, Pose> m_previous; // each moving body's pose before the last step
    // Kinematic bodies moved by setting their pose: where they're going, and those on their way (D-134).
    std::unordered_map<EntityId, Pose> m_targets;
    std::vector<EntityId> m_moving; // gliding in this frame's steps (not blended); stopped at the next step unless moved again
    std::vector<EntityId> m_gliding; // last frame's, until its first step
    int m_stepsLeft = 0;
    void applyTargets();
    std::unordered_set<EntityId> m_warnedCharacters; // told once what a controller is missing
    std::unordered_set<EntityId> m_walking;          // moved by a controller in the last step
    // What each controller stood on: an object can have bodies beside its own (its shadow, a pixel world's chunks).
    std::unordered_map<EntityId, physics::BodyId> m_stoodOn;
    // The shadows each sinks through: one that would press it against something else gives way, until it's out of it (D-351).
    std::unordered_map<EntityId, std::vector<physics::BodyId>> m_sinking;
    bool isShadow(physics::BodyId body) const;
    void moveCharacters(Scene& scene);
    PhysicsSettings2D m_settings;
    std::vector<EntityId> entitiesNearestFirst(const std::vector<physics::BodyId>& bodies, math::vec2 center) const;
};

} // namespace ayana::scene
