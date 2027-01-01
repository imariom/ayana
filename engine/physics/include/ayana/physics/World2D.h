#pragma once

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/reflect/Annotations.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// 2D physics on Box2D v3, behind a small engine-owned API so the rest of
// the engine never includes Box2D headers.

namespace ayana::physics {

// Opaque body handle (a packed Box2D body id). 0 = no body.
struct BodyId {
    u64 value = 0;
    bool valid() const { return value != 0; }
    friend bool operator==(BodyId a, BodyId b) = default;
};

AYANA_ENUM()
enum class BodyType : u8 { Static, Kinematic, Dynamic };
const char* toString(BodyType type);

struct BodyDef {
    BodyType type = BodyType::Dynamic;
    math::vec2 position{};
    float angle = 0.0f;           // radians
    math::vec2 velocity{};
    float gravityScale = 1.0f;
    float linearDamping = 0.0f;
    float angularDamping = 0.0f;  // M3-G step 15
    bool fixedRotation = false;
    bool bullet = false;          // continuous collision against other moving bodies
    u64 userData = 0;             // returned by userData() and in events
};

// What a shape is there for (D-216): tile ground has outlines for bodies and boxes for queries.
enum class ShapeUse : u8 { All, Contacts, Queries };

struct ShapeDef {
    float density = 1.0f;
    float friction = 0.6f;
    float restitution = 0.0f;
    bool sensor = false;          // detects overlaps, no collision response
    bool oneWay = false;          // collides only with things landing on it from its up side (D-134)
    // Collision layers (D-041): the shape's layer bit and the layers it collides with.
    // Two shapes touch when each one's mask has the other's category.
    u16 category = 1;
    u16 mask = 0xFFFF;
    ShapeUse use = ShapeUse::All;
};

// Collision layers: 16, each with the mask of layers it collides with (symmetric).
inline constexpr int kLayerCount = 16;
using LayerMasks = std::array<u16, kLayerCount>;
inline LayerMasks allLayersCollide() {
    LayerMasks m;
    m.fill(0xFFFF);
    return m;
}

// How a query sees one-way shapes (D-134): as any other, not at all, or as something falling on them does.
enum class OneWay : u8 { Solid, Skip, FromAbove };

// What a ray or overlap query looks for.
struct QueryFilter {
    u16 layers = 0xFFFF;   // the layers it sees (bit n = layer n), whatever those layers collide with
    bool triggers = false; // also sensors (D-129: off by default)
    u64 ignore = 0;        // skip bodies with this userData (0 = none), e.g. the caster's own object
    BodyId ignoreBody;     // and this one
    std::span<const BodyId> ignoreBodies{}; // and these
    OneWay oneWay = OneWay::Solid; // FromAbove: shape casts and separations only
};

struct RayHit {
    BodyId body;
    math::vec2 point;
    math::vec2 normal;
    float fraction = 0.0f;
};

// A convex shape with rounded corners: a circle (one point), a capsule (two) or a box (four).
struct RoundShape {
    std::array<math::vec2, 4> points{};
    int count = 0;
    float radius = 0.0f;
};

// How far a shape is from another body's: below zero is how deep. The normal points to the asking shape.
struct Separation {
    BodyId body;
    math::vec2 normal;
    float distance = 0.0f;
};

// Overlap begin/end between a sensor and another body (from the last step()). However many shapes the two have, one
// begin when the first touch and one end when the last part (D-212); contacts too.
struct SensorEvent {
    BodyId sensor;
    BodyId visitor;
    bool begin = true;
};

// Joints (M3-G step 15, D-187). Opaque handle; 0 = none.
struct JointId {
    u64 value = 0;
    bool valid() const { return value != 0; }
    friend bool operator==(JointId a, JointId b) = default;
};

// Hinge: turns about one point (limits, motor). Distance: keeps a fixed length. Spring: pulls back to a length,
// springy. Rope: never further than a length, slack when closer.
AYANA_ENUM()
enum class JointKind : u8 { Hinge, Distance, Spring, Rope };

struct JointDef {
    JointKind kind = JointKind::Hinge;
    BodyId a;
    BodyId b;             // none: the joint holds `a` to a point in the world
    math::vec2 anchorA{}; // in a's local space
    math::vec2 anchorB{}; // in b's local space, or a world point without b
    float length = 1.0f;  // Distance and Spring: the rest length; Rope: the longest
    bool collideConnected = false;
    bool limit = false;   // Hinge: between lower and upper (radians, from where it started)
    float lowerAngle = 0.0f, upperAngle = 0.0f;
    bool motor = false;   // Hinge: turns at motorSpeed (radians a second) with up to maxMotorTorque
    float motorSpeed = 0.0f, maxMotorTorque = 0.0f;
    float hertz = 4.0f;   // Spring: stiffness, cycles a second
    float dampingRatio = 0.5f;
};

// A touching contact of a body (M3-G step 15): the other body, the contact point (the middle of the manifold's
// points) and the normal pointing from the other body toward this one (the way this one is pushed).
struct Contact {
    BodyId other;
    math::vec2 point;
    math::vec2 normal;
};

// Collision begin/end between two non-sensor bodies (from the last step()).
struct ContactEvent {
    BodyId a;
    BodyId b;
    bool begin = true;
};

class World2D {
public:
    static constexpr float kFixedStep = 1.0f / 60.0f;

    explicit World2D(math::vec2 gravity = {0.0f, -20.0f});
    ~World2D();
    World2D(const World2D&) = delete;
    World2D& operator=(const World2D&) = delete;

    BodyId createBody(const BodyDef& def);
    void destroyBody(BodyId body);
    usize bodyCount() const;

