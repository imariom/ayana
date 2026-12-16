#include "ayana/physics/World2D.h"
#include "ayana/physics/Polygon.h"

#include "ayana/core/Assert.h"

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
#include <box2d/box2d.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <utility>

namespace ayana::physics {

namespace {

static_assert(sizeof(b2BodyId) == 8, "b2BodyId must pack into 64 bits");

BodyId pack(b2BodyId id) {
    u64 v = 0;
    std::memcpy(&v, &id, sizeof(id));
    return {v};
}

b2BodyId unpack(BodyId id) {
    b2BodyId b{};
    std::memcpy(&b, &id.value, sizeof(b));
    return b;
}

// Box2D asserts (ending the process) on values that aren't finite and on shapes without area. Everything it gets
// comes through here: values from scene files, the Inspector and scripts can be anything.
constexpr float kMinHalfSize = 0.005f; // world units
constexpr float kPi = 3.14159265f;
constexpr float kMaxHalfSize = 100000.0f;

bool finite(float v) { return std::isfinite(v); }
bool finite(math::vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); }
float finiteOr(float v, float fallback) { return std::isfinite(v) ? v : fallback; }
math::vec2 finiteOr(math::vec2 v) { return finite(v) ? v : math::vec2{}; }
float atLeastZero(float v) { return std::max(0.0f, finiteOr(v, 0.0f)); }
float sized(float half) { return std::clamp(finiteOr(half, kMinHalfSize), kMinHalfSize, kMaxHalfSize); }

b2Vec2 v2(math::vec2 v) { return {v.x, v.y}; }
math::vec2 v2(b2Vec2 v) { return {v.x, v.y}; }

// A one-way shape's user data (D-134).
void* const kOneWayTag = reinterpret_cast<void*>(uintptr_t{1});

// One-way shapes: the contact is kept only when the other shape is on the platform's up side and not already deep
// inside it (it came from below or the side and is passing through). Called by Box2D for awake dynamic bodies; reads
// only, as the callback must.
constexpr float kOneWayCos = 0.7f;      // about 45 degrees either side of straight up
constexpr float kOneWayDepth = -0.05f;  // deeper than this: passing through

bool oneWaySide(b2ShapeId a, b2ShapeId b, b2Vec2 normal, b2Vec2* up, b2Vec2* n) {
    const bool aOne = b2Shape_GetUserData(a) == kOneWayTag, bOne = b2Shape_GetUserData(b) == kOneWayTag;
    if (aOne == bOne) return false; // neither (or both: they collide normally)
    const b2ShapeId platform = aOne ? a : b;
    *up = b2RotateVector(b2Body_GetRotation(b2Shape_GetBody(platform)), {0.0f, 1.0f});
    *n = aOne ? normal : b2Neg(normal); // from the platform to the other shape
    return true;
}

void preSolve(b2ShapeId a, b2ShapeId b, b2Manifold* manifold, void*) {
    b2Vec2 up, n;
    if (!oneWaySide(a, b, manifold->normal, &up, &n)) return;
    float deepest = 0.0f;
    for (int i = 0; i < manifold->pointCount; ++i) deepest = std::min(deepest, manifold->points[i].separation);
    if (b2Dot(n, up) < kOneWayCos || deepest < kOneWayDepth) manifold->pointCount = 0;
}

bool preContinuous(b2ShapeId a, b2ShapeId b, b2Pos, b2Vec2 normal, void*) {
    b2Vec2 up, n;
    return !oneWaySide(a, b, normal, &up, &n) || b2Dot(n, up) >= kOneWayCos;
}

// Queries use a category bit no shape has, and every shape accepts it, so a query sees a shape by its layer alone,
// even on a layer that collides with nothing. Shapes never collide through this bit: none has it as a category.
constexpr u64 kQueryBit = u64{1} << 63;

b2QueryFilter queryFilter(const QueryFilter& f) {
    b2QueryFilter q = b2DefaultQueryFilter();
    q.categoryBits = kQueryBit;
    q.maskBits = f.layers;
    return q;
}

template <typename P> math::vec2 toVec(P p) { return {static_cast<float>(p.x), static_cast<float>(p.y)}; }

u64 bodyUser(b2ShapeId shape) {
    return static_cast<u64>(reinterpret_cast<uintptr_t>(b2Body_GetUserData(b2Shape_GetBody(shape))));
}

// For OneWay::FromAbove: false when a one-way shape lets something through that meets it at `normal` while moving.
bool holds(const QueryFilter& f, b2ShapeId shape, math::vec2 normal, math::vec2 move) {
    if (f.oneWay != OneWay::FromAbove || b2Shape_GetUserData(shape) != kOneWayTag) return true;
    const b2Vec2 up = b2RotateVector(b2Body_GetRotation(b2Shape_GetBody(shape)), {0.0f, 1.0f});
    return b2Dot(v2(normal), up) >= kOneWayCos && b2Dot(v2(move), up) <= 1e-4f;
}

bool accepts(const QueryFilter& f, b2ShapeId shape) {
    if (!f.triggers && b2Shape_IsSensor(shape)) return false;
    if (f.oneWay == OneWay::Skip && b2Shape_GetUserData(shape) == kOneWayTag) return false;
    if (f.ignoreBody.valid() && pack(b2Shape_GetBody(shape)) == f.ignoreBody) return false;
    return f.ignore == 0 || bodyUser(shape) != f.ignore;
}

b2BodyType bodyType(BodyType t) {
    return t == BodyType::Static ? b2_staticBody : t == BodyType::Kinematic ? b2_kinematicBody : b2_dynamicBody;
}

b2ShapeDef shapeDef(const ShapeDef& d) {
    b2ShapeDef s = b2DefaultShapeDef();
    s.density = atLeastZero(d.density);
    s.material.friction = atLeastZero(d.friction);
    s.material.restitution = atLeastZero(d.restitution);
    s.isSensor = d.sensor;
    if (d.oneWay && !d.sensor) {
        s.enablePreSolveEvents = true;
        s.userData = kOneWayTag;
    }
    s.filter.categoryBits = d.category;
    s.filter.maskBits = d.use == ShapeUse::Queries ? kQueryBit : d.use == ShapeUse::Contacts ? u64{d.mask} : u64{d.mask} | kQueryBit;
    s.enableSensorEvents = true;   // let this shape be seen by sensors
    s.enableContactEvents = true;
    return s;
}

} // namespace

