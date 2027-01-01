#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/TransformedShape.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/SoftBody/SoftBodyContactListener.h>
#include <Jolt/Physics/SoftBody/SoftBodyCreationSettings.h>
#include <Jolt/Physics/SoftBody/SoftBodyMotionProperties.h>
#include <Jolt/Physics/SoftBody/SoftBodySharedSettings.h>
#include <Jolt/RegisterTypes.h>

#include "ayana/assets/Import.h"
#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"
#include "ayana/render/Mesh.h"
#include "ayana/render/VirtualMesh.h"
#include "ayana/scene/ClothShape.h"
#include "ayana/scene/Fracture.h"
#include "ayana/scene/Physics3D.h"
#include "ayana/scene/Terrain3D.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace ayana::scene {

namespace {

using math::mat4;
using math::quat;
using math::vec3;

JPH::Vec3 jolt(vec3 v) { return {v.x, v.y, v.z}; }
JPH::Mat44 jolt(const mat4& m) {
    const auto c = [&](int i) { return JPH::Vec4(m.cols[i].x, m.cols[i].y, m.cols[i].z, m.cols[i].w); };
    return {c(0), c(1), c(2), c(3)};
}
JPH::Quat jolt(quat q) { return {q.x, q.y, q.z, q.w}; }
vec3 ours(JPH::Vec3Arg v) { return {v.GetX(), v.GetY(), v.GetZ()}; }
quat ours(JPH::QuatArg q) { return {q.GetX(), q.GetY(), q.GetZ(), q.GetW()}; }
bool finite(vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

#if defined(__clang__) || defined(__GNUC__)
__attribute__((format(printf, 1, 2)))
#endif
void trace(const char* format, ...) {
    char text[1024];
    va_list list;
    va_start(list, format);
    std::vsnprintf(text, sizeof(text), format, list);
    va_end(list);
    log::info("3D physics: {}", text);
}

// Jolt's setup for the whole program, made when the first world is.
void startJolt() {
    static const bool once = [] {
        JPH::RegisterDefaultAllocator();
        JPH::Trace = trace;
#ifdef JPH_ENABLE_ASSERTS
        JPH::AssertFailed = [](const char* what, const char* message, const char* file, JPH::uint line) {
            log::error("3D physics: {} ({}) at {}:{}", what, message ? message : "", file, line);
            return true; // stops in a debugger
        };
#endif
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
        return true;
    }();
    (void)once;
}

// --- Layers: an object's collision layer (0 to 15), and whether it can move ---

constexpr JPH::ObjectLayer kMoving = 16;
JPH::ObjectLayer objectLayer(i32 layer, bool moving) {
    return static_cast<JPH::ObjectLayer>(std::clamp(layer, 0, physics::kLayerCount - 1) | (moving ? kMoving : 0));
}
u16 layerBitOf(JPH::ObjectLayer l) { return static_cast<u16>(1u << (l & 15)); }

class BroadPhaseLayers final : public JPH::BroadPhaseLayerInterface {
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer l) const override { return JPH::BroadPhaseLayer(l & kMoving ? 1 : 0); }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer l) const override { return l == JPH::BroadPhaseLayer(0) ? "still" : "moving"; }
#endif
};
class StillDontMeet final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override { return (a & kMoving) || b == JPH::BroadPhaseLayer(1); }
};
class LayerPairs final : public JPH::ObjectLayerPairFilter {
public:
    physics::LayerMasks masks = physics::allLayersCollide();
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
        return ((a | b) & kMoving) && (masks[a & 15] >> (b & 15) & 1);
    }
};

// Joined bodies don't collide with each other, unless their joint says so (D-364). A body's group is its object.
class Apart final : public JPH::GroupFilter {
public:
    using Key = std::pair<u32, u32>; // the objects' numbers, the smaller one first
    static Key key(u32 a, u32 b) { return {std::min(a, b), std::max(a, b)}; }
    std::set<Key> pairs;
    bool CanCollide(const JPH::CollisionGroup& a, const JPH::CollisionGroup& b) const override {
        return pairs.empty() || !pairs.contains(key(a.GetGroupID(), b.GetGroupID()));
    }
};

// --- Contacts ---

// The pairs of bodies that touch. A pair can touch in several places (parts of a shape): it meets with the first and parts
// with the last. Jolt says a contact is over when both bodies fall asleep; they still touch, so the pair waits for them to wake.
class Contacts final : public JPH::ContactListener {
public:
    using Key = std::pair<u32, u32>; // the bodies' ids, the smaller one first
    struct Pair {
        u32 places = 0;
        bool resting = false;
        bool trigger = false, firstIsTrigger = false;
        EntityId a, b; // of the first and the second body
        vec3 point{}, normal{}; // pushes b away from a
    };
    std::map<Key, Pair> pairs; // sorted: the events' order is the same on every run
    std::vector<PhysicsEvent> events;
    std::vector<PhysicsEvent> between; // what happened since the last frame's steps: reported with the next ones
    // Hard hits (D-293): the bodies, where, how fast they met along the normal, and each one's velocity there.
    struct Hit {
        JPH::BodyID a, b;
        vec3 point{}, va{}, vb{};
        float speed = 0.0f;
    };
    std::vector<Hit> hits;

    void OnContactAdded(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold& m, JPH::ContactSettings&) override {
        const auto [it, isNew] = pairs.try_emplace(keyOf(a.GetID(), b.GetID()));
        Pair& p = it->second;
        if (isNew) {
            p.a = entity(a);
            p.b = entity(b);
            p.firstIsTrigger = a.IsSensor();
            p.trigger = a.IsSensor() || b.IsSensor();
            report(events, p, true);
        }
        p.resting = false;
        ++p.places;
        place(p, m);
        const JPH::RVec3 at = m.GetWorldSpaceContactPointOn1(0);
        const vec3 va = ours(a.GetPointVelocity(at)), vb = ours(b.GetPointVelocity(at));
        if (const float speed = std::abs(math::dot(va - vb, ours(m.mWorldSpaceNormal))); speed > 1.0f && hits.size() < 256)
            hits.push_back({a.GetID(), b.GetID(), ours(JPH::Vec3(at)), va, vb, speed});
    }
    void OnContactPersisted(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold& m, JPH::ContactSettings&) override {
        if (const auto it = pairs.find(keyOf(a.GetID(), b.GetID())); it != pairs.end()) place(it->second, m);
    }
    void OnContactRemoved(const JPH::SubShapeIDPair& s) override {
        if (const auto it = pairs.find(keyOf(s.GetBody1ID(), s.GetBody2ID())); it != pairs.end() && it->second.places > 0) --it->second.places;
    }

    // After a step: who parted?
    void settle(const JPH::BodyInterface& bodies) {
        std::erase_if(pairs, [&](auto& entry) {
            Pair& p = entry.second;
            if (p.places > 0) return false;
            const JPH::BodyID a(entry.first.first), b(entry.first.second);
            const bool there = bodies.IsAdded(a) && bodies.IsAdded(b);
            if (there && !bodies.IsActive(a) && !bodies.IsActive(b)) { // asleep, touching
                p.resting = true;
                return false;
            }
            report(events, p, false);
            return true;
        });
    }
    // A body is about to go: what it touched parts from it now.
    void forget(JPH::BodyID id) {
        std::erase_if(pairs, [&](auto& entry) {
            if (entry.first.first != id.GetIndexAndSequenceNumber() && entry.first.second != id.GetIndexAndSequenceNumber()) return false;
            report(between, entry.second, false);
            return true;
        });
    }

private:
    static Key keyOf(JPH::BodyID a, JPH::BodyID b) {
        return std::minmax(a.GetIndexAndSequenceNumber(), b.GetIndexAndSequenceNumber()); // Jolt sorts them this way already
    }
    static EntityId entity(const JPH::Body& b) {
        const u64 data = b.GetUserData();
        return {static_cast<u32>(data), static_cast<u32>(data >> 32)};
    }
    static void place(Pair& p, const JPH::ContactManifold& m) {
        p.point = ours(JPH::Vec3(m.GetWorldSpaceContactPointOn1(0)));
        p.normal = ours(m.mWorldSpaceNormal);
    }
    static void report(std::vector<PhysicsEvent>& events, const Pair& p, bool begins) {
        using Kind = PhysicsEvent::Kind;
        if (p.trigger) events.push_back({p.firstIsTrigger ? p.a : p.b, p.firstIsTrigger ? p.b : p.a, begins ? Kind::TriggerEnter : Kind::TriggerExit});
        else events.push_back({p.a, p.b, begins ? Kind::CollisionEnter : Kind::CollisionExit});
    }
};

// --- Queries ---

class QueryLayers final : public JPH::ObjectLayerFilter {
public:
    explicit QueryLayers(u16 mask) : m_mask(mask) {}
    bool ShouldCollide(JPH::ObjectLayer l) const override { return m_mask & layerBitOf(l); }

private:
    u16 m_mask;
};
class QueryBodies final : public JPH::BodyFilter {
public:
    QueryBodies(bool triggers, EntityId ignore) : m_triggers(triggers), m_ignore(ignore == kNoEntity ? 0 : ignore.bits()) {}
    bool ShouldCollideLocked(const JPH::Body& b) const override { return (m_triggers || !b.IsSensor()) && (m_ignore == 0 || b.GetUserData() != m_ignore); }

private:
    bool m_triggers;
    u64 m_ignore;
};

// What a character meets: its layers, without triggers and itself.
class CharacterLayers final : public JPH::ObjectLayerFilter {
public:
    explicit CharacterLayers(u16 mask) : m_mask(mask) {}
    bool ShouldCollide(JPH::ObjectLayer l) const override { return m_mask & layerBitOf(l); }

private:
    u16 m_mask;
};
// Bodies that fall against a character don't move it; platforms and doors do.
class CharacterTouch final : public JPH::CharacterContactListener {
public:
    const JPH::BodyInterface* bodies = nullptr;
    void OnContactAdded(const JPH::CharacterVirtual*, const JPH::CharacterContact& contact, JPH::CharacterContactSettings& settings) override {
        settings.mCanPushCharacter = bodies->GetMotionType(contact.mBodyB) != JPH::EMotionType::Dynamic;
    }
    void OnContactPersisted(const JPH::CharacterVirtual* c, const JPH::CharacterContact& contact, JPH::CharacterContactSettings& settings) override {
        OnContactAdded(c, contact, settings);
    }
};

// --- What components say ---

struct Pose {
    vec3 position{};
    quat rotation{};
};

struct Shape { // an object's collider, to see what changed
    bool there = false;
    Collider3D collider;
    std::string model, part; // of a Convex or Mesh one: its own, or the mesh the object shows
    render::MeshId primitive = render::MeshId::None;
    render::TerrainShape ground; // of a Terrain one, whose file is `model`
    vec3 scale{1, 1, 1};
};

bool near(float a, float b) { return std::abs(a - b) <= 1e-5f * std::max(1.0f, std::abs(a)); }
bool near(vec3 a, vec3 b) { return near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z); }
bool near(const Pose& a, const Pose& b) { return near(a.position, b.position) && math::nearlyEqualRotation(a.rotation, b.rotation); }

bool sameShape(const Shape& a, const Shape& b) {
    const Collider3D &x = a.collider, &y = b.collider;
    return a.there == b.there && (!a.there || (x.shape == y.shape && x.size == y.size && x.radius == y.radius && x.height == y.height &&
                                               x.offset == y.offset && x.sensor == y.sensor && a.model == b.model && a.part == b.part &&
                                               a.primitive == b.primitive && a.ground == b.ground && near(a.scale, b.scale)));
}
bool sameMaterial(const Collider3D& a, const Collider3D& b) {
    return a.friction == b.friction && a.restitution == b.restitution && a.material == b.material;
}
bool sameBody(const RigidBody3D& a, const RigidBody3D& b) {
    return a.type == b.type && a.mass == b.mass && a.gravityScale == b.gravityScale && a.linearDamping == b.linearDamping &&
           a.angularDamping == b.angularDamping && a.fixedRotation == b.fixedRotation && a.continuous == b.continuous &&
           a.lockX == b.lockX && a.lockY == b.lockY && a.lockZ == b.lockZ && a.lockTurnX == b.lockTurnX && a.lockTurnY == b.lockTurnY && a.lockTurnZ == b.lockTurnZ;
}
// Which ways it can go and turn (D-364).
JPH::EAllowedDOFs freeWays(const RigidBody3D& b) {
    using Ways = JPH::EAllowedDOFs;
    Ways out = Ways::None;
    for (const auto& [locked, way] : {std::pair{b.lockX, Ways::TranslationX}, {b.lockY, Ways::TranslationY}, {b.lockZ, Ways::TranslationZ}, {b.fixedRotation || b.lockTurnX, Ways::RotationX},
                                      {b.fixedRotation || b.lockTurnY, Ways::RotationY}, {b.fixedRotation || b.lockTurnZ, Ways::RotationZ}})
        if (!locked) out = out | way;
    return out;
}