    // Shapes are in body-local coordinates.
    void addBox(BodyId body, math::vec2 halfExtents, math::vec2 offset, float angle, const ShapeDef& def);
    void addCircle(BodyId body, float radius, math::vec2 offset, const ShapeDef& def);
    void addCapsule(BodyId body, math::vec2 a, math::vec2 b, float radius, const ShapeDef& def);
    // Convex pieces as they are (convexPieces): a polygon with holes (D-461).
    bool addPieces(BodyId body, std::span<const std::vector<math::vec2>> pieces, const ShapeDef& def);
    // A polygon, convex or not (convexPieces). False, and no shape, when its outline can't be used.
    bool addPolygon(BodyId body, std::span<const math::vec2> outline, const ShapeDef& def);
    // A closed outline that bodies glide and roll along without catching on its corners (D-216). Only its right side is
    // solid, going from point to point: counter-clockwise around ground, clockwise around a hole in it. Queries don't see
    // it. False, with nothing added, when it has fewer than four points or two of them are closer than 0.01.
    bool addOutline(BodyId body, std::span<const math::vec2> loop, const ShapeDef& def);

    // Changes made while running (D-131), in place: contacts carry on, so no collision events start or end.
    // The body's type, gravity scale, damping, fixed rotation and bullet flag (not its pose or velocity).
    void setBodySettings(BodyId body, const BodyDef& def);
    // Every shape's density, friction, restitution and layer (not its sensor flag or geometry).
    void setShapeSettings(BodyId body, const ShapeDef& def);
    // Removes every shape (to add new ones; the body keeps its pose and velocity).
    void clearShapes(BodyId body);

    // Advances by `dt` seconds in fixed 1/60 s steps (the remainder carries over).
    // Events from all steps are collected. Returns the number of steps taken.
    // `before` and `after` run around each step (never inside Box2D's own step).
    int step(float dt, const std::function<void()>& before = {}, const std::function<void()>& after = {});
    // Moves a kinematic body to a pose over `seconds` by velocity, so what stands on it rides along (D-134).
    void moveTo(BodyId body, math::vec2 position, float angle, float seconds);
    // Zero linear and angular velocity.
    void halt(BodyId body);
    // Steps exactly once, for a caller with a clock of its own (scene::SimulationSystem). Events add up until
    // clearEvents(); step() calls it.
    void stepOnce();
    void clearEvents();

    math::vec2 position(BodyId body) const;
    float angle(BodyId body) const;
    math::vec2 velocity(BodyId body) const;
    void setVelocity(BodyId body, math::vec2 v);
    void applyImpulse(BodyId body, math::vec2 impulse);
    // Forces and turning (M3-G step 15): a force acts over the next step (call it every step to keep pushing); an
    // impulse changes the velocity at once. With a world `point`, off the center of mass, it also turns the body.
    void applyForce(BodyId body, math::vec2 force, std::optional<math::vec2> point = std::nullopt);
    void applyImpulseAt(BodyId body, math::vec2 impulse, math::vec2 point);
    void applyTorque(BodyId body, float torque);
    void applyAngularImpulse(BodyId body, float impulse);
    float angularVelocity(BodyId body) const; // radians a second, counter-clockwise
    void setAngularVelocity(BodyId body, float w);
    float mass(BodyId body) const;
    // The body's touching contacts now (with non-sensor shapes).
    std::vector<Contact> contacts(BodyId body) const;
    void setTransform(BodyId body, math::vec2 position, float angle);
    BodyType type(BodyId body) const;
    u64 userData(BodyId body) const;
    bool isValid(BodyId body) const;
    void wake(BodyId body); // no effect on static bodies

    std::optional<RayHit> raycast(math::vec2 from, math::vec2 to, const QueryFilter& filter = {}) const;
    // Bodies with a shape overlapping the circle / box (each body once, in no particular order).
    std::vector<BodyId> overlapCircle(math::vec2 center, float radius, const QueryFilter& filter = {}) const;
    std::vector<BodyId> overlapBox(math::vec2 center, math::vec2 halfExtents, float angle,
                                   const QueryFilter& filter = {}) const;
    // Shape casts (M3-G step 15): the first shape a circle or box moving from `from` to `to` would touch. As
    // raycast, a shape it starts inside is skipped.
    std::optional<RayHit> castCircle(math::vec2 from, math::vec2 to, float radius, const QueryFilter& filter = {}) const;
    std::optional<RayHit> castBox(math::vec2 from, math::vec2 to, math::vec2 halfExtents, float angle,
                                  const QueryFilter& filter = {}) const;

    std::optional<RayHit> castShape(math::vec2 from, math::vec2 move, const RoundShape& shape,
                                    const QueryFilter& filter = {}) const;
    // Every shape nearer than `within` to `shape` at `at`.
    std::vector<Separation> separations(math::vec2 at, const RoundShape& shape, float within, const QueryFilter& filter = {}) const;
    // How fast the body's point that's at `point` in the world moves.
    math::vec2 pointVelocity(BodyId body, math::vec2 point) const;

    // Joints (M3-G step 15). Destroying a body destroys its joints.
    JointId createJoint(const JointDef& def);
    void destroyJoint(JointId joint);
    bool isValid(JointId joint) const;
    float jointForce(JointId joint) const;    // what holds it together now (newtons): for breaking
    float hingeAngle(JointId joint) const;    // radians from where it started
    float jointLength(JointId joint) const;   // Distance, Spring, Rope: the anchors' distance now

    const std::vector<SensorEvent>& sensorEvents() const;
    const std::vector<ContactEvent>& contactEvents() const;

    math::vec2 gravity() const;
    void setGravity(math::vec2 g);
    int subSteps = 4;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace ayana::physics