const char* toString(BodyType type) {
    switch (type) {
    case BodyType::Static: return "Static";
    case BodyType::Kinematic: return "Kinematic";
    case BodyType::Dynamic: return "Dynamic";
    }
    return "?";
}

// The pairs of shapes that touch, as pairs of bodies: a body can have several shapes, and games are told once.
class TouchingPairs {
public:
    // True when these are the first shapes of the two bodies to touch.
    bool begin(b2ShapeId a, b2ShapeId b, BodyId bodyA, BodyId bodyB) {
        const Bodies bodies{bodyA.value, bodyB.value};
        if (!m_shapes.emplace(Shapes{b2StoreShapeId(a), b2StoreShapeId(b)}, bodies).second) return false;
        return ++m_bodies[ordered(bodies)] == 1;
    }
    // True when they were the last. The shapes may be gone already.
    bool end(b2ShapeId a, b2ShapeId b) {
        const auto it = m_shapes.find({b2StoreShapeId(a), b2StoreShapeId(b)});
        if (it == m_shapes.end()) return false;
        const auto count = m_bodies.find(ordered(it->second));
        m_shapes.erase(it);
        if (--count->second > 0) return false;
        m_bodies.erase(count);
        return true;
    }

private:
    using Shapes = std::pair<u64, u64>;
    using Bodies = std::pair<u64, u64>;
    static Bodies ordered(Bodies b) { return b.first <= b.second ? b : Bodies{b.second, b.first}; }
    std::map<Shapes, Bodies> m_shapes;
    std::map<Bodies, int> m_bodies;
};

struct World2D::Impl {
    TouchingPairs sensorPairs, contactPairs;
    b2WorldId world{};
    b2BodyId ground = b2_nullBodyId; // a static body at the origin: what joints to the world hold on to
    float accumulator = 0.0f;
    std::vector<SensorEvent> sensorEvents;
    std::vector<ContactEvent> contactEvents;
};

World2D::World2D(math::vec2 gravity) : m(std::make_unique<Impl>()) {
    b2WorldDef def = b2DefaultWorldDef();
    def.gravity = v2(finiteOr(gravity));
    m->world = b2CreateWorld(&def);
    b2World_SetPreSolveCallback(m->world, preSolve, preContinuous, nullptr);
}

World2D::~World2D() { b2DestroyWorld(m->world); }

BodyId World2D::createBody(const BodyDef& d) {
    b2BodyDef def = b2DefaultBodyDef();
    def.type = bodyType(d.type);
    def.position = b2ToPos(v2(finiteOr(d.position)));
    def.rotation = b2MakeRot(finiteOr(d.angle, 0.0f));
    def.linearVelocity = v2(finiteOr(d.velocity));
    def.gravityScale = finiteOr(d.gravityScale, 1.0f);
    def.linearDamping = atLeastZero(d.linearDamping);
    def.angularDamping = atLeastZero(d.angularDamping);
    def.motionLocks.angularZ = d.fixedRotation;
    def.isBullet = d.bullet;
    def.userData = reinterpret_cast<void*>(static_cast<uintptr_t>(d.userData));
    return pack(b2CreateBody(m->world, &def));
}