// A world matrix in parts. The scale is negative along x when it mirrors.
void split(const mat4& w, Pose& pose, vec3& scale) {
    const vec3 x = w.cols[0].xyz(), y = w.cols[1].xyz(), z = w.cols[2].xyz();
    scale = {math::length(x), math::length(y), math::length(z)};
    if (math::dot(math::cross(x, y), z) < 0.0f) scale.x = -scale.x;
    pose.position = w.cols[3].xyz();
    pose.rotation = quat{};
    if (std::abs(scale.x) > 1e-9f && scale.y > 1e-9f && scale.z > 1e-9f) {
        const vec3 ux = x / scale.x, uz = math::normalize(math::cross(ux, y / scale.y)); // squared up: a turned parent's scale can skew them
        pose.rotation = math::normalize(quat::fromBasis(ux, math::cross(uz, ux), uz));
    }
}

class PhysicsSystem3D final : public Physics3D {
public:
    // --- Physics3D ---
    void start(Scene& scene, const PhysicsSettings3D& settings) override {
        stop(scene);
        m_settings = settings;
        m_grounds.init(settings.assets);
        m_running = true;
        syncActive(scene);
        if (m_world) log::info("3D physics started: {} bodies", m_bodies.size());
    }
    const PhysicsSettings3D& settings() const override { return m_settings; }
    bool running() const override { return m_running; }

    void stop(Scene& scene) override {
        resetClock();
        for (const EntityId id : scene.all()) // cloths hang as they're made again
            if (Cloth* c = scene.get<Cloth>(id)) c->points.clear(), c->mesh = nullptr;
        if (m_world) {
            for (const auto& [id, b] : m_bodies) destroy(b.body);
            for (const auto& [id, c] : m_cloths) destroy(c.body);
            for (const auto& [id, pieces] : m_pieces)
                for (const JPH::BodyID body : pieces) destroy(body);
        }
        m_pieces.clear();
        for (const EntityId id : scene.all()) // whole again, as it was made
            if (Breakable* br = scene.get<Breakable>(id)) {
                br->broken = false;
                br->state.clear();
            }
        m_joints.clear();
        m_knownJoints.clear();
        m_bodies.clear();
        m_cloths.clear();
        m_clothMeshes.clear();
        m_clothTouch.apart.clear();
        m_shapes.clear();
        m_targets.clear();
        m_moving.clear();
        m_gliding.clear();
        m_contacts = std::make_unique<Contacts>();
        m_world.reset();
        m_running = false;
    }

    void setGravity(vec3 gravity) override {
        if (!finite(gravity)) return;
        m_settings.gravity = gravity;
        if (!m_world) return;
        m_world->SetGravity(jolt(gravity));
        for (const auto& [id, b] : m_bodies)
            if (b.moves()) bodies().ActivateBody(b.body);
    }
    u16 layerBit(std::string_view name) const override {
        for (usize i = 0; i < m_settings.layerNames.size(); ++i)
            if (!name.empty() && m_settings.layerNames[i] == name) return static_cast<u16>(1u << i);
        return 0;
    }

    bool hasBody(EntityId id) const override {
        const Built* b = built(id);
        return b && b->hasBody;
    }
    vec3 velocity(const Scene& scene, EntityId id) const override {
        if (const CharacterController3D* c = characterOf(scene, id)) return c->velocity;
        return hasBody(id) ? ours(bodies().GetLinearVelocity(built(id)->body)) : vec3{};
    }
    void setVelocity(Scene& scene, EntityId id, vec3 v) override {
        if (!finite(v)) return;
        if (characterOf(scene, id)) {
            scene.get<CharacterController3D>(id)->velocity = v;
            return;
        }
        if (hasBody(id) && finite(v) && built(id)->moves()) bodies().SetLinearVelocity(built(id)->body, jolt(v));
    }
    vec3 angularVelocity(EntityId id) const override { return hasBody(id) ? ours(bodies().GetAngularVelocity(built(id)->body)) : vec3{}; }
    void setAngularVelocity(EntityId id, vec3 v) override {
        if (hasBody(id) && finite(v) && built(id)->moves()) bodies().SetAngularVelocity(built(id)->body, jolt(v));
    }
    void applyImpulse(EntityId id, vec3 impulse, std::optional<vec3> at) override {
        if (!dynamic(id) || !finite(impulse)) return;
        if (at && finite(*at)) bodies().AddImpulse(built(id)->body, jolt(impulse), jolt(*at));
        else bodies().AddImpulse(built(id)->body, jolt(impulse));
    }
    void applyForce(EntityId id, vec3 force, std::optional<vec3> at) override {
        if (!dynamic(id) || !finite(force)) return;
        if (at && finite(*at)) bodies().AddForce(built(id)->body, jolt(force), jolt(*at));
        else bodies().AddForce(built(id)->body, jolt(force));
    }
    void applyTorque(EntityId id, vec3 torque) override {
        if (dynamic(id) && finite(torque)) bodies().AddTorque(built(id)->body, jolt(torque));
    }
    float mass(EntityId id) const override {
        if (!dynamic(id)) return 0.0f;
        const JPH::BodyLockRead lock(m_world->GetBodyLockInterface(), built(id)->body);
        const float inverse = lock.Succeeded() ? lock.GetBody().GetMotionProperties()->GetInverseMassUnchecked() : 0.0f;
        return inverse > 0.0f ? 1.0f / inverse : 0.0f;
    }

    float jointAngle(EntityId id) const override {
        const auto it = m_joints.find(id);
        return it != m_joints.end() && it->second.from.kind == JointKind3D::Hinge ? static_cast<const JPH::HingeConstraint*>(it->second.joint.GetPtr())->GetCurrentAngle() : 0.0f;
    }
    float jointLength(EntityId id) const override {
        const auto it = m_joints.find(id);
        if (it == m_joints.end()) return 0.0f;
        const JPH::TwoBodyConstraint& j = *it->second.joint;
        if (it->second.from.kind == JointKind3D::Hinge) return 0.0f;
        if (it->second.from.kind == JointKind3D::Slider) return static_cast<const JPH::SliderConstraint&>(j).GetCurrentPosition();
        const auto end = [](const JPH::Body& body, const JPH::Mat44& held) { return body.GetCenterOfMassTransform() * held.GetTranslation(); };
        return (end(*j.GetBody1(), j.GetConstraintToBody1Matrix()) - end(*j.GetBody2(), j.GetConstraintToBody2Matrix())).Length();
    }

    std::optional<Hit> raycast(vec3 from, vec3 to, const Filter& f) const override {
        if (!m_world || !finite(from) || !finite(to)) return std::nullopt;
        const JPH::RRayCast ray(jolt(from), jolt(to - from));
        JPH::RayCastSettings settings;
        settings.mTreatConvexAsSolid = false; // from inside something, it looks for what's beyond it
        JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> hit;
        m_world->GetNarrowPhaseQuery().CastRay(ray, settings, hit, {}, QueryLayers(f.layers), QueryBodies(f.triggers, f.ignore));
        if (!hit.HadHit()) return std::nullopt;
        const JPH::RVec3 point = ray.GetPointOnRay(hit.mHit.mFraction);
        vec3 normal{0, 1, 0};
        if (const JPH::BodyLockRead lock(m_world->GetBodyLockInterface(), hit.mHit.mBodyID); lock.Succeeded())
            normal = ours(lock.GetBody().GetWorldSpaceSurfaceNormal(hit.mHit.mSubShapeID2, point));
        return Hit{entityOf(hit.mHit.mBodyID), ours(JPH::Vec3(point)), normal, hit.mHit.mFraction};
    }
    std::optional<Hit> castSphere(vec3 from, vec3 to, float radius, const Filter& f) const override {
        if (!m_world || !finite(from) || !finite(to) || !(radius > 0.0f) || !std::isfinite(radius)) return std::nullopt;
        const JPH::SphereShape sphere(radius);
        sphere.SetEmbedded();
        const JPH::RShapeCast cast(&sphere, JPH::Vec3::sReplicate(1.0f), JPH::RMat44::sTranslation(jolt(from)), jolt(to - from));
        JPH::ShapeCastSettings settings;
        settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
        JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> hit;
        m_world->GetNarrowPhaseQuery().CastShape(cast, settings, JPH::RVec3::sZero(), hit, {}, QueryLayers(f.layers), QueryBodies(f.triggers, f.ignore));
        if (!hit.HadHit()) return std::nullopt;
        const vec3 axis = ours(hit.mHit.mPenetrationAxis);
        const vec3 normal = math::length(axis) > 1e-9f ? math::normalize(axis) * -1.0f : vec3{0, 1, 0};
        return Hit{entityOf(hit.mHit.mBodyID2), ours(hit.mHit.mContactPointOn2), normal, hit.mHit.mFraction};
    }
    std::vector<EntityId> overlapSphere(vec3 center, float radius, const Filter& f) const override {
        if (!(radius > 0.0f) || !std::isfinite(radius)) return {};
        const JPH::SphereShape sphere(radius);
        sphere.SetEmbedded();
        return overlap(sphere, center, {}, f);
    }
    std::vector<EntityId> overlapBox(vec3 center, vec3 size, quat rotation, const Filter& f) const override {
        const vec3 half{std::abs(size.x) * 0.5f, std::abs(size.y) * 0.5f, std::abs(size.z) * 0.5f};
        if (!finite(half) || std::min({half.x, half.y, half.z}) <= 0.0f) return {};
        const JPH::BoxShape box(jolt(half), 0.0f);
        box.SetEmbedded();
        return overlap(box, center, math::normalize(rotation), f);
    }

    std::vector<Contact> contacts(EntityId id) const override {
        std::vector<Contact> out;
        for (const auto& [key, p] : m_contacts->pairs) {
            if (p.trigger) continue;
            if (p.a == id) out.push_back({p.b, p.point, p.normal * -1.0f});
            else if (p.b == id) out.push_back({p.a, p.point, p.normal});
        }
        return out;
    }

    std::vector<vec3> standingTriangles(const Scene&) const override {
        std::vector<vec3> out;
        if (!m_world) return out;
        constexpr int kMost = 256;
        std::array<JPH::Float3, kMost * 3> corners;
        for (const auto& [id, b] : m_bodies) {
            if (b.body.IsInvalid() || b.moves() || b.isCharacter || b.shape.collider.sensor) continue;
            const JPH::TransformedShape whole = bodies().GetTransformedShape(b.body);
            JPH::AllHitCollisionCollector<JPH::TransformedShapeCollector> parts; // a scaled or moved shape has others inside it
            whole.CollectTransformedShapes(whole.GetWorldSpaceBounds(), parts);
            for (const JPH::TransformedShape& shape : parts.mHits) {
                JPH::TransformedShape::GetTrianglesContext walk;
                shape.GetTrianglesStart(walk, shape.GetWorldSpaceBounds(), JPH::RVec3::sZero());
                while (const int n = shape.GetTrianglesNext(walk, kMost, corners.data()))
                    for (usize i = 0; i < static_cast<usize>(n) * 3; ++i) out.push_back({corners[i].x, corners[i].y, corners[i].z});
            }
        }
        return out;
    }

    // --- SimulationSystem ---
    void addEntity(Scene& scene, EntityId id) override {
        if (!m_running || !scene.exists(id) || m_bodies.contains(id)) return;
        build(scene, id);
    }
    void removeEntity(Scene&, EntityId id) override {
        const auto it = m_bodies.find(id);
        if (it == m_bodies.end()) return;
        destroy(it->second.body);
        m_bodies.erase(it);
        m_targets.erase(id);
        std::erase(m_moving, id);
        std::erase(m_gliding, id);
    }
    void rebuild(Scene& scene, EntityId id) override {
        if (!m_bodies.contains(id)) return;
        removeEntity(scene, id);
        addEntity(scene, id);
    }

