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

b2ShapeDef shapeDef(const ShapeDef& d) {
    b2ShapeDef s = b2DefaultShapeDef();
    s.density = atLeastZero(d.density);
    s.material.friction = atLeastZero(d.friction);
    s.material.restitution = atLeastZero(d.restitution);
    s.isSensor = d.sensor;
    s.filter.categoryBits = d.category;
    s.filter.maskBits = d.mask;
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
}

World2D::~World2D() { b2DestroyWorld(m->world); }

BodyId World2D::createBody(const BodyDef& d) {
    b2BodyDef def = b2DefaultBodyDef();
    def.type = d.type == BodyType::Static ? b2_staticBody : d.type == BodyType::Kinematic ? b2_kinematicBody : b2_dynamicBody;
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
    if (finite(position) && finite(angle)) b2Body_SetTransform(unpack(body), b2ToPos(v2(position)), b2MakeRot(angle));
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
bool World2D::isValid(BodyId body) const { return body.valid() && b2Body_IsValid(unpack(body)); }

std::optional<RayHit> World2D::raycast(math::vec2 from, math::vec2 to) const {
    if (!finite(from) || !finite(to) || !finite(to - from)) return std::nullopt;
    const b2RayResult r = b2World_CastRayClosest(m->world, b2ToPos(v2(from)), v2(to - from), b2DefaultQueryFilter());
    if (!r.hit) return std::nullopt;
    return RayHit{pack(b2Shape_GetBody(r.shapeId)), v2(r.point), v2(r.normal), r.fraction};
}

const std::vector<SensorEvent>& World2D::sensorEvents() const { return m->sensorEvents; }
const std::vector<ContactEvent>& World2D::contactEvents() const { return m->contactEvents; }
math::vec2 World2D::gravity() const { return v2(b2World_GetGravity(m->world)); }
void World2D::setGravity(math::vec2 g) {
    if (finite(g)) b2World_SetGravity(m->world, v2(g));
}

} // namespace ayana::physics