void World2D::destroyBody(BodyId body) {
    if (isValid(body)) b2DestroyBody(unpack(body));
}

usize World2D::bodyCount() const { return static_cast<usize>(b2World_GetCounters(m->world).bodyCount); }

void World2D::addBox(BodyId body, math::vec2 halfExtents, math::vec2 offset, float angle, const ShapeDef& def) {
    const b2ShapeDef s = shapeDef(def);
    const b2Polygon box = b2MakeOffsetBox(sized(halfExtents.x), sized(halfExtents.y), v2(finiteOr(offset)),
                                          b2MakeRot(finiteOr(angle, 0.0f)));
    b2CreatePolygonShape(unpack(body), &s, &box);
}

void World2D::addCircle(BodyId body, float radius, math::vec2 offset, const ShapeDef& def) {
    const b2ShapeDef s = shapeDef(def);
    const b2Circle circle{v2(finiteOr(offset)), sized(radius)};
    b2CreateCircleShape(unpack(body), &s, &circle);
}

void World2D::addCapsule(BodyId body, math::vec2 a, math::vec2 b, float radius, const ShapeDef& def) {
    const b2ShapeDef s = shapeDef(def);
    const b2Capsule capsule{v2(finiteOr(a)), v2(finiteOr(b)), sized(radius)};
    b2CreateCapsuleShape(unpack(body), &s, &capsule);
}

bool World2D::addOutline(BodyId body, std::span<const math::vec2> loop, const ShapeDef& def) {
    constexpr float kClosest = 0.01f;
    if (loop.size() < 4) return false;
    std::vector<b2Vec2> points;
    for (usize i = 0; i < loop.size(); ++i) {
        const math::vec2 p = loop[i], next = loop[(i + 1) % loop.size()];
        if (!finite(p) || !(length(next - p) > kClosest)) return false;
        points.push_back(v2(p));
    }
    ShapeDef contacts = def;
    contacts.use = ShapeUse::Contacts;
    const b2ShapeDef s = shapeDef(contacts);
    b2ChainDef chain = b2DefaultChainDef();
    chain.points = points.data();
    chain.pointCount = static_cast<int>(points.size());
    chain.materials = &s.material;
    chain.materialCount = 1;
    chain.filter = s.filter;
    chain.isLoop = true;
    chain.enableSensorEvents = true;
    const b2ChainId id = b2CreateChain(unpack(body), &chain);
    std::vector<b2ShapeId> segments(static_cast<usize>(b2Chain_GetSegmentCount(id)));
    b2Chain_GetSegments(id, segments.data(), static_cast<int>(segments.size()));
    for (const b2ShapeId segment : segments) b2Shape_EnableContactEvents(segment, true); // a chain has them off
    return true;
}

bool World2D::addPolygon(BodyId body, std::span<const math::vec2> outline, const ShapeDef& def) {
    const b2ShapeDef s = shapeDef(def);
    bool added = false;
    for (const std::vector<math::vec2>& piece : convexPieces(outline, B2_MAX_POLYGON_VERTICES)) {
        std::vector<b2Vec2> points;
        for (const math::vec2 p : piece) points.push_back(v2(p));
        const b2Hull hull = b2ComputeHull(points.data(), static_cast<int>(points.size()));
        if (hull.count < 3) continue; // a sliver
        const b2Polygon polygon = b2MakePolygon(&hull, 0.0f);
        b2CreatePolygonShape(unpack(body), &s, &polygon);
        added = true;
    }
    return added;
}

namespace {
std::vector<b2ShapeId> shapesOf(b2BodyId body) {
    std::vector<b2ShapeId> shapes(static_cast<usize>(b2Body_GetShapeCount(body)));
    if (!shapes.empty()) b2Body_GetShapes(body, shapes.data(), static_cast<int>(shapes.size()));
    return shapes;
}
} // namespace

void World2D::setBodySettings(BodyId body, const BodyDef& d) {
    if (!isValid(body)) return;
    const b2BodyId b = unpack(body);
    if (b2Body_GetType(b) != bodyType(d.type)) b2Body_SetType(b, bodyType(d.type));
    b2Body_SetGravityScale(b, finiteOr(d.gravityScale, 1.0f));
    b2Body_SetLinearDamping(b, atLeastZero(d.linearDamping));
    b2Body_SetAngularDamping(b, atLeastZero(d.angularDamping));
    b2MotionLocks locks = b2Body_GetMotionLocks(b);
    locks.angularZ = d.fixedRotation;
    b2Body_SetMotionLocks(b, locks);
    b2Body_SetBullet(b, d.bullet);
    if (d.type != BodyType::Static) b2Body_SetAwake(b, true);
}

