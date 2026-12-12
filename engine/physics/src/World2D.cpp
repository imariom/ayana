#include "ayana/physics/World2D.h"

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

bool accepts(const QueryFilter& f, b2ShapeId shape) {
    if (!f.triggers && b2Shape_IsSensor(shape)) return false;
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
    s.filter.maskBits = u64{d.mask} | kQueryBit;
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

struct World2D::Impl {
    b2WorldId world{};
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
    // Collect events produced by this step.
    const b2SensorEvents se = b2World_GetSensorEvents(m->world);
    for (int i = 0; i < se.beginCount; ++i) {
        const b2SensorBeginTouchEvent& e = se.beginEvents[i];
        if (b2Shape_IsValid(e.sensorShapeId) && b2Shape_IsValid(e.visitorShapeId))
            m->sensorEvents.push_back({pack(b2Shape_GetBody(e.sensorShapeId)), pack(b2Shape_GetBody(e.visitorShapeId)), true});
    }
    for (int i = 0; i < se.endCount; ++i) {
        const b2SensorEndTouchEvent& e = se.endEvents[i];
        if (b2Shape_IsValid(e.sensorShapeId) && b2Shape_IsValid(e.visitorShapeId))
            m->sensorEvents.push_back({pack(b2Shape_GetBody(e.sensorShapeId)), pack(b2Shape_GetBody(e.visitorShapeId)), false});
    }
    const b2ContactEvents ce = b2World_GetContactEvents(m->world);
    for (int i = 0; i < ce.beginCount; ++i) {
        const b2ContactBeginTouchEvent& e = ce.beginEvents[i];
        if (b2Shape_IsValid(e.shapeIdA) && b2Shape_IsValid(e.shapeIdB))
            m->contactEvents.push_back({pack(b2Shape_GetBody(e.shapeIdA)), pack(b2Shape_GetBody(e.shapeIdB)), true});
    }
    for (int i = 0; i < ce.endCount; ++i) {
        const b2ContactEndTouchEvent& e = ce.endEvents[i];
        if (b2Shape_IsValid(e.shapeIdA) && b2Shape_IsValid(e.shapeIdB))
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