    void syncTransform(const Scene& scene, EntityId id) override {
        Built* b = built(id);
        if (!b || b->body.IsInvalid()) return;
        Pose to;
        vec3 scale;
        split(scene.worldMatrix(id), to, scale);
        if (!finite(to.position)) return;
        // A kinematic body (a moving platform) goes there by velocity over the next steps, carrying what stands on it.
        // A big jump is a teleport: at that speed it would fling everything it touches.
        constexpr float kMaxGlide = 5.0f; // world units in one frame
        if (b->character) {
            // Turned by its script, as most are every frame: that doesn't interrupt how smoothly it moves.
            const bool moved = !near(to.position, b->pose.position);
            b->character->SetRotation(jolt(to.rotation));
            b->previous.rotation = to.rotation;
            if (moved) {
                b->character->SetPosition(jolt(to.position));
                b->previous = to;
                b->teleported = true;
            }
            bodies().SetPositionAndRotation(b->body, moved ? jolt(to.position) : bodies().GetPosition(b->body), jolt(to.rotation), JPH::EActivation::Activate);
        } else if (b->type() == physics::BodyType::Kinematic && b->hasBody && math::length(to.position - ours(JPH::Vec3(bodies().GetPosition(b->body)))) <= kMaxGlide) {
            m_targets[id] = to;
        } else {
            m_targets.erase(id);
            bodies().SetPositionAndRotation(b->body, jolt(to.position), jolt(to.rotation), b->moves() ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
            b->previous = to; // no blend from where it was
            for (const auto& [other, j] : m_joints)
                if (j.a == b->body || j.b == b->body) wake(j); // what hangs on it comes along
        }
        b->pose = to;
    }

    void syncActive(Scene& scene) override {
        if (!m_running) return;
        const auto byId = [](EntityId a, EntityId b) { return a.bits() < b.bits(); }; // a fixed order: runs stay repeatable
        std::vector<EntityId> ids;
        for (const auto& [id, b] : m_bodies) ids.push_back(id);
        std::ranges::sort(ids, byId);
        for (const EntityId id : ids)
            if (!scene.exists(id) || !scene.isActiveInHierarchy(id)) removeEntity(scene, id);
        ids.clear();
        scene.world().view<Collider3D>().each([&](EntityId id, Collider3D&) { ids.push_back(id); });
        scene.world().view<RigidBody3D>().each([&](EntityId id, RigidBody3D&) { ids.push_back(id); });
        scene.world().view<CharacterController3D>().each([&](EntityId id, CharacterController3D&) { ids.push_back(id); });
        for (const auto& [id, b] : m_bodies) ids.push_back(id); // whose components may be gone
        std::ranges::sort(ids, byId);
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        for (const EntityId id : ids)
            if (scene.isActiveInHierarchy(id)) sync(scene, id);
        syncJoints(scene); // once every body is made
    }

    void eachEvent(const std::function<void(const PhysicsEvent&)>& f) const override {
        const std::vector<PhysicsEvent> events = m_contacts->events; // what hears of one may change them
        for (const PhysicsEvent& e : events)
            if (m_bodies.contains(e.a) || m_bodies.contains(e.b)) f(e);
    }

private:
    struct Built {
        JPH::BodyID body; // invalid: something is wrong with the object, which was said
        bool hasBody = false;
        RigidBody3D from;
        Shape shape;
        i32 layer = 0;
        Pose pose;     // as the object had it last
        Pose previous; // the body's, before the last step
        bool skipped = false;
        bool isCharacter = false;
        JPH::Ref<JPH::CharacterVirtual> character; // it moves this, and its body follows
        bool teleported = false;                   // since the last step
        bool grounded = false;                     // after the last step
        physics::BodyType type() const { return hasBody ? from.type : physics::BodyType::Static; }
        bool moves() const { return type() != physics::BodyType::Static; }
    };

    const Built* built(EntityId id) const {
        const auto it = m_bodies.find(id);
        return it == m_bodies.end() ? nullptr : &it->second;
    }
    Built* built(EntityId id) { return const_cast<Built*>(std::as_const(*this).built(id)); }
    bool dynamic(EntityId id) const { return hasBody(id) && built(id)->type() == physics::BodyType::Dynamic; }
    JPH::BodyInterface& bodies() const { return m_world->GetBodyInterface(); }
    EntityId entityOf(JPH::BodyID id) const {
        const u64 data = bodies().GetUserData(id);
        return {static_cast<u32>(data), static_cast<u32>(data >> 32)};
    }

    void ensureWorld() { // with the first body: a 2D game has no use for it
        if (m_world) return;
        startJolt();
        if (!m_memory) m_memory = std::make_unique<JPH::TempAllocatorImplWithMallocFallback>(8 * 1024 * 1024);
        if (!m_jobs) m_jobs = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs); // one thread: the same every run
        m_pairs.masks = m_settings.layers;
        m_world = std::make_unique<JPH::PhysicsSystem>();
        m_apart = new Apart;
        m_world->Init(65536, 0, 65536, 16384, m_broadPhase, m_still, m_pairs);
        JPH::PhysicsSettings tuning;
        tuning.mPenetrationSlop = 0.005f; // how deep things may sink into each other: 2 cm, Jolt's own, shows
        m_world->SetPhysicsSettings(tuning);
        m_world->SetGravity(jolt(m_settings.gravity));
        m_world->SetContactListener(m_contacts.get());
        m_world->SetSoftBodyContactListener(&m_clothTouch);
    }
    void destroy(JPH::BodyID id) {
        if (id.IsInvalid()) return;
        std::erase_if(m_joints, [&](const auto& j) { // a joint goes before its bodies do
            const bool its = j.second.a == id || j.second.b == id;
            if (its) {
                wake(j.second); // what hung on it falls
                m_world->RemoveConstraint(j.second.joint);
            }
            return its;
        });
        m_contacts->forget(id);
        // What lay on it must notice.
        bodies().ActivateBodiesInAABox(bodies().GetTransformedShape(id).GetWorldSpaceBounds(), {}, {});
        bodies().RemoveBody(id);
        bodies().DestroyBody(id);
    }

    // The controller that moves an object, when there's a body for it.
    const CharacterController3D* characterOf(const Scene& scene, EntityId id) const {
        const Built* b = built(id);
        return b && b->character ? scene.get<CharacterController3D>(id) : nullptr;
    }

    Built describe(const Scene& scene, EntityId id) const {
        Built b;
        if (const RigidBody3D* rb = scene.get<RigidBody3D>(id); rb && rb->enabled) {
            b.hasBody = true;
            b.from = *rb;
        }
        if (const CharacterController3D* c = scene.get<CharacterController3D>(id); c && c->enabled) { // it's moved, not pushed
            b.isCharacter = b.hasBody = true;
            b.from.type = physics::BodyType::Kinematic;
        }
        split(scene.worldMatrix(id), b.pose, b.shape.scale);
        if (const Collider3D* c = scene.get<Collider3D>(id); c && c->enabled) {
            b.shape.there = true;
            b.shape.collider = *c;
            if (c->shape == ColliderShape3D::Convex || c->shape == ColliderShape3D::Mesh) {
                b.shape.model = c->model;
                b.shape.part = c->part;
                if (const MeshRenderer* mesh = scene.get<MeshRenderer>(id); mesh && c->model.empty()) {
                    b.shape.model = mesh->model;
                    b.shape.part = mesh->part;
                    if (mesh->model.empty()) b.shape.primitive = mesh->mesh;
                }
            }
            if (const Terrain3D* t = scene.get<Terrain3D>(id); t && c->shape == ColliderShape3D::Terrain) {
                b.shape.model = t->asset;
                b.shape.ground = terrainShape(*t);
            }
        }
        b.layer = scene.info(id).layer;
        return b;
    }

    // --- Shapes ---

    JPH::ShapeRefC meshShape(const Scene& scene, EntityId id, const Shape& s, bool convex) {
        const std::string key = s.model + "|" + s.part + "|" + std::to_string(static_cast<int>(s.primitive)) + (convex ? "|convex" : "|mesh");
        if (const auto it = m_shapes.find(key); it != m_shapes.end()) return it->second;
        JPH::VertexList points;
        JPH::IndexedTriangleList triangles;
        const auto add = [&](const auto& vertices, const auto& indices, const mat4& place) {
            const auto base = static_cast<JPH::uint32>(points.size());
            for (const auto& v : vertices) {
                const vec3 p = math::transformPoint(place, v.position);
                points.push_back({p.x, p.y, p.z});
            }
            for (usize i = 0; i + 2 < indices.size(); i += 3)
                triangles.push_back({base + static_cast<JPH::uint32>(indices[i]), base + static_cast<JPH::uint32>(indices[i + 1]), base + static_cast<JPH::uint32>(indices[i + 2]), 0});
        };
        if (s.primitive != render::MeshId::None) {
            const render::MeshData data = s.primitive == render::MeshId::Sphere ? render::makeSphere(0.5f, 16, 8) : render::shapeOf(s.primitive);
            add(data.vertices, data.indices, mat4::identity());
        } else if (!s.model.empty() && m_settings.assets) {
            std::string error = "it isn't in the project";
            const assets::AssetInfo* a = m_settings.assets->find(s.model);
            const auto form = s.part.empty() ? assets::ModelForm::Whole : assets::ModelForm::Parts;
            const std::optional<assets::ModelData> model =
                a ? assets::importModel(m_settings.assets->absolutePath(a->path), assets::ModelImport::from(a->settings), m_settings.assets->cacheFolder(), &error, form)
                  : std::nullopt;
            if (!model) log::warn("3D physics: '{}': the model {} of its collider can't be used: {}", scene.name(id), s.model, error);
            else
                for (const assets::ModelMesh& m : model->meshes)
                    if (s.part.empty() || model->nodes[static_cast<usize>(m.node)].name == s.part) add(m.vertices, m.indices, mat4::identity());
        }
        JPH::ShapeRefC& out = m_shapes[key]; // null when there's nothing to use
        if (points.empty()) return out;
        if (convex) {
            JPH::Array<JPH::Vec3> cloud;
            for (const JPH::Float3& p : points) cloud.push_back(JPH::Vec3(p));
            const auto made = JPH::ConvexHullShapeSettings(cloud).Create();
            if (made.IsValid()) out = made.Get();
        } else {
            const auto made = JPH::MeshShapeSettings(std::move(points), std::move(triangles)).Create();
            if (made.IsValid()) out = made.Get();
        }
        return out;
    }