void World2D::setShapeSettings(BodyId body, const ShapeDef& d) {
    if (!isValid(body)) return;
    const b2ShapeDef s = shapeDef(d);
    for (const b2ShapeId shape : shapesOf(unpack(body))) {
        b2Shape_SetDensity(shape, s.density, true);
        b2Shape_SetFriction(shape, s.material.friction);
        b2Shape_SetRestitution(shape, s.material.restitution);
        b2Shape_SetFilter(shape, s.filter);
    }
    if (b2Body_GetType(unpack(body)) != b2_staticBody) b2Body_SetAwake(unpack(body), true);
}

void World2D::clearShapes(BodyId body) {
    if (!isValid(body)) return;
    for (const b2ShapeId shape : shapesOf(unpack(body))) b2DestroyShape(shape, true);
}

void World2D::stepOnce() {
    b2World_Step(m->world, kFixedStep, subSteps);
    // Collect events produced by this step. Begins first: something that went from one shape of a body to the next
    // never left the body.
    const auto valid = [](b2ShapeId a, b2ShapeId b) { return b2Shape_IsValid(a) && b2Shape_IsValid(b); };
    const b2SensorEvents se = b2World_GetSensorEvents(m->world);
    for (int i = 0; i < se.beginCount; ++i) {
        const b2SensorBeginTouchEvent& e = se.beginEvents[i];
        if (!valid(e.sensorShapeId, e.visitorShapeId)) continue;
        const BodyId sensor = pack(b2Shape_GetBody(e.sensorShapeId)), visitor = pack(b2Shape_GetBody(e.visitorShapeId));
        if (m->sensorPairs.begin(e.sensorShapeId, e.visitorShapeId, sensor, visitor))
            m->sensorEvents.push_back({sensor, visitor, true});
    }
    for (int i = 0; i < se.endCount; ++i) {
        const b2SensorEndTouchEvent& e = se.endEvents[i];
        if (m->sensorPairs.end(e.sensorShapeId, e.visitorShapeId) && valid(e.sensorShapeId, e.visitorShapeId))
            m->sensorEvents.push_back({pack(b2Shape_GetBody(e.sensorShapeId)), pack(b2Shape_GetBody(e.visitorShapeId)), false});
    }
    const b2ContactEvents ce = b2World_GetContactEvents(m->world);
    for (int i = 0; i < ce.beginCount; ++i) {
        const b2ContactBeginTouchEvent& e = ce.beginEvents[i];
        if (!valid(e.shapeIdA, e.shapeIdB)) continue;
        const BodyId bodyA = pack(b2Shape_GetBody(e.shapeIdA)), bodyB = pack(b2Shape_GetBody(e.shapeIdB));
        if (m->contactPairs.begin(e.shapeIdA, e.shapeIdB, bodyA, bodyB)) m->contactEvents.push_back({bodyA, bodyB, true});
    }
    for (int i = 0; i < ce.endCount; ++i) {
        const b2ContactEndTouchEvent& e = ce.endEvents[i];
        if (m->contactPairs.end(e.shapeIdA, e.shapeIdB) && valid(e.shapeIdA, e.shapeIdB))
            m->contactEvents.push_back({pack(b2Shape_GetBody(e.shapeIdA)), pack(b2Shape_GetBody(e.shapeIdB)), false});
    }
}

int World2D::step(float dt, const std::function<void()>& before, const std::function<void()>& after) {
    m->sensorEvents.clear();
    m->contactEvents.clear();
    if (!finite(dt) || dt <= 0.0f) return 0;
    // Clamp long frames (debugger pauses) to avoid a spiral of death.
    m->accumulator += std::min(dt, 0.25f);
    int steps = 0;
    while (m->accumulator >= kFixedStep) {
        if (before) before();
        stepOnce();
        m->accumulator -= kFixedStep;
        ++steps;
        if (after) after();
    }
    return steps;
}

int World2D::stepsDue(float dt) const {
    if (!finite(dt) || dt <= 0.0f) return 0;
    float acc = m->accumulator + std::min(dt, 0.25f); // as step() does, to the bit
    int n = 0;
    while (acc >= kFixedStep) {
        acc -= kFixedStep;
        ++n;
    }
    return n;
}

void World2D::moveTo(BodyId body, math::vec2 position, float angle, float seconds) {
    if (!isValid(body) || !finite(position) || !finite(angle) || !finite(seconds) || seconds <= 0.0f) return;
    b2Body_SetTargetTransform(unpack(body), {b2ToPos(v2(position)), b2MakeRot(angle)}, seconds, true);
}

void World2D::halt(BodyId body) {
    if (!isValid(body)) return;
    b2Body_SetLinearVelocity(unpack(body), {0.0f, 0.0f});
    b2Body_SetAngularVelocity(unpack(body), 0.0f);
}

float World2D::stepFraction() const { return std::clamp(m->accumulator / kFixedStep, 0.0f, 1.0f); }

math::vec2 World2D::position(BodyId body) const { return v2(b2Body_GetPosition(unpack(body))); }
float World2D::angle(BodyId body) const { return b2Rot_GetAngle(b2Body_GetRotation(unpack(body))); }
math::vec2 World2D::velocity(BodyId body) const { return v2(b2Body_GetLinearVelocity(unpack(body))); }
void World2D::setVelocity(BodyId body, math::vec2 v) {
    if (finite(v)) b2Body_SetLinearVelocity(unpack(body), v2(v));
}
void World2D::applyImpulse(BodyId body, math::vec2 impulse) {
    if (finite(impulse)) b2Body_ApplyLinearImpulseToCenter(unpack(body), v2(impulse), true);
}
void World2D::applyForce(BodyId body, math::vec2 force, std::optional<math::vec2> point) {
    if (!isValid(body) || !finite(force) || (point && !finite(*point))) return;
    if (point) b2Body_ApplyForce(unpack(body), v2(force), b2ToPos(v2(*point)), true);
    else b2Body_ApplyForceToCenter(unpack(body), v2(force), true);
}
void World2D::applyImpulseAt(BodyId body, math::vec2 impulse, math::vec2 point) {
    if (isValid(body) && finite(impulse) && finite(point))
        b2Body_ApplyLinearImpulse(unpack(body), v2(impulse), b2ToPos(v2(point)), true);
}
void World2D::applyTorque(BodyId body, float torque) {
    if (isValid(body) && finite(torque)) b2Body_ApplyTorque(unpack(body), torque, true);
}
void World2D::applyAngularImpulse(BodyId body, float impulse) {
    if (isValid(body) && finite(impulse)) b2Body_ApplyAngularImpulse(unpack(body), impulse, true);
}
float World2D::angularVelocity(BodyId body) const { return isValid(body) ? b2Body_GetAngularVelocity(unpack(body)) : 0.0f; }
void World2D::setAngularVelocity(BodyId body, float w) {
    if (isValid(body) && finite(w)) b2Body_SetAngularVelocity(unpack(body), w);
}
float World2D::mass(BodyId body) const { return isValid(body) ? b2Body_GetMass(unpack(body)) : 0.0f; }

std::vector<Contact> World2D::contacts(BodyId body) const {
    std::vector<Contact> out;
    if (!isValid(body)) return out;
    const b2BodyId b = unpack(body);
    std::vector<b2ContactData> data(static_cast<usize>(b2Body_GetContactCapacity(b)));
    if (data.empty()) return out;
    const int n = b2Body_GetContactData(b, data.data(), static_cast<int>(data.size()));
    for (int i = 0; i < n; ++i) {
        const b2ContactData& c = data[static_cast<usize>(i)];
        const b2Manifold& mf = c.manifold;
        if (mf.pointCount <= 0 || !b2Shape_IsValid(c.shapeIdA) || !b2Shape_IsValid(c.shapeIdB)) continue;
        if (b2Shape_IsSensor(c.shapeIdA) || b2Shape_IsSensor(c.shapeIdB)) continue;
        const b2BodyId a = b2Shape_GetBody(c.shapeIdA), other = b2Shape_GetBody(c.shapeIdB);
        const bool selfIsA = B2_ID_EQUALS(a, b);
        const math::vec2 centerA = toVec(b2Body_GetWorldCenter(a));
        math::vec2 point{};
        for (int k = 0; k < mf.pointCount; ++k) point = point + centerA + v2(mf.points[k].anchorA);
        point = point * (1.0f / static_cast<float>(mf.pointCount));
        const math::vec2 normal = v2(mf.normal); // from A to B
        out.push_back({pack(selfIsA ? other : a), point, selfIsA ? math::vec2{-normal.x, -normal.y} : normal});
    }
    return out;
}

void World2D::setTransform(BodyId body, math::vec2 position, float angle) {
    if (!finite(position) || !finite(angle)) return;
    const b2BodyId b = unpack(body);
    b2Body_SetTransform(b, b2ToPos(v2(position)), b2MakeRot(angle));
    // A body moved while asleep would otherwise stay where it's put, in the air (F5).
    if (b2Body_GetType(b) != b2_staticBody) b2Body_SetAwake(b, true);
}
BodyType World2D::type(BodyId body) const {
    switch (b2Body_GetType(unpack(body))) {
    case b2_staticBody: return BodyType::Static;
    case b2_kinematicBody: return BodyType::Kinematic;
    default: return BodyType::Dynamic;
    }
}
u64 World2D::userData(BodyId body) const {
    return static_cast<u64>(reinterpret_cast<uintptr_t>(b2Body_GetUserData(unpack(body))));
}
void World2D::wake(BodyId body) {
    if (isValid(body) && b2Body_GetType(unpack(body)) != b2_staticBody) b2Body_SetAwake(unpack(body), true);
}
bool World2D::isValid(BodyId body) const { return body.valid() && b2Body_IsValid(unpack(body)); }