    // A landscape's ground (D-367): its heights as they're drawn, square by square.
    JPH::ShapeRefC groundShape(const Shape& s) {
        const assets::TerrainData* t = m_grounds.get(s.model);
        if (!t) return nullptr;
        const u32 n = t->points(), side = (n + 7) / 8 * 8; // Jolt's come in blocks, so what's left over has nothing to stand on
        JPH::HeightFieldShapeSettings field;
        field.mSampleCount = side;
        field.mBlockSize = 4;
        field.mOffset = {-s.ground.size.x * 0.5f, s.ground.lowest, -s.ground.size.z * 0.5f};
        field.mScale = {s.ground.size.x / static_cast<float>(n - 1), s.ground.size.y, s.ground.size.z / static_cast<float>(n - 1)};
        field.mHeightSamples.resize(static_cast<usize>(side) * side, JPH::HeightFieldShapeConstants::cNoCollisionValue);
        for (u32 z = 0; z < n; ++z)
            for (u32 x = 0; x < n; ++x) field.mHeightSamples[static_cast<usize>(z) * side + x] = t->height(x, z);
        // Where there are holes and caves (D-468), squares are left out; a mesh has the caves and the ground around them.
        if (const std::vector<u8> out = assets::pointsLeftOut(*t); !out.empty())
            for (u32 z = 0; z < n; ++z)
                for (u32 x = 0; x < n; ++x)
                    if (out[static_cast<usize>(z) * n + x]) field.mHeightSamples[static_cast<usize>(z) * side + x] = JPH::HeightFieldShapeConstants::cNoCollisionValue;
        field.mBitsPerSample = std::clamp(field.CalculateBitsPerSampleForError(0.005f / s.ground.size.y), 8u, 16u); // half a centimeter
        const auto made = field.Create();
        if (!made.IsValid() || t->caves.empty()) return made.IsValid() ? made.Get() : JPH::ShapeRefC();
        JPH::StaticCompoundShapeSettings all;
        all.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), made.Get());
        for (u32 chunk = 0; chunk < t->chunks * t->chunks; ++chunk) {
            const assets::CaveMesh caves = assets::caveMesh(*t, s.ground.size, s.ground.lowest, chunk % t->chunks, chunk / t->chunks);
            if (caves.indices.empty()) continue;
            JPH::VertexList points;
            JPH::IndexedTriangleList triangles;
            for (const assets::CaveMesh::Corner& c : caves.corners) points.push_back({c.position.x, c.position.y, c.position.z});
            for (usize i = 0; i + 2 < caves.indices.size(); i += 3) triangles.push_back({caves.indices[i], caves.indices[i + 1], caves.indices[i + 2], 0});
            if (const auto mesh = JPH::MeshShapeSettings(std::move(points), std::move(triangles)).Create(); mesh.IsValid()) all.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), mesh.Get());
        }
        const auto both = all.Create();
        return both.IsValid() ? both.Get() : made.Get();
    }

    // The collider's shape at the object's scale, or null, having said why.
    JPH::ShapeRefC shapeOf(const Scene& scene, EntityId id, const Built& b) {
        const Collider3D& c = b.shape.collider;
        const vec3 s = b.shape.scale, size{std::abs(c.size.x * s.x), std::abs(c.size.y * s.y), std::abs(c.size.z * s.z)};
        const auto no = [&](const char* why) -> JPH::ShapeRefC {
            log::warn("3D physics: '{}': {}", scene.name(id), why);
            return nullptr;
        };
        constexpr float kTiny = 0.001f;
        JPH::ShapeRefC shape;
        switch (c.shape) {
        case ColliderShape3D::Box: {
            if (!finite(size) || std::min({size.x, size.y, size.z}) < kTiny) return no("its box collider has no size (check the collider's size and the object's scale)");
            const float rounding = std::min(0.05f, std::min({size.x, size.y, size.z}) * 0.1f);
            shape = new JPH::BoxShape(jolt(size * 0.5f), rounding);
            break;
        }
        case ColliderShape3D::Sphere: {
            const float r = c.radius * std::max({std::abs(s.x), s.y, s.z});
            if (!(r >= kTiny) || !std::isfinite(r)) return no("its sphere collider has no size (check its radius and the object's scale)");
            shape = new JPH::SphereShape(r);
            break;
        }
        case ColliderShape3D::Capsule: {
            const float r = c.radius * std::max(std::abs(s.x), s.z), up = std::max(0.0f, c.height * s.y * 0.5f - r); // the height is all of it
            if (!(r >= kTiny) || !std::isfinite(r) || !std::isfinite(up)) return no("its capsule collider has no size (check its radius and the object's scale)");
            if (up < kTiny) shape = new JPH::SphereShape(r);
            else shape = new JPH::CapsuleShape(up, r);
            break;
        }
        case ColliderShape3D::Terrain: {
            if (b.type() == physics::BodyType::Dynamic) return no("a Terrain collider can't be on a Dynamic body");
            if (!finite(s) || std::min({std::abs(s.x), s.y, s.z}) < kTiny) return no("its collider has no size (check the object's scale)");
            shape = groundShape(b.shape);
            if (!shape) return no("its Terrain collider has no ground: the object needs a Terrain with a Ground file");
            if (!near(s, vec3{1, 1, 1})) shape = new JPH::ScaledShape(shape, jolt(s));
            break;
        }
        case ColliderShape3D::Convex:
        case ColliderShape3D::Mesh: {
            bool convex = c.shape == ColliderShape3D::Convex;
            if (!convex && b.type() == physics::BodyType::Dynamic) { // triangles have no inside, so nothing to weigh or push out
                log::warn("3D physics: '{}': a Mesh collider can't be on a Dynamic body, so it's a Convex one", scene.name(id));
                convex = true;
            }
            if (!finite(s) || std::min({std::abs(s.x), s.y, s.z}) < kTiny) return no("its collider has no size (check the object's scale)");
            shape = meshShape(scene, id, b.shape, convex);
            if (!shape) return no("its Convex or Mesh collider has no mesh: give it a model, or the object a Mesh Renderer");
            if (!near(s, vec3{1, 1, 1})) {
                if (!shape->IsValidScale(jolt(s))) return no("its collider can't be scaled like this");
                shape = new JPH::ScaledShape(shape, jolt(s));
            }
            break;
        }
        }
        if (!finite(c.offset)) return no("its collider's offset isn't a number");
        if (c.offset != vec3{}) shape = new JPH::RotatedTranslatedShape(jolt(vec3{c.offset.x * s.x, c.offset.y * s.y, c.offset.z * s.z}), JPH::Quat::sIdentity(), shape);
        return shape;
    }

    struct Material {
        float friction, bounciness, density;
    };
    Material materialOf(const Built& b) const {
        const Collider3D& c = b.shape.collider;
        for (const assets::PhysicsMaterialSetting& m : m_settings.materials)
            if (!c.material.empty() && m.name == c.material) return {m.friction, m.bounciness, m.density};
        return {c.friction, c.restitution, c.density};
    }

    static JPH::EMotionType motionOf(physics::BodyType t) {
        return t == physics::BodyType::Dynamic ? JPH::EMotionType::Dynamic : t == physics::BodyType::Kinematic ? JPH::EMotionType::Kinematic : JPH::EMotionType::Static;
    }
    // Its mass and how that resists turning, from the shape, and the mass that's asked for, if one is.
    static JPH::MassProperties massOf(const Built& b, const Material& m, const JPH::Shape& shape) {
        JPH::MassProperties p = shape.GetMassProperties(); // at Jolt's density, 1000
        const bool solid = p.mMass > 0.0f && std::isfinite(p.mMass);
        if (!solid) { // no collider, or an empty one: as a ball
            p.mMass = 1.0f;
            p.mInertia = JPH::Mat44::sScale(0.4f);
        }
        const float wanted = b.from.mass > 0.0f ? b.from.mass : solid ? p.mMass / 1000.0f * std::max(m.density, 1e-4f) : 1.0f;
        p.ScaleToMass(std::clamp(wanted, 1e-4f, 1e8f));
        return p;
    }

    // --- Bodies ---

    void build(Scene& scene, EntityId id) {
        if (const Breakable* broken = scene.get<Breakable>(id); broken && broken->broken) return; // its pieces are bodies of their own (D-293)
        Built b = describe(scene, id);
        if (!b.hasBody && !b.shape.there) return;
        b.previous = b.pose;
        if (!finite(b.pose.position) || !finite(b.shape.scale)) {
            log::warn("3D physics: '{}' has a position, rotation or scale that isn't a number, so it gets no physics", scene.name(id));
            b.skipped = true;
            m_bodies[id] = b;
            return;
        }
        ensureWorld();
        JPH::ShapeRefC shape = b.shape.there ? shapeOf(scene, id, b) : JPH::ShapeRefC(new JPH::EmptyShape());
        if (!shape && !b.hasBody) { // nothing to collide with
            m_bodies[id] = b;
            return;
        }
        if (!shape) shape = new JPH::EmptyShape();
        const Material m = materialOf(b);
        JPH::BodyCreationSettings def(shape, jolt(b.pose.position), jolt(b.pose.rotation), motionOf(b.type()), objectLayer(b.layer, b.moves()));
        def.mUserData = id.bits();
        def.mCollisionGroup = JPH::CollisionGroup(m_apart, id.index, 0);
        def.mFriction = m.friction;
        def.mRestitution = m.bounciness;
        def.mIsSensor = b.shape.there && b.shape.collider.sensor;
        def.mEnhancedInternalEdgeRemoval = b.type() == physics::BodyType::Dynamic; // rolls over the seams between triangles
        if (b.hasBody) {
            def.mGravityFactor = b.from.gravityScale;
            def.mLinearDamping = std::max(0.0f, b.from.linearDamping);
            def.mAngularDamping = std::max(0.0f, b.from.angularDamping);
            def.mMotionQuality = b.from.continuous ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
            def.mAllowedDOFs = freeWays(b.from);
            if (def.mAllowedDOFs == JPH::EAllowedDOFs::None) { // nothing moves it, which Jolt has another kind of body for
                def.mAllowedDOFs = JPH::EAllowedDOFs::All;
                if (def.mMotionType == JPH::EMotionType::Dynamic) def.mMotionType = JPH::EMotionType::Kinematic;
            }
            def.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
            def.mMassPropertiesOverride = massOf(b, m, *shape);
        }
        b.body = bodies().CreateAndAddBody(def, b.moves() ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
        if (b.body.IsInvalid()) log::warn("3D physics: too many bodies; '{}' has none", scene.name(id));
        if (b.isCharacter && !b.body.IsInvalid()) {
            if (!b.shape.there || shape->MustBeStatic() || shape->GetLocalBounds().GetSize().IsNearZero())
                log::warn("3D physics: '{}' has a Character Controller 3D, which needs a Collider 3D that isn't a Mesh", scene.name(id));
            else b.character = makeCharacter(b, *shape, id);
        }
        m_bodies[id] = b;
    }

    JPH::Ref<JPH::CharacterVirtual> makeCharacter(const Built& b, const JPH::Shape& shape, EntityId id) {
        JPH::CharacterVirtualSettings def;
        def.mShape = &shape;
        def.mID = JPH::CharacterID(id.index); // a fixed one: runs stay repeatable
        def.mCharacterPadding = 0.01f;
        def.mMass = 20.0f; // how it weighs on what it stands on
        // It stands on what touches its lower end, not its sides: the lower ball of a capsule.
        const JPH::AABox box = shape.GetLocalBounds();
        const float round = std::min({box.GetExtent().GetX(), box.GetExtent().GetY(), box.GetExtent().GetZ()});
        def.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -(box.mMin.GetY() + shape.GetCenterOfMass().GetY() + round));
        JPH::Ref<JPH::CharacterVirtual> c = new JPH::CharacterVirtual(&def, jolt(b.pose.position), jolt(b.pose.rotation), id.bits(), m_world.get());
        m_touch.bodies = &m_world->GetBodyInterfaceNoLock();
        c->SetListener(&m_touch);
        return c;
    }

    // One step of every character: its script's velocity, gravity, and what's in the way. Its body goes there in the step, so
    // triggers and other bodies meet it on the way.
    void moveCharacters(Scene& scene) {
        for (auto& [id, b] : m_bodies) {
            CharacterController3D* c = b.character ? scene.get<CharacterController3D>(id) : nullptr;
            if (!c) continue;
            JPH::CharacterVirtual& body = *b.character;
            if (c->led) { // syncTransform has put it there
                b.grounded = c->onGround;
                bodies().MoveKinematic(b.body, body.GetPosition(), body.GetRotation(), kFixedStep);
                continue;
            }
            const CharacterLayers layers(m_settings.layers[static_cast<usize>(std::clamp(b.layer, 0, physics::kLayerCount - 1))]);
            const QueryBodies others(false, id);
            if (std::exchange(b.teleported, false)) body.RefreshContacts({}, layers, others, {}, *m_memory);
            body.SetMaxSlopeAngle(math::radians(std::clamp(c->maxSlope, 0.0f, 89.0f)));
            body.SetMaxStrength(std::max(0.0f, c->pushForce));
            body.UpdateGroundVelocity();

            vec3 v = finite(c->velocity) ? c->velocity : vec3{};
            const vec3 gravity = m_settings.gravity * c->gravityScale;
            const bool grounded = b.grounded && v.y <= 0.0f;
            const vec3 carried = grounded ? ours(body.GetGroundVelocity()) : vec3{}; // by what it stands on
            vec3 pressed{}; // on the ground, gravity only presses it there: pulling straight down, it would creep down a slope
            if (grounded) {
                v.y = 0.0f;
                pressed = c->groundNormal * (math::dot(gravity, c->groundNormal) * kFixedStep);
            } else {
                v += gravity * kFixedStep;
            }
            body.SetLinearVelocity(jolt(v + pressed + carried));

            JPH::CharacterVirtual::ExtendedUpdateSettings how;
            const float step = gravity.y < 0.0f ? std::max(0.0f, c->stepHeight) : 0.0f; // what flies doesn't climb
            how.mWalkStairsStepUp = {0.0f, step, 0.0f};
            how.mStickToFloorStepDown = {0.0f, grounded ? -step : 0.0f, 0.0f};
            const vec3 from = ours(JPH::Vec3(body.GetPosition()));
            body.ExtendedUpdate(kFixedStep, jolt(gravity), how, {}, layers, others, {}, *m_memory);
            const vec3 to = ours(JPH::Vec3(body.GetPosition()));

            const float steep = std::cos(math::radians(c->maxSlope));
            c->onGround = body.GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround && v.y <= 0.0f;
            c->groundNormal = c->onGround ? ours(body.GetGroundNormal()) : vec3{0.0f, 1.0f, 0.0f};
            c->ground = c->onGround ? entityOf(body.GetGroundBodyID()) : ecs::Entity{};
            if (!c->onGround && grounded && step > 0.0f) {
                // Its round end rolls over the edge of a step: that touches it steeply, but the ground is right there.
                const JPH::AABox box = body.GetShape()->GetWorldSpaceBounds(body.GetCenterOfMassTransform(), JPH::Vec3::sReplicate(1.0f));
                const vec3 middle = ours(box.GetCenter());
                const auto under = raycast(middle, {middle.x, box.mMin.GetY() - step - 0.02f, middle.z}, {m_settings.layers[static_cast<usize>(std::clamp(b.layer, 0, physics::kLayerCount - 1))], false, id});
                if (under && under->normal.y >= steep) {
                    c->onGround = true;
                    c->groundNormal = under->normal;
                    c->ground = under->entity;
                }
            }
            b.grounded = c->onGround;
            c->onCeiling = c->onWall = false;
            for (const JPH::CharacterContact& hit : body.GetActiveContacts()) {
                if (!hit.mHadCollision) continue;
                const vec3 n = ours(hit.mSurfaceNormal);
                if (n.y < -0.5f && v.y > 0.0f) c->onCeiling = true;
                if (n.y >= steep || n.y < -0.5f) continue;
                const vec3 flat{n.x, 0.0f, n.z};
                if (math::length(flat) < 1e-4f) continue;
                const vec3 side = math::normalize(flat);
                if (const float into = math::dot(v, side); into < -1e-3f) { // a wall takes away what went into it
                    v = v - side * into;
                    c->onWall = true;
                }
            }
            if (c->onGround || c->onCeiling) v.y = 0.0f;
            else if (v.y < 0.0f) v.y = std::max(v.y, std::min((to.y - from.y) / kFixedStep, 0.0f)); // slower than falling: it slides
            c->velocity = v;
            bodies().MoveKinematic(b.body, jolt(to), body.GetRotation(), kFixedStep);
        }
    }

    // Makes an object's body match its components and place, if anything but physics changed them.
    void sync(Scene& scene, EntityId id) {
        const auto it = m_bodies.find(id);
        if (it == m_bodies.end()) return build(scene, id);
        Built& was = it->second;
        Built now = describe(scene, id);
        if (!now.hasBody && !now.shape.there) return removeEntity(scene, id);
        const bool usable = finite(now.pose.position) && finite(now.shape.scale);
        if (was.skipped && !usable) return;
        if (was.skipped || !usable || now.hasBody != was.hasBody || now.isCharacter != was.isCharacter || !sameShape(now.shape, was.shape) || now.layer != was.layer ||
            (now.hasBody && !sameBody(now.from, was.from)) || (now.shape.there && now.shape.collider.density != was.shape.collider.density)) {
            const bool keep = was.moves() && now.moves() && !was.body.IsInvalid();
            const JPH::Vec3 v = keep ? bodies().GetLinearVelocity(was.body) : JPH::Vec3::sZero(), w = keep ? bodies().GetAngularVelocity(was.body) : JPH::Vec3::sZero();
            removeEntity(scene, id);
            build(scene, id);
            if (const Built* made = built(id); keep && made && !made->body.IsInvalid()) bodies().SetLinearAndAngularVelocity(made->body, v, w);
            return;
        }
        was.from = now.from; // Interpolate
        if (now.shape.there && !sameMaterial(now.shape.collider, was.shape.collider)) {
            was.shape.collider = now.shape.collider;
            if (!was.body.IsInvalid()) {
                const Material m = materialOf(was);
                bodies().SetFriction(was.body, m.friction);
                bodies().SetRestitution(was.body, m.bounciness);
            }
        }
        if (!near(now.pose, was.pose)) syncTransform(scene, id);
    }

    // --- Steps ---

    void beginFrame(Scene& scene, int steps) override {
        m_contacts->events = std::exchange(m_contacts->between, {});
        if (!m_world) return;
        // Steps start from where the bodies really are, not last frame's blend.
        if (m_settings.interpolate) writePoses(scene);
        m_stepsLeft = steps;
        if (steps > 0) m_gliding = std::exchange(m_moving, {});
    }
    void beginStep(Scene&) override {
        if (!m_world) return;
        for (auto& [id, b] : m_bodies)
            if (b.moves() && !b.body.IsInvalid()) b.previous = poseOf(b.body); // before the fixed update: a teleport in it has no blend
    }
    void stepOnce(Scene& scene) override {
        if (!m_world && scene.world().count<Cloth>() > 0) ensureWorld(); // a cloth is a body of its own (D-292)
        if (!m_world) return;
        AYANA_PROFILE_SCOPE_IN(Physics, "Physics 3D");
        for (const EntityId id : m_gliding) // last frame's that weren't moved again stop
            if (const Built* b = built(id); b && !b->body.IsInvalid() && !m_targets.contains(id))
                bodies().SetLinearAndAngularVelocity(b->body, JPH::Vec3::sZero(), JPH::Vec3::sZero());
        m_gliding.clear();
        for (const auto& [id, to] : m_targets) {
            // Spread over this frame's remaining steps, so a platform keeps an even speed.
            if (const Built* b = built(id); b && !b->body.IsInvalid())
                bodies().MoveKinematic(b->body, jolt(to.position), jolt(to.rotation), static_cast<float>(std::max(m_stepsLeft, 1)) * kFixedStep);
            m_moving.push_back(id);
        }
        m_targets.clear();
        moveCharacters(scene); // after the platforms know where they're going
        moveCloths(scene);
        --m_stepsLeft;
        m_world->Update(kFixedStep, 1, m_memory.get(), m_jobs.get());
        m_contacts->settle(bodies());
        breakJoints(scene); // pulled too hard in this step
        writePoses(scene);
        readCloths(scene);
        tearCloths(scene);
        breakFromHits(scene);
        readPieces(scene);
    }
    void endFrame(Scene& scene, float fraction) override {
        if (!m_world) return;
        writePoses(scene); // also on frames too short for a step: the bodies stay in charge of their objects
        if (!m_settings.interpolate) return;
        for (const EntityId id : movingOnes(scene)) {
            Built& b = *built(id);
            if (!b.from.interpolate || std::ranges::find(m_moving, id) != m_moving.end()) continue; // moved by a script every frame already
            const Pose now = poseOf(b.body);
            place(scene, id, b, {b.previous.position + (now.position - b.previous.position) * fraction, math::slerp(b.previous.rotation, now.rotation, fraction)});
        }
    }

    Pose poseOf(JPH::BodyID id) const {
        JPH::RVec3 p;
        JPH::Quat q;
        bodies().GetPositionAndRotation(id, p, q);
        return {ours(JPH::Vec3(p)), ours(q)};
    }
    // In display order (parents first), so a child sees its parent's new place.
    std::vector<EntityId> movingOnes(const Scene& scene) const {
        std::vector<EntityId> out;
        if (std::ranges::any_of(m_bodies, [](const auto& b) { return b.second.moves(); }))
            for (const EntityId id : scene.all())
                if (const Built* b = built(id); b && b->moves() && !b->body.IsInvalid()) out.push_back(id);
        return out;
    }
    void writePoses(Scene& scene) {
        for (const EntityId id : movingOnes(scene))
            if (!m_targets.contains(id)) place(scene, id, *built(id), poseOf(built(id)->body)); // else a script says where it's going
    }
    // Puts an object somewhere in the world, whatever it's under, and remembers where that is.
    static void place(Scene& scene, EntityId id, Built& b, const Pose& pose) {
        const EntityId parent = scene.parent(id);
        const vec3 local = parent == kNoEntity ? pose.position : math::transformPoint(math::inverse(scene.worldMatrix(parent)), pose.position);
        if (!finite(local)) return; // under something scaled to nothing
        scene.transform(id).position = local;
        scene.setWorldRotation(id, pose.rotation);
        vec3 scale;
        split(scene.worldMatrix(id), b.pose, scale);
    }

    std::vector<EntityId> overlap(const JPH::Shape& shape, vec3 center, quat rotation, const Filter& f) const {
        if (!m_world || !finite(center)) return {};
        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> hits;
        m_world->GetNarrowPhaseQuery().CollideShape(&shape, JPH::Vec3::sReplicate(1.0f), JPH::RMat44::sRotationTranslation(jolt(rotation), jolt(center)), {},
                                                    JPH::RVec3::sZero(), hits, {}, QueryLayers(f.layers), QueryBodies(f.triggers, f.ignore));
        std::vector<std::pair<float, EntityId>> found;
        for (const JPH::CollideShapeResult& h : hits.mHits) {
            const EntityId id = entityOf(h.mBodyID2);
            if (std::ranges::find(found, id, &std::pair<float, EntityId>::second) != found.end()) continue;
            found.emplace_back(math::length(ours(JPH::Vec3(bodies().GetPosition(h.mBodyID2))) - center), id);
        }
        std::ranges::sort(found, [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second.bits() < b.second.bits(); });
        std::vector<EntityId> out;
        for (const auto& [distance, id] : found) out.push_back(id);
        return out;
    }

    PhysicsSettings3D m_settings;
    Grounds m_grounds; // landscapes (D-367)
    bool m_running = false;
    BroadPhaseLayers m_broadPhase;
    StillDontMeet m_still;
    LayerPairs m_pairs;
    CharacterTouch m_touch;
    std::unique_ptr<JPH::TempAllocator> m_memory;
    std::unique_ptr<JPH::JobSystem> m_jobs;
    std::unique_ptr<Contacts> m_contacts = std::make_unique<Contacts>();
    std::unique_ptr<JPH::PhysicsSystem> m_world;
    std::map<EntityId, Built, decltype([](EntityId a, EntityId b) { return a.bits() < b.bits(); })> m_bodies;
    std::unordered_map<std::string, JPH::ShapeRefC> m_shapes; // of models, unscaled
    std::map<EntityId, Pose, decltype([](EntityId a, EntityId b) { return a.bits() < b.bits(); })> m_targets; // kinematic bodies on their way
    std::vector<EntityId> m_moving, m_gliding;
    int m_stepsLeft = 0;

    // --- Joints (TODO 5.13, D-364) ---
    struct BuiltJoint {
        JPH::Ref<JPH::TwoBodyConstraint> joint;
        JPH::BodyID a, b; // this object's body, and the other's: invalid for a place in the world
        Joint3D from;
    };
    std::map<EntityId, BuiltJoint, decltype([](EntityId a, EntityId b) { return a.bits() < b.bits(); })> m_joints;
    std::unordered_set<EntityId> m_knownJoints; // that were made, or of which it was said why they can't be
    JPH::Ref<Apart> m_apart; // with the world: Jolt has to be started first

    // What a joint is made with: anything else can change while it's there, and it goes on from where it is.
    static bool sameMaking(const Joint3D& a, const Joint3D& b) {
        return a.kind == b.kind && a.connected == b.connected && a.anchor == b.anchor && a.axis == b.axis && a.autoConnect == b.autoConnect && a.connectedAnchor == b.connectedAnchor &&
               a.autoLength == b.autoLength && (a.kind != JointKind3D::Ball || a.useLimits == b.useLimits);
    }
    static bool sameTuning(const Joint3D& a, const Joint3D& b) {
        return a.length == b.length && a.useLimits == b.useLimits && a.lowerAngle == b.lowerAngle && a.upperAngle == b.upperAngle && a.lowerMove == b.lowerMove && a.upperMove == b.upperMove &&
               a.useMotor == b.useMotor && a.motorSpeed == b.motorSpeed && a.maxMotorForce == b.maxMotorForce && a.springBack == b.springBack && a.frequency == b.frequency && a.dampingRatio == b.dampingRatio;
    }

    static void tune(JPH::TwoBodyConstraint& joint, const Joint3D& c) {
        const JPH::SpringSettings spring(JPH::ESpringMode::FrequencyAndDamping, std::max(c.frequency, 0.0f), std::max(c.dampingRatio, 0.0f));
        const float force = std::max(c.maxMotorForce, 0.0f);
        // A motor that turns or moves on, or one that pulls back to the start as a spring.
        const auto drive = [&](auto& j) {
            JPH::MotorSettings& motor = j.GetMotorSettings();
            const bool back = !c.useMotor && c.springBack && c.frequency > 0.0f;
            if (back) motor.mSpringSettings = spring;
            motor.SetForceLimit(back ? FLT_MAX : force);
            motor.SetTorqueLimit(back ? FLT_MAX : force);
            j.SetMotorState(c.useMotor ? JPH::EMotorState::Velocity : back ? JPH::EMotorState::Position : JPH::EMotorState::Off);
        };
        switch (c.kind) {
        case JointKind3D::Hinge: {
            auto& j = static_cast<JPH::HingeConstraint&>(joint);
            if (c.useLimits) j.SetLimits(math::radians(std::clamp(c.lowerAngle, -180.0f, 0.0f)), math::radians(std::clamp(c.upperAngle, 0.0f, 180.0f)));
            else j.SetLimits(-JPH::JPH_PI, JPH::JPH_PI);
            drive(j);
            j.SetTargetAngularVelocity(math::radians(c.motorSpeed));
            break;
        }
        case JointKind3D::Slider: {
            auto& j = static_cast<JPH::SliderConstraint&>(joint);
            if (c.useLimits) j.SetLimits(std::min(c.lowerMove, 0.0f), std::max(c.upperMove, 0.0f));
            else j.SetLimits(-FLT_MAX, FLT_MAX);
            drive(j);
            j.SetTargetVelocity(c.motorSpeed);
            break;
        }
        case JointKind3D::Ball:
            if (c.useLimits) {
                auto& j = static_cast<JPH::SwingTwistConstraint&>(joint);
                const float lean = math::radians(std::clamp(c.upperAngle, 0.0f, 180.0f));
                j.SetNormalHalfConeAngle(lean);
                j.SetPlaneHalfConeAngle(lean);
            }
            break;
        case JointKind3D::Distance:
        case JointKind3D::Spring:
        case JointKind3D::Rope: {
            auto& j = static_cast<JPH::DistanceConstraint&>(joint);
            if (!c.autoLength) j.SetDistance(c.kind == JointKind3D::Rope ? 0.0f : std::max(c.length, 0.0f), std::max(c.length, 0.0f));
            if (c.kind == JointKind3D::Spring) j.SetLimitsSpringSettings(spring);
            break;
        }
        case JointKind3D::Fixed: break;
        }
    }

    // Null when its numbers are no use.
    JPH::Ref<JPH::TwoBodyConstraint> makeJoint(const Joint3D& c, const Built& a, const Built* b) {
        // Where the bodies are, which isn't where the objects are drawn between two steps.
        const auto in = [&](const Built& o, vec3 p) {
            const Pose at = poseOf(o.body);
            return at.position + math::rotate(at.rotation, p * o.shape.scale);
        };
        const bool length = c.kind == JointKind3D::Distance || c.kind == JointKind3D::Spring || c.kind == JointKind3D::Rope;
        const vec3 mine = in(a, c.anchor), other = c.autoConnect && !length ? mine : b ? in(*b, c.connectedAnchor) : mine + c.connectedAnchor;
        vec3 axis = c.axis;
        if (!finite(mine) || !finite(other) || !finite(axis)) return nullptr;
        axis = math::rotate(poseOf(a.body).rotation, math::length(axis) > 1e-6f ? math::normalize(axis) : vec3{0, 1, 0});
        const JPH::Vec3 along = jolt(axis).Normalized(), across = along.GetNormalizedPerpendicular();
        const JPH::BodyID one = b ? b->body : JPH::BodyID();
        const auto make = [&](JPH::TwoBodyConstraintSettings& settings) { // the other one first: angles and ways are this object's, seen from it
            JPH::Ref<JPH::TwoBodyConstraint> joint = bodies().CreateConstraint(&settings, one, a.body);
            if (joint) tune(*joint, c);
            return joint;
        };
        const auto points = [&](auto& s) {
            s.mPoint1 = jolt(other);
            s.mPoint2 = jolt(mine);
        };
        switch (c.kind) {
        case JointKind3D::Fixed: {
            JPH::FixedConstraintSettings s;
            points(s);
            return make(s);
        }
        case JointKind3D::Ball: {
            if (c.useLimits) {
                JPH::SwingTwistConstraintSettings s;
                s.mPosition1 = jolt(other);
                s.mPosition2 = jolt(mine);
                s.mTwistAxis1 = s.mTwistAxis2 = along;
                s.mPlaneAxis1 = s.mPlaneAxis2 = across;
                s.mTwistMinAngle = -JPH::JPH_PI;
                s.mTwistMaxAngle = JPH::JPH_PI;
                return make(s);
            }
            JPH::PointConstraintSettings s;
            points(s);
            return make(s);
        }
        case JointKind3D::Hinge: {
            JPH::HingeConstraintSettings s;
            points(s);
            s.mHingeAxis1 = s.mHingeAxis2 = along;
            s.mNormalAxis1 = s.mNormalAxis2 = across;
            return make(s);
        }
        case JointKind3D::Slider: {
            JPH::SliderConstraintSettings s;
            points(s);
            s.SetSliderAxis(along);
            return make(s);
        }
        case JointKind3D::Distance:
        case JointKind3D::Spring:
        case JointKind3D::Rope: {
            JPH::DistanceConstraintSettings s;
            points(s);
            const float apart = c.autoLength ? math::length(other - mine) : std::max(c.length, 0.0f);
            s.mMinDistance = c.kind == JointKind3D::Rope ? 0.0f : apart;
            s.mMaxDistance = apart;
            return make(s);
        }
        }
        return nullptr;
    }

    void wake(const BuiltJoint& j) {
        for (const JPH::BodyID body : {j.a, j.b})
            if (!body.IsInvalid() && bodies().GetMotionType(body) != JPH::EMotionType::Static) bodies().ActivateBody(body);
    }
    void dropJoint(EntityId id) {
        const auto it = m_joints.find(id);
        if (it == m_joints.end()) return;
        wake(it->second);
        m_world->RemoveConstraint(it->second.joint);
        m_joints.erase(it);
    }

    // Makes the joints match their components.
    void syncJoints(Scene& scene) {
        std::vector<EntityId> ids;
        for (const auto& [id, j] : m_joints)
            if (const Joint3D* c = scene.exists(id) ? scene.get<Joint3D>(id) : nullptr; !c || !c->enabled || !scene.isActiveInHierarchy(id)) ids.push_back(id);
        for (const EntityId id : ids) dropJoint(id);
        ids.clear();
        scene.world().view<Joint3D>().each([&](EntityId id, Joint3D& c) {
            if (c.enabled && scene.isActiveInHierarchy(id)) ids.push_back(id);
        });
        std::ranges::sort(ids, [](EntityId a, EntityId b) { return a.bits() < b.bits(); });
        for (const EntityId id : ids) {
            const Joint3D& c = *scene.get<Joint3D>(id);
            const bool wantsOther = c.connected != ecs::Entity{};
            const Built* a = built(id);
            const Built* b = wantsOther ? built(c.connected) : nullptr;
            const char* wrong = !a || a->body.IsInvalid()                        ? "it has no Rigidbody 3D or Collider 3D"
                                : wantsOther && (!b || b->body.IsInvalid())      ? "the object it's connected to has no Rigidbody 3D or Collider 3D"
                                : c.connected == id                              ? "it's connected to itself"
                                : !dynamic(id) && !(b && dynamic(c.connected))   ? "neither of the two objects has a Dynamic Rigidbody 3D, so there's nothing to hold"
                                                                                 : nullptr;
            const auto it = m_joints.find(id);
            if (!wrong && it != m_joints.end() && it->second.a == a->body && it->second.b == (b ? b->body : JPH::BodyID()) && sameMaking(it->second.from, c)) {
                if (!sameTuning(it->second.from, c)) {
                    tune(*it->second.joint, c);
                    wake(it->second);
                }
                it->second.from = c;
                continue;
            }
            dropJoint(id);
            BuiltJoint made{nullptr, {}, {}, c};
            if (!wrong) {
                made.joint = makeJoint(c, *a, b);
                made.a = a->body;
                if (b) made.b = b->body;
                if (!made.joint) wrong = "one of its numbers isn't one";
            }
            if (m_knownJoints.insert(id).second && wrong) log::warn("3D physics: the Joint 3D of '{}' does nothing: {}", scene.name(id), wrong); // not when it held, and the other is gone
            if (wrong) continue;
            m_world->AddConstraint(made.joint);
            wake(made);
            m_joints[id] = std::move(made);
        }
        partJoined();
    }

    // Which bodies don't meet, being joined.
    void partJoined() {
        std::set<Apart::Key> pairs;
        for (const auto& [id, j] : m_joints)
            if (!j.from.collideConnected && j.from.connected != ecs::Entity{}) pairs.insert(Apart::key(id.index, j.from.connected.index));
        if (!m_apart || pairs == m_apart->pairs) return;
        m_apart->pairs = std::move(pairs);
        for (const auto& [id, b] : m_bodies)
            if (!b.body.IsInvalid()) bodies().InvalidateContactCache(b.body); // those that touched already are looked at anew
    }

    // After a step: joints that were pulled harder than they hold.
    void breakJoints(Scene& scene) {
        std::vector<EntityId> broken;
        for (const auto& [id, j] : m_joints) {
            const Joint3D* c = scene.exists(id) ? scene.get<Joint3D>(id) : nullptr;
            if (!c || c->breakForce <= 0.0f) continue;
            const JPH::TwoBodyConstraint& joint = *j.joint;
            float pull = 0.0f; // the step's impulse
            switch (joint.GetSubType()) {
            case JPH::EConstraintSubType::Fixed: pull = static_cast<const JPH::FixedConstraint&>(joint).GetTotalLambdaPosition().Length(); break;
            case JPH::EConstraintSubType::Point: pull = static_cast<const JPH::PointConstraint&>(joint).GetTotalLambdaPosition().Length(); break;
            case JPH::EConstraintSubType::SwingTwist: pull = static_cast<const JPH::SwingTwistConstraint&>(joint).GetTotalLambdaPosition().Length(); break;
            case JPH::EConstraintSubType::Hinge: pull = static_cast<const JPH::HingeConstraint&>(joint).GetTotalLambdaPosition().Length(); break;
            case JPH::EConstraintSubType::Distance: pull = std::abs(static_cast<const JPH::DistanceConstraint&>(joint).GetTotalLambdaPosition()); break;
            case JPH::EConstraintSubType::Slider: {
                const auto& s = static_cast<const JPH::SliderConstraint&>(joint);
                const float end = s.GetTotalLambdaPositionLimits(), u = s.GetTotalLambdaPosition()[0], v = s.GetTotalLambdaPosition()[1];
                pull = std::sqrt(end * end + u * u + v * v);
                break;
            }
            default: break;
            }
            if (pull / kFixedStep > c->breakForce) broken.push_back(id);
        }
        for (const EntityId id : broken) {
            dropJoint(id);
            scene.get<Joint3D>(id)->enabled = false; // as the Inspector shows, and scripts see
        }
        if (!broken.empty()) partJoined();
    }

    // --- Destruction (TODO 4.18, D-293): a Breakable's pieces, each a body of its own once it's broken ---
    std::map<EntityId, std::vector<JPH::BodyID>, decltype([](EntityId a, EntityId b) { return a.bits() < b.bits(); })> m_pieces;
    std::map<std::string, std::shared_ptr<const Fracture>> m_fractures; // by what was cut, its scale, and how

    // The points of what the object shows, in its own space at its scale: what's cut.
    std::vector<vec3> pointsOf(Scene& scene, EntityId id, vec3 scale) {
        std::vector<vec3> out;
        const MeshRenderer* mr = scene.get<MeshRenderer>(id);
        const auto add = [&](const auto& vertices) {
            for (const auto& v : vertices) out.push_back(v.position * scale);
        };
        if (!mr || mr->model.empty()) {
            const render::MeshId mesh = mr ? mr->mesh : render::MeshId::Cube;
            const render::MeshData data = mesh == render::MeshId::Sphere ? render::makeSphere(0.5f, 16, 8) : render::shapeOf(mesh == render::MeshId::None ? render::MeshId::Cube : mesh);
            add(data.vertices);
        } else if (m_settings.assets) {
            std::string error = "it isn't in the project";
            const assets::AssetInfo* a = m_settings.assets->find(mr->model);
            const std::optional<assets::ModelData> model =
                a ? assets::importModel(m_settings.assets->absolutePath(a->path), assets::ModelImport::from(a->settings), m_settings.assets->cacheFolder(), &error, assets::ModelForm::Whole)
                  : std::nullopt;
            if (!model) log::warn("3D physics: '{}' can't be broken: its model {} can't be read: {}", scene.name(id), mr->model, error);
            else
                for (const assets::ModelMesh& m : model->meshes) add(m.vertices);
        }
        return out;
    }

    std::shared_ptr<const Fracture> fractureOf(Scene& scene, EntityId id, const Breakable& br, vec3 scale) {
        const MeshRenderer* mr = scene.get<MeshRenderer>(id);
        const std::string key = std::format("{}|{}|{}|{}|{}|{}|{}", mr ? mr->model : "", mr ? static_cast<int>(mr->mesh) : 1, scale.x, scale.y, scale.z, br.pieces, br.seed);
        if (const auto it = m_fractures.find(key); it != m_fractures.end()) return it->second;
        const std::vector<vec3> points = pointsOf(scene, id, scale);
        auto made = std::make_shared<Fracture>(fracture(points, std::clamp(br.pieces, 2u, 128u), br.seed));
        if (made->pieces.empty()) log::warn("3D physics: '{}' can't be broken: what it shows has no volume", scene.name(id));
        return m_fractures[key] = std::move(made);
    }

    bool breakAt(Scene& scene, EntityId id, vec3 point, vec3 push) override {
        Breakable* br = scene.exists(id) ? scene.get<Breakable>(id) : nullptr;
        if (!br || !br->enabled || !m_world) return false;
        if (br->broken) {
            loosen(scene, id, point, push);
            return true;
        }
        Built* whole = built(id);
        if (!whole || whole->body.IsInvalid() || whole->isCharacter) return false;
        Pose pose;
        vec3 scale;
        split(scene.worldMatrix(id), pose, scale);
        const std::shared_ptr<const Fracture> cut = fractureOf(scene, id, *br, scale);
        if (!cut || cut->pieces.empty()) return false;
        const bool moves = whole->moves();
        const vec3 carried = moves ? ours(bodies().GetLinearVelocity(whole->body)) : vec3{};
        const Material material = materialOf(*whole);
        const i32 layer = whole->layer;
        destroy(whole->body);
        m_bodies.erase(id);
        br->broken = true;
        br->fracture = cut;
        br->state.assign(cut->pieces.size(), {});
        std::vector<JPH::BodyID>& bodiesOf = m_pieces[id];
        const mat4 place = math::trs(pose.position, pose.rotation, {1, 1, 1});
        for (usize k = 0; k < cut->pieces.size(); ++k) {
            const FracturePiece& piece = cut->pieces[k];
            // A little smaller than its cell: pieces cut to fit exactly would start pressed into their neighbours, and
            // the standing ones would hold a loose one fast.
            JPH::Array<JPH::Vec3> cloud;
            for (const vec3 c : piece.points) cloud.push_back(jolt(piece.center + (c - piece.center) * 0.97f));
            const auto made = JPH::ConvexHullShapeSettings(cloud, 0.002f).Create();
            Breakable::Piece& state = br->state[k];
            state.place = place;
            state.origin = math::transformPoint(place, piece.center);
            state.loose = moves || math::length(state.origin - point) <= br->reach;
            if (!made.IsValid()) {
                bodiesOf.emplace_back();
                continue;
            }
            JPH::BodyCreationSettings def(made.Get(), jolt(pose.position), jolt(pose.rotation), state.loose ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static,
                                          objectLayer(layer, state.loose));
            def.mUserData = id.bits();
            def.mFriction = material.friction;
            def.mRestitution = material.bounciness;
            def.mAllowDynamicOrKinematic = true; // it can come loose later
            if (state.loose) {
                const vec3 out = state.origin - point;
                def.mLinearVelocity = jolt(carried + push + (math::length(out) > 1e-4f ? math::normalize(out) * 1.5f : vec3{}));
            }
            bodiesOf.push_back(bodies().CreateAndAddBody(def, state.loose ? JPH::EActivation::Activate : JPH::EActivation::DontActivate));
        }
        puff(scene, *br, point);
        return true;
    }

    // Standing pieces of a broken one near a point come loose.
    void loosen(Scene& scene, EntityId id, vec3 point, vec3 push) {
        Breakable* br = scene.get<Breakable>(id);
        const auto it = m_pieces.find(id);
        if (!br || it == m_pieces.end()) return;
        bool any = false;
        for (usize k = 0; k < it->second.size() && k < br->state.size(); ++k) {
            Breakable::Piece& state = br->state[k];
            const JPH::BodyID body = it->second[k];
            if (state.loose || body.IsInvalid() || math::length(state.origin - point) > br->reach) continue;
            state.loose = any = true;
            bodies().SetObjectLayer(body, static_cast<JPH::ObjectLayer>(bodies().GetObjectLayer(body) | kMoving));
            bodies().SetMotionType(body, JPH::EMotionType::Dynamic, JPH::EActivation::Activate);
            const vec3 out = state.origin - point;
            bodies().SetLinearVelocity(body, jolt(push + (math::length(out) > 1e-4f ? math::normalize(out) * 1.5f : vec3{})));
        }
        if (any) puff(scene, *br, point);
    }

    // Dust where it broke: its emitter goes there and puffs.
    static void puff(Scene& scene, const Breakable& br, vec3 point) {
        if (!scene.exists(br.dust) || br.dustAmount == 0) return;
        ParticleEmitter3D* e = scene.get<ParticleEmitter3D>(br.dust);
        if (!e) return;
        const EntityId above = scene.parent(br.dust);
        scene.transform(br.dust).position = above == kNoEntity ? point : math::transformPoint(math::inverse(scene.worldMatrix(above)), point);
        e->pending = std::min(e->pending + br.dustAmount, 1u << 20);
    }

    // After a step: what hit a Breakable hard enough breaks it there.
    void breakFromHits(Scene& scene) {
        const std::vector<Contacts::Hit> hits = std::exchange(m_contacts->hits, {});
        for (const Contacts::Hit& h : hits)
            for (const bool first : {true, false}) {
                const JPH::BodyID body = first ? h.a : h.b;
                if (!bodies().IsAdded(body)) continue;
                const EntityId id = entityOf(body);
                const Breakable* br = scene.exists(id) ? scene.get<Breakable>(id) : nullptr;
                if (!br || !br->enabled || h.speed < br->strength) continue;
                const vec3 other = first ? h.vb : h.va; // what hit it: its pieces go its way
                breakAt(scene, id, h.point, other * 0.3f);
            }
    }

    // After a step: where each piece is.
    void readPieces(Scene& scene) {
        for (const auto& [id, pieces] : m_pieces) {
            Breakable* br = scene.get<Breakable>(id);
            if (!br) continue;
            for (usize k = 0; k < pieces.size() && k < br->state.size(); ++k)
                if (br->state[k].loose && !pieces[k].IsInvalid()) {
                    const Pose p = poseOf(pieces[k]);
                    br->state[k].place = math::trs(p.position, p.rotation, {1, 1, 1});
                }
        }
    }

    // --- Cloth (TODO 4.17, D-292): a Jolt soft body for each, its pinned points skinned to its object ---
    struct ClothBody {
        JPH::BodyID body;
        Cloth made; // the settings it was made with: others, and it's made again
        ClothSource source;
        std::shared_ptr<const render::ClothMesh> mesh; // null: a sheet, whole
        std::vector<bool> pinned;
        std::shared_ptr<const render::ClothMesh> sheet; // one that can tear, while it's whole
        bool torn = false, fresh = true, remade = false;
        int rest = 0; // steps until it can tear further
        int strained = 0; // steps it has been pulled too far for
        std::optional<vec3> at; // where its object was, in the last step
    };
    std::map<EntityId, ClothBody, decltype([](EntityId a, EntityId b) { return a.bits() < b.bits(); })> m_cloths;
    std::map<std::string, std::shared_ptr<const render::ClothMesh>> m_clothMeshes; // by model and part; null: it can't be used, which was said
    float m_clothTime = 0.0f;
    // What a character wears doesn't meet the body that the character walks with, which is wider than it is.
    struct ClothTouch final : JPH::SoftBodyContactListener {
        std::map<u64, std::vector<u64>> apart;
        JPH::SoftBodyValidateResult OnSoftBodyContactValidate(const JPH::Body& cloth, const JPH::Body& other, JPH::SoftBodyContactSettings&) override {
            const auto it = apart.find(cloth.GetUserData());
            return it != apart.end() && std::ranges::find(it->second, other.GetUserData()) != it->second.end() ? JPH::SoftBodyValidateResult::RejectContact : JPH::SoftBodyValidateResult::AcceptContact;
        }
    } m_clothTouch;

    static bool sameMaking(const Cloth& a, const Cloth& b) {
        return a.size == b.size && a.columns == b.columns && a.rows == b.rows && a.pin == b.pin && a.stiffness == b.stiffness && a.thickness == b.thickness && a.model == b.model && a.part == b.part &&
               a.pinDepth == b.pinDepth && a.staysWithin == b.staysWithin && (a.tearsAt > 0.0f) == (b.tearsAt > 0.0f);
    }
    std::shared_ptr<const render::ClothMesh> clothMeshOf(const Scene& scene, EntityId id, const Cloth& c, const ClothSource& from) {
        const bool worn = from.character != kNoEntity;
        const std::string key = from.model + "|" + c.part + (worn ? "|worn" : "");
        if (const auto it = m_clothMeshes.find(key); it != m_clothMeshes.end()) return it->second;
        std::string why = from.model.empty() ? "it isn't under an animated character, and has no Model" : "there are no assets";
        auto& out = m_clothMeshes[key];
        if (!from.model.empty() && m_settings.assets) out = render::loadClothMesh(*m_settings.assets, from.model, c.part, worn, &why);
        if (!out) log::warn("3D physics: the cloth of '{}' can't be made of {}: {}", scene.name(id), from.model.empty() ? c.part : from.model, why);
        return out;
    }
    // Where its mesh is in the world: its object, or the character that wears it.
    static mat4 clothPlace(const Scene& scene, EntityId id, const ClothBody& b) { return scene.worldMatrix(b.source.character != kNoEntity ? b.source.character : id); }

    JPH::BodyID makeCloth(const Scene& scene, EntityId id, const Cloth& c, ClothBody& cb) {
        ensureWorld();
        const mat4 w = clothPlace(scene, id, cb);
        const vec3 at = w.cols[3].xyz();
        const bool worn = cb.source.character != kNoEntity;
        JPH::Ref<JPH::SoftBodySharedSettings> shared = new JPH::SoftBodySharedSettings;
        const auto add = [&](vec3 rest, bool pinned) {
            const vec3 p = math::transformPoint(w, rest) - at;
            shared->mVertices.push_back(JPH::SoftBodySharedSettings::Vertex(JPH::Float3(p.x, p.y, p.z), JPH::Float3(0, 0, 0), pinned ? 0.0f : 1.0f));
        };
        if (cb.mesh) {
            for (usize i = 0; i < cb.mesh->rest.size(); ++i) add(cb.mesh->rest[i], cb.pinned[i]);
            std::set<std::array<u32, 3>> there; // a front and a back at the same place are one
            for (usize i = 0; i + 2 < cb.mesh->indices.size(); i += 3) {
                const std::array<u32, 3> f{cb.mesh->pointAt(i), cb.mesh->pointAt(i + 1), cb.mesh->pointAt(i + 2)};
                std::array<u32, 3> sorted = f;
                std::ranges::sort(sorted);
                if (there.insert(sorted).second) shared->AddFace(JPH::SoftBodySharedSettings::Face(f[0], f[1], f[2]));
            }
        } else {
            cb.pinned.clear();
            for (u32 j = 0; j < c.rows; ++j)
                for (u32 i = 0; i < c.columns; ++i) {
                    cb.pinned.push_back(clothPinned(c, i, j));
                    add(clothRestPoint(c, i, j), cb.pinned.back());
                }
            for (u32 j = 0; j + 1 < c.rows; ++j)
                for (u32 i = 0; i + 1 < c.columns; ++i) {
                    const u32 a = j * c.columns + i, b = a + 1, d = a + c.columns, e = d + 1;
                    shared->AddFace(JPH::SoftBodySharedSettings::Face(a, d, b));
                    shared->AddFace(JPH::SoftBodySharedSettings::Face(b, d, e));
                }
        }
        // A model, or what can tear, weighs what a heavy cloth of its size does, half a kilogram a square unit: a stone goes through it. A whole sheet keeps
        // the kilogram a point that it has always had (D-292).
        float lighter = 1.0f;
        if (clothModeled(c) || c.tearsAt > 0.0f) {
            float area = 0.0f;
            for (const JPH::SoftBodySharedSettings::Face& f : shared->mFaces) {
                const JPH::Vec3 a(shared->mVertices[f.mVertex[0]].mPosition), b(shared->mVertices[f.mVertex[1]].mPosition), e(shared->mVertices[f.mVertex[2]].mPosition);
                area += 0.5f * (b - a).Cross(e - a).Length();
            }
            lighter = std::clamp(static_cast<float>(shared->mVertices.size()) / std::max(area * 0.5f, 1e-4f), 1.0f, 1e4f);
            for (JPH::SoftBodySharedSettings::Vertex& v : shared->mVertices) v.mInvMass *= lighter;
        }
        // Stiffer: less give in its edges, and bending resisted.
        const float give = 1e-4f * (1.0f - std::clamp(c.stiffness, 0.0f, 1.0f)) * (c.tearsAt > 0.0f ? 1.0f : 50.0f) * lighter; // what can tear does so, rather than stretch
        const float soft = 1.0f - std::clamp(c.stiffness, 0.0f, 0.999f);
        const float bend = c.stiffness <= 0.0f ? FLT_MAX : 4.0f * soft * soft * lighter;
        // Not further from where it's pinned than it's long: along what's left of it, once it's torn.
        using Most = JPH::SoftBodySharedSettings::ELRAType;
        const Most most = cb.torn ? Most::GeodesicDistance : Most::EuclideanDistance;
        const JPH::SoftBodySharedSettings::VertexAttributes attributes(give, give, bend, most, 1.02f); // it has to get as far as it tears at
        shared->CreateConstraints(&attributes, 1, JPH::SoftBodySharedSettings::EBendType::Distance);
        // The pinned points follow the object: one joint, the object as it stands now in the body's space. Or the joints of the character's skin.
        const JPH::Mat44 bind = jolt(math::inverse(math::translation(-at) * w));
        const usize joints = worn ? std::max<usize>(cb.mesh->restJoints.size(), 1) : 1;
        for (usize j = 0; j < joints; ++j) shared->mInvBindMatrices.push_back(JPH::SoftBodySharedSettings::InvBind(static_cast<JPH::uint32>(j), bind));
        const std::vector<bool> held = worn && cb.torn ? clothHeld(*cb.mesh, cb.pinned) : std::vector<bool>(cb.pinned.size(), worn);
        for (usize i = 0; i < cb.pinned.size(); ++i) {
            if (!cb.pinned[i] && !held[i]) continue; // (what's cut off goes its own way)
            const float away = cb.pinned[i] ? 0.0f : c.staysWithin > 0.0f ? c.staysWithin : FLT_MAX;
            JPH::SoftBodySharedSettings::Skinned skin(static_cast<JPH::uint32>(i), away, FLT_MAX, 40.0f);
            skin.mWeights[0] = JPH::SoftBodySharedSettings::SkinWeight(0, 1.0f);
            if (worn && !cb.mesh->skin.empty()) {
                const assets::SkinVertex& s = cb.mesh->skin[i];
                usize n = 0; // those that count come first
                for (usize k = 0; k < 4; ++k)
                    if (s.weights[k] > 0 && s.joints[k] < joints) skin.mWeights[n++] = JPH::SoftBodySharedSettings::SkinWeight(s.joints[k], static_cast<float>(s.weights[k]) / 65535.0f);
                skin.NormalizeWeights();
            }
            shared->mSkinnedConstraints.push_back(skin);
        }
        shared->CalculateSkinnedConstraintNormals();
        shared->Optimize();
        JPH::SoftBodyCreationSettings def(shared, jolt(at), JPH::Quat::sIdentity(), objectLayer(0, true));
        def.mUserData = id.bits();
        def.mVertexRadius = std::max(c.thickness, 0.001f);
        def.mNumIterations = 8;
        def.mLinearDamping = 1.0f; // the air: cloth stops swinging soon
        def.mAllowSleeping = false;
        def.mFacesDoubleSided = true;
        def.mFriction = 0.4f;
        const JPH::BodyID body = bodies().CreateAndAddSoftBody(def, JPH::EActivation::Activate);
        if (body.IsInvalid()) log::warn("3D physics: too many bodies; the cloth of '{}' has none", scene.name(id));
        std::vector<u64>& apart = m_clothTouch.apart[id.bits()];
        apart.clear();
        if (worn)
            for (EntityId e = cb.source.character; scene.exists(e); e = scene.parent(e))
                if (scene.has<CharacterController3D>(e)) apart.push_back(e.bits());
        return body;
    }

    // The same cloth with other points: what's torn stays where it was, and as fast.
    void remakeCloth(Scene& scene, EntityId id, Cloth& c, ClothBody& cb, render::ClothMesh&& mesh, const std::vector<u32>& copies) {
        std::vector<JPH::Vec3> at, speed;
        {
            const JPH::BodyLockRead lock(m_world->GetBodyLockInterface(), cb.body);
            if (!lock.Succeeded()) return;
            const auto* motion = static_cast<const JPH::SoftBodyMotionProperties*>(lock.GetBody().GetMotionProperties());
            const JPH::RMat44 com = lock.GetBody().GetCenterOfMassTransform();
            for (const JPH::SoftBodyVertex& v : motion->GetVertices()) at.push_back(JPH::Vec3(com * v.mPosition)), speed.push_back(v.mVelocity);
        }
        for (const u32 from : copies) {
            at.push_back(JPH::Vec3(at[from]));
            speed.push_back(JPH::Vec3(speed[from]));
            cb.pinned.push_back(cb.pinned[from]);
            c.points.push_back(vec3(c.points[from]));
        }
        cb.torn = true;
        cb.mesh = std::make_shared<const render::ClothMesh>(std::move(mesh));
        destroy(cb.body);
        cb.body = makeCloth(scene, id, c, cb);
        c.mesh = cb.mesh;
        cb.remade = true;
        if (cb.body.IsInvalid()) return;
        JPH::BodyLockWrite lock(m_world->GetBodyLockInterface(), cb.body);
        if (!lock.Succeeded()) return;
        auto* motion = static_cast<JPH::SoftBodyMotionProperties*>(lock.GetBody().GetMotionProperties());
        const JPH::RMat44 back = lock.GetBody().GetCenterOfMassTransform().Inversed();
        for (usize i = 0; i < at.size(); ++i) {
            JPH::SoftBodyVertex& v = motion->GetVertex(static_cast<JPH::uint>(i));
            v.mPosition = v.mPreviousPosition = JPH::Vec3(back * at[i]);
            v.mVelocity = speed[i];
        }
    }
    bool cutCloth(Scene& scene, EntityId id, vec3 from, vec3 to) override {
        const auto it = m_cloths.find(id);
        Cloth* c = scene.exists(id) ? scene.get<Cloth>(id) : nullptr;
        if (!c || it == m_cloths.end() || it->second.body.IsInvalid() || c->points.empty()) return false;
        ClothBody& cb = it->second;
        if (!cb.mesh && !cb.sheet) cb.sheet = std::make_shared<const render::ClothMesh>(clothSheet(*c));
        std::shared_ptr<const render::ClothMesh>& now = cb.mesh ? cb.mesh : cb.sheet;
        render::ClothMesh mesh = *now;
        std::vector<u32> copies;
        if (mesh.rest.size() != c->points.size()) return false;
        if (!scene::cutCloth(mesh, c->points, from, to, copies)) {
            if (mesh.opened.size() == now->opened.size()) return false;
            now = std::make_shared<const render::ClothMesh>(std::move(mesh)); // as it was, but for where the next cut goes on
            c->mesh = cb.mesh;
            return false;
        }
        remakeCloth(scene, id, *c, cb, std::move(mesh), copies);
        return true;
    }
    void tearCloths(Scene& scene) {
        for (auto& [id, cb] : m_cloths) {
            Cloth* c = scene.get<Cloth>(id);
            if (!c || !(c->tearsAt > 0.0f) || cb.body.IsInvalid() || c->points.empty() || --cb.rest > 0) continue;
            const mat4 w = clothPlace(scene, id, cb);
            const float scale = (math::length(w.cols[0].xyz()) + math::length(w.cols[1].xyz()) + math::length(w.cols[2].xyz())) / 3.0f;
            if (!cb.mesh && !cb.sheet) cb.sheet = std::make_shared<const render::ClothMesh>(clothSheet(*c));
            const render::ClothMesh& now = cb.mesh ? *cb.mesh : *cb.sheet;
            if (now.rest.size() != c->points.size()) continue;
            cb.strained = clothStrained(now, c->points, cb.pinned, scale, std::max(c->tearsAt, 1.05f)) ? cb.strained + 1 : 0;
            if (cb.strained < 2) continue; // a jolt isn't a tear
            render::ClothMesh mesh = now;
            std::vector<u32> copies;
            if (!scene::tearCloth(mesh, c->points, cb.pinned, scale, std::max(c->tearsAt, 1.05f), 4 + static_cast<int>(mesh.rest.size() / 200), copies)) continue;
            remakeCloth(scene, id, *c, cb, std::move(mesh), copies);
            cb.rest = 3 + static_cast<int>(c->points.size() / 300); // what's beside the tear takes over the pull first; a large one costs more to make again
        }
    }

    // Before a step: cloths made, made again, or gone; their pinned points where their objects are; the wind.
    void moveCloths(Scene& scene) {
        if (m_cloths.empty() && scene.world().count<Cloth>() == 0) return;
        m_clothTime += kFixedStep;
        for (auto it = m_cloths.begin(); it != m_cloths.end();) {
            Cloth* c = scene.exists(it->first) ? scene.get<Cloth>(it->first) : nullptr;
            bool stays = c && c->enabled && scene.isActiveInHierarchy(it->first) && sameMaking(*c, it->second.made);
            if (stays && clothModeled(*c)) {
                const ClothSource now = clothSource(scene, it->first, *c);
                stays = now.model == it->second.source.model && now.character == it->second.source.character;
            }
            if (stays) {
                ++it;
                continue;
            }
            if (c) c->points.clear(), c->mesh = nullptr;
            if (!it->second.body.IsInvalid()) destroy(it->second.body);
            m_clothTouch.apart.erase(it->first.bits());
            it = m_cloths.erase(it);
        }
        for (const EntityId id : scene.all()) {
            Cloth* c = scene.get<Cloth>(id);
            if (!c || !c->enabled || !scene.isActiveInHierarchy(id) || (!clothModeled(*c) && !clothFits(*c))) continue;
            auto [it, isNew] = m_cloths.try_emplace(id);
            ClothBody& cb = it->second;
            if (isNew) {
                cb.made = *c;
                cb.made.points.clear();
                cb.made.mesh = nullptr;
                c->mesh = nullptr;
                if (clothModeled(*c)) {
                    cb.source = clothSource(scene, id, *c);
                    cb.mesh = clothMeshOf(scene, id, *c, cb.source);
                    if (!cb.mesh) continue;
                    cb.pinned = clothPins(*cb.mesh, *c);
                    c->mesh = cb.mesh;
                }
                cb.body = makeCloth(scene, id, *c, cb);
            }
            if (cb.body.IsInvalid()) continue;
            JPH::BodyLockWrite lock(m_world->GetBodyLockInterface(), cb.body);
            if (!lock.Succeeded()) continue;
            JPH::Body& body = lock.GetBody();
            auto* motion = static_cast<JPH::SoftBodyMotionProperties*>(body.GetMotionProperties());
            const JPH::RMat44 com = body.GetCenterOfMassTransform();
            const vec3 at = clothPlace(scene, id, cb).cols[3].xyz();
            if (clothModeled(*c) || c->tearsAt > 0.0f || cb.torn) {
                const vec3 moved = cb.at ? at - *cb.at : vec3{};
                const bool jumped = math::length(moved) > 2.0f; // put somewhere else, not moved there: it goes along, and isn't torn off
                cb.remade |= jumped;
                for (JPH::SoftBodyVertex& v : motion->GetVertices()) {
                    if (jumped) v.mPosition += jolt(moved), v.mPreviousPosition += jolt(moved);
                    if (cb.torn && math::length(ours(JPH::Vec3(com * v.mPosition)) - at) > 300.0f) v.mVelocity = JPH::Vec3::sZero(), v.mInvMass = 0.0f; // a scrap that fell off the world
                }
            }
            cb.at = at;
            const JPH::Mat44 place = com.Inversed() * jolt(clothPlace(scene, id, cb));
            std::vector<JPH::Mat44> joints{place};
            if (cb.source.character != kNoEntity && !cb.mesh->restJoints.empty()) {
                const Animator3D* a = scene.get<Animator3D>(cb.source.character);
                const std::vector<mat4>& pose = a && a->joints.size() == cb.mesh->restJoints.size() ? a->joints : cb.mesh->restJoints;
                joints.clear();
                for (const mat4& j : pose) joints.push_back(place * jolt(j));
            }
            motion->SkinVertices(com, joints.data(), static_cast<JPH::uint>(joints.size()), cb.fresh, *m_memory);
            if (cb.remade) motion->SkinVertices(com, joints.data(), static_cast<JPH::uint>(joints.size()), false, *m_memory); // where they were before is here too: it's a new body, or it jumped
            cb.fresh = cb.remade = false;
            // The wind: each point drawn toward its velocity, the more the more the cloth faces it; gusts come and go.
            const vec3 wind = c->wind;
            if (math::length(wind) <= 1e-4f) continue;
            const float gust = 1.0f + std::clamp(c->gusts, 0.0f, 1.0f) * (std::sin(m_clothTime * 1.7f) * 0.6f + std::sin(m_clothTime * 4.3f + 1.0f) * 0.4f);
            const JPH::Vec3 blow = jolt(wind * gust);
            for (JPH::SoftBodyVertex& v : motion->GetVertices()) {
                if (v.mInvMass <= 0.0f) continue;
                v.mVelocity += (blow - v.mVelocity) * std::min(1.0f, 1.5f * kFixedStep);
            }
        }
    }

    // After a step: where each cloth's points are, for drawing.
    void readCloths(Scene& scene) {
        for (auto& [id, cb] : m_cloths) {
            Cloth* c = scene.get<Cloth>(id);
            if (!c || cb.body.IsInvalid()) continue;
            const JPH::BodyLockRead lock(m_world->GetBodyLockInterface(), cb.body);
            if (!lock.Succeeded()) continue;
            const JPH::Body& body = lock.GetBody();
            const auto* motion = static_cast<const JPH::SoftBodyMotionProperties*>(body.GetMotionProperties());
            const JPH::RMat44 com = body.GetCenterOfMassTransform();
            c->points.resize(motion->GetVertices().size());
            for (usize i = 0; i < c->points.size(); ++i) c->points[i] = ours(JPH::Vec3(com * motion->GetVertex(static_cast<JPH::uint>(i)).mPosition));
        }
    }
};

} // namespace

std::unique_ptr<Physics3D> createPhysics3D() { return std::make_unique<PhysicsSystem3D>(); }

std::vector<vec3> convexHull(std::span<const vec3> points) {
    startJolt();
    JPH::Array<JPH::Vec3> cloud;
    for (const vec3 p : points) cloud.push_back(jolt(p));
    if (cloud.size() < 3) return {};
    const auto made = JPH::ConvexHullShapeSettings(cloud).Create();
    if (!made.IsValid()) return {};
    const auto& hull = static_cast<const JPH::ConvexHullShape&>(*made.Get());
    const vec3 center = ours(hull.GetCenterOfMass()); // its points are around this
    std::vector<vec3> out;
    for (JPH::uint f = 0; f < hull.GetNumFaces(); ++f) {
        JPH::uint corners[JPH::ConvexHullShape::cMaxPointsInHull];
        const JPH::uint n = hull.GetFaceVertices(f, JPH::ConvexHullShape::cMaxPointsInHull, corners);
        for (JPH::uint i = 2; i < n; ++i)
            for (const JPH::uint c : {corners[0], corners[i - 1], corners[i]}) out.push_back(center + ours(hull.GetPoint(c)));
    }
    return out;
}

} // namespace ayana::scene