std::optional<RayHit> World2D::raycast(math::vec2 from, math::vec2 to, const QueryFilter& filter) const {
    if (!finite(from) || !finite(to) || !finite(to - from)) return std::nullopt;
    struct Closest {
        const QueryFilter* filter;
        std::optional<RayHit> hit;
    } closest{&filter, std::nullopt};
    const auto callback = [](b2ShapeId shape, b2Pos point, b2Vec2 normal, float fraction, void* context) -> float {
        auto& c = *static_cast<Closest*>(context);
        // A shape the ray starts inside is skipped (as b2World_CastRayClosest does): a ground check from inside the
        // player doesn't find the player.
        if (fraction == 0.0f || !accepts(*c.filter, shape)) return -1.0f; // skip it and go on
        c.hit = RayHit{pack(b2Shape_GetBody(shape)), toVec(point), v2(normal), fraction};
        return fraction; // clip: only nearer hits from here on
    };
    b2World_CastRay(m->world, b2ToPos(v2(from)), v2(to - from), queryFilter(filter), callback, &closest);
    return closest.hit;
}

namespace {
struct Overlaps {
    const QueryFilter* filter;
    std::vector<BodyId> bodies;
};

bool collectOverlap(b2ShapeId shape, void* context) {
    auto& o = *static_cast<Overlaps*>(context);
    if (!accepts(*o.filter, shape)) return true;
    const BodyId body = pack(b2Shape_GetBody(shape));
    if (std::find(o.bodies.begin(), o.bodies.end(), body) == o.bodies.end()) o.bodies.push_back(body);
    return true;
}
} // namespace

namespace {
// The closest hit of a shape cast, skipping shapes it starts in (fraction 0).
std::optional<RayHit> castProxy(b2WorldId world, math::vec2 from, math::vec2 to, const b2ShapeProxy& proxy,
                                const QueryFilter& filter) {
    struct Closest {
        const QueryFilter* filter;
        math::vec2 move;
        std::optional<RayHit> hit;
    } closest{&filter, to - from, std::nullopt};
    const auto callback = [](b2ShapeId shape, b2Pos point, b2Vec2 normal, float fraction, void* context) -> float {
        auto& c = *static_cast<Closest*>(context);
        if (fraction == 0.0f || !accepts(*c.filter, shape) || !holds(*c.filter, shape, v2(normal), c.move)) return -1.0f;
        c.hit = RayHit{pack(b2Shape_GetBody(shape)), toVec(point), v2(normal), fraction};
        return fraction;
    };
    b2World_CastShape(world, b2ToPos(v2(from)), &proxy, v2(to - from), queryFilter(filter), callback, &closest);
    return closest.hit;
}
} // namespace

std::optional<RayHit> World2D::castCircle(math::vec2 from, math::vec2 to, float radius, const QueryFilter& filter) const {
    if (!finite(from) || !finite(to) || !finite(to - from) || !finite(radius) || radius <= 0.0f) return std::nullopt;
    const b2Vec2 c{0.0f, 0.0f};
    return castProxy(m->world, from, to, b2MakeProxy(&c, 1, std::min(radius, kMaxHalfSize)), filter);
}

std::optional<RayHit> World2D::castBox(math::vec2 from, math::vec2 to, math::vec2 halfExtents, float angle,
                                       const QueryFilter& filter) const {
    if (!finite(from) || !finite(to) || !finite(to - from) || !finite(halfExtents) || !finite(angle)) return std::nullopt;
    const float hx = sized(std::abs(halfExtents.x)), hy = sized(std::abs(halfExtents.y));
    const b2Rot r = b2MakeRot(angle);
    const b2Vec2 corners[4] = {b2RotateVector(r, {-hx, -hy}), b2RotateVector(r, {hx, -hy}), b2RotateVector(r, {hx, hy}),
                               b2RotateVector(r, {-hx, hy})};
    return castProxy(m->world, from, to, b2MakeProxy(corners, 4, 0.0f), filter);
}

namespace {
b2ShapeProxy proxyOf(const RoundShape& s, math::vec2 at = {}) {
    b2Vec2 points[4];
    const int count = std::clamp(s.count, 1, 4);
    for (int i = 0; i < count; ++i) points[i] = v2(finiteOr(s.points[static_cast<usize>(i)] + at));
    return b2MakeProxy(points, count, std::min(atLeastZero(s.radius), kMaxHalfSize));
}

// A shape's points in its body's space.
b2ShapeProxy proxyOf(b2ShapeId shape) {
    switch (b2Shape_GetType(shape)) {
    case b2_circleShape: {
        const b2Circle c = b2Shape_GetCircle(shape);
        return b2MakeProxy(&c.center, 1, c.radius);
    }
    case b2_capsuleShape: {
        const b2Capsule c = b2Shape_GetCapsule(shape);
        return b2MakeProxy(&c.center1, 2, c.radius);
    }
    case b2_segmentShape: {
        const b2Segment s = b2Shape_GetSegment(shape);
        return b2MakeProxy(&s.point1, 2, 0.0f);
    }
    case b2_chainSegmentShape: {
        const b2ChainSegment s = b2Shape_GetChainSegment(shape);
        return b2MakeProxy(&s.segment.point1, 2, 0.0f);
    }
    default: {
        const b2Polygon p = b2Shape_GetPolygon(shape);
        return b2MakeProxy(p.vertices, p.count, p.radius);
    }
    }
}
} // namespace

std::optional<RayHit> World2D::castShape(math::vec2 from, math::vec2 move, const RoundShape& shape,
                                         const QueryFilter& filter) const {
    if (!finite(from) || !finite(move) || shape.count <= 0) return std::nullopt;
    return castProxy(m->world, from, from + move, proxyOf(shape), filter);
}

std::vector<Separation> World2D::separations(math::vec2 at, const RoundShape& shape, float within,
                                             const QueryFilter& filter) const {
    struct Found {
        const QueryFilter* filter;
        b2ShapeProxy self;
        float within;
        std::vector<Separation> list;
    };
    if (!finite(at) || !finite(within) || shape.count <= 0) return {};
    Found found{&filter, proxyOf(shape, at), within, {}};
    const auto callback = [](b2ShapeId other, void* context) {
        auto& f = *static_cast<Found*>(context);
        if (!accepts(*f.filter, other)) return true;
        const b2BodyId body = b2Shape_GetBody(other);
        const b2WorldTransform t = b2Body_GetTransform(body);
        // Both in the world, around the asking shape's first point.
        const b2Vec2 origin = f.self.points[0];
        b2DistanceInput input{};
        input.proxyA = proxyOf(other);
        for (int i = 0; i < input.proxyA.count; ++i)
            input.proxyA.points[i] = b2Sub(b2Add(b2RotateVector(t.q, input.proxyA.points[i]), v2(toVec(t.p))), origin);
        input.proxyB = f.self;
        for (int i = 0; i < input.proxyB.count; ++i) input.proxyB.points[i] = b2Sub(input.proxyB.points[i], origin);
        input.transform = b2Transform_identity;
        b2SimplexCache cache = b2_emptySimplexCache;
        const b2DistanceOutput d = b2ComputeShapeDistance(&input, &cache, nullptr, 0);
        Separation s{pack(body), v2(d.normal), d.distance - input.proxyA.radius - input.proxyB.radius};
        if (d.distance <= 0.0f) { // its core is inside: the way the other one moves, else up
            const math::vec2 v = v2(b2Body_GetLinearVelocity(body));
            const float speed = std::sqrt(v.x * v.x + v.y * v.y);
            s.normal = speed > 1e-3f ? v * (1.0f / speed) : math::vec2{0.0f, 1.0f};
        }
        if (s.distance >= f.within) return true;
        if (f.filter->oneWay == OneWay::FromAbove && b2Shape_GetUserData(other) == kOneWayTag &&
            (s.distance < kOneWayDepth || !holds(*f.filter, other, s.normal, {})))
            return true; // passing through it
        f.list.push_back(s);
        return true;
    };
    b2ShapeProxy wide = found.self;
    wide.radius += std::max(0.0f, within);
    b2World_OverlapShape(m->world, b2ToPos({0.0f, 0.0f}), &wide, queryFilter(filter), callback, &found);
    return std::move(found.list);
}

math::vec2 World2D::pointVelocity(BodyId body, math::vec2 point) const {
    if (!isValid(body) || !finite(point)) return {};
    return v2(b2Body_GetWorldPointVelocity(unpack(body), b2ToPos(v2(point))));
}

namespace {
static_assert(sizeof(b2JointId) == 8, "b2JointId must pack into 64 bits");
JointId packJoint(b2JointId id) {
    u64 v = 0;
    std::memcpy(&v, &id, sizeof(id));
    return {v};
}
b2JointId unpackJoint(JointId id) {
    b2JointId j{};
    std::memcpy(&j, &id.value, sizeof(j));
    return j;
}
} // namespace

JointId World2D::createJoint(const JointDef& d) {
    if (!isValid(d.a) || (d.b.valid() && !isValid(d.b)) || !finite(d.anchorA) || !finite(d.anchorB)) return {};
    if (!d.b.valid() && !b2Body_IsValid(m->ground)) {
        b2BodyDef g = b2DefaultBodyDef();
        g.type = b2_staticBody;
        m->ground = b2CreateBody(m->world, &g);
    }
    const auto fill = [&](b2JointDef& base) { // each kind's default base, with the bodies and anchors
        base.bodyIdA = unpack(d.a);
        base.bodyIdB = d.b.valid() ? unpack(d.b) : m->ground;
        base.localFrameA = {v2(d.anchorA), b2Rot_identity};
        base.localFrameB = {v2(d.anchorB), b2Rot_identity}; // the ground sits at the origin: local is world
        base.collideConnected = d.collideConnected;
    };
    const float length = std::max(0.01f, finiteOr(d.length, 1.0f));
    b2JointId id = b2_nullJointId;
    if (d.kind == JointKind::Hinge) {
        b2RevoluteJointDef r = b2DefaultRevoluteJointDef();
        fill(r.base);
        r.enableLimit = d.limit;
        r.lowerAngle = std::clamp(finiteOr(d.lowerAngle, 0.0f), -0.99f * kPi, 0.99f * kPi);
        r.upperAngle = std::clamp(finiteOr(d.upperAngle, 0.0f), r.lowerAngle, 0.99f * kPi);
        r.enableMotor = d.motor;
        r.motorSpeed = finiteOr(d.motorSpeed, 0.0f);
        r.maxMotorTorque = atLeastZero(d.maxMotorTorque);
        id = b2CreateRevoluteJoint(m->world, &r);
    } else {
        b2DistanceJointDef j = b2DefaultDistanceJointDef();
        fill(j.base);
        j.length = length;
        if (d.kind == JointKind::Spring) {
            j.enableSpring = true;
            j.hertz = atLeastZero(d.hertz);
            j.dampingRatio = atLeastZero(d.dampingRatio);
        } else if (d.kind == JointKind::Rope) { // a spring of no stiffness, held under the length by the limit
            j.enableSpring = true;
            j.hertz = 0.0f;
            j.dampingRatio = 0.0f;
            j.enableLimit = true;
            j.minLength = 0.0f;
            j.maxLength = length;
        }
        id = b2CreateDistanceJoint(m->world, &j);
    }
    b2Joint_WakeBodies(id);
    return packJoint(id);
}

void World2D::destroyJoint(JointId joint) {
    if (isValid(joint)) b2DestroyJoint(unpackJoint(joint));
}

bool World2D::isValid(JointId joint) const { return joint.valid() && b2Joint_IsValid(unpackJoint(joint)); }

float World2D::jointForce(JointId joint) const {
    if (!isValid(joint)) return 0.0f;
    const b2Vec2 f = b2Joint_GetConstraintForce(unpackJoint(joint));
    return std::sqrt(f.x * f.x + f.y * f.y);
}

float World2D::hingeAngle(JointId joint) const {
    if (!isValid(joint) || b2Joint_GetType(unpackJoint(joint)) != b2_revoluteJoint) return 0.0f;
    return b2RevoluteJoint_GetCurrentAngle(unpackJoint(joint));
}

float World2D::jointLength(JointId joint) const {
    if (!isValid(joint) || b2Joint_GetType(unpackJoint(joint)) != b2_distanceJoint) return 0.0f;
    return b2DistanceJoint_GetCurrentLength(unpackJoint(joint));
}

std::vector<BodyId> World2D::overlapCircle(math::vec2 center, float radius, const QueryFilter& filter) const {
    if (!finite(center) || !finite(radius) || radius <= 0.0f) return {};
    const b2Vec2 c = v2(center);
    const b2ShapeProxy proxy = b2MakeProxy(&c, 1, std::min(radius, kMaxHalfSize));
    Overlaps o{&filter, {}};
    b2World_OverlapShape(m->world, b2ToPos({0.0f, 0.0f}), &proxy, queryFilter(filter), collectOverlap, &o);
    return std::move(o.bodies);
}

std::vector<BodyId> World2D::overlapBox(math::vec2 center, math::vec2 halfExtents, float angle,
                                        const QueryFilter& filter) const {
    if (!finite(center) || !finite(halfExtents) || !finite(angle) || halfExtents.x <= 0.0f || halfExtents.y <= 0.0f)
        return {};
    const b2Polygon box = b2MakeOffsetBox(sized(halfExtents.x), sized(halfExtents.y), v2(center), b2MakeRot(angle));
    const b2ShapeProxy proxy = b2MakeProxy(box.vertices, box.count, 0.0f);
    Overlaps o{&filter, {}};
    b2World_OverlapShape(m->world, b2ToPos({0.0f, 0.0f}), &proxy, queryFilter(filter), collectOverlap, &o);
    return std::move(o.bodies);
}

const std::vector<SensorEvent>& World2D::sensorEvents() const { return m->sensorEvents; }
const std::vector<ContactEvent>& World2D::contactEvents() const { return m->contactEvents; }
math::vec2 World2D::gravity() const { return v2(b2World_GetGravity(m->world)); }
void World2D::setGravity(math::vec2 g) {
    if (finite(g)) b2World_SetGravity(m->world, v2(g));
}

} // namespace ayana::physics
