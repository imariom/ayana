#include "ayana/scene/PhysicsSystem2D.h"

#include "ayana/core/Log.h"

#include <cmath>

namespace ayana::scene {

using namespace math;

namespace {

void addCollider(physics::World2D& world, physics::BodyId body, const Collider2D& c, vec2 scale) {
    const physics::ShapeDef def{c.density, c.friction, c.restitution, c.sensor};
    const vec2 offset{c.offset.x * scale.x, c.offset.y * scale.y};
    switch (c.shape) {
    case ColliderShape2D::Box:
        world.addBox(body, {std::abs(c.size.x * scale.x) * 0.5f, std::abs(c.size.y * scale.y) * 0.5f}, offset, 0.0f, def);
        break;
    case ColliderShape2D::Circle:
        world.addCircle(body, c.radius * std::max(std::abs(scale.x), std::abs(scale.y)), offset, def);
        break;
    case ColliderShape2D::Capsule: {
        // Vertical capsule: width = 2 * radius, height = total height.
        const float w = std::abs(c.size.x * scale.x), h = std::abs(c.size.y * scale.y);
        const float r = w * 0.5f;
        const float half = std::max(0.0f, h * 0.5f - r);
        world.addCapsule(body, {offset.x, offset.y - half}, {offset.x, offset.y + half}, r, def);
        break;
    }
    }
}

} // namespace

void PhysicsSystem2D::start(Scene& scene, vec2 gravity) {
    stop(scene);
    m_world = std::make_unique<physics::World2D>(gravity);
    for (const Entity& e : scene.entities())
        if (scene.isActiveInHierarchy(e.id)) addEntity(scene, e.id);
    usize bodies = 0;
    for (const auto& [id, list] : m_bodies) bodies += list.size();
    log::info("Physics started: {} bodies", bodies);
}

void PhysicsSystem2D::addEntity(Scene& scene, EntityId id) {
    Entity* ent = scene.get(id);
    if (!m_world || !ent || m_bodies.contains(id)) return;
    const mat4 w = scene.worldMatrix(id);
    const vec2 pos{w.cols[3].x, w.cols[3].y};
    const float angle = std::atan2(w.cols[0].y, w.cols[0].x);
    const vec2 scale{length(w.cols[0].xyz()), length(w.cols[1].xyz())};
    const u64 user = u64{id} + 1; // entity id + 1 (0 = none)
    std::vector<physics::BodyId>& list = m_bodies[id];

    // Disabled components count as absent (a disabled body with a collider is static).
    const bool hasCollider = ent->collider2D && ent->collider2D->enabled;
    const bool hasBody = ent->rigidBody2D && ent->rigidBody2D->enabled;
    if (hasCollider || hasBody) {
        physics::BodyDef def;
        def.position = pos;
        def.angle = angle;
        def.userData = user;
        if (hasBody) {
            def.type = ent->rigidBody2D->type;
            def.gravityScale = ent->rigidBody2D->gravityScale;
            def.linearDamping = ent->rigidBody2D->linearDamping;
            def.fixedRotation = ent->rigidBody2D->fixedRotation;
        } else {
            def.type = physics::BodyType::Static;
        }
        const physics::BodyId body = m_world->createBody(def);
        if (hasCollider) addCollider(*m_world, body, *ent->collider2D, scale);
        if (hasBody) ent->rigidBody2D->body = body;
        list.push_back(body);
    }
    if (ent->tilemap && ent->tilemap->enabled) {
        for (const TileLayer& layer : ent->tilemap->layers) {
            if (!layer.collision) continue;
            physics::BodyDef def;
            def.type = physics::BodyType::Static;
            def.position = pos;
            def.userData = user;
            const physics::BodyId body = m_world->createBody(def);
            for (const CellRect& r : mergeCells(layer)) {
                const vec2 half{static_cast<float>(r.x1 - r.x0 + 1) * 0.5f * scale.x,
                                static_cast<float>(r.y1 - r.y0 + 1) * 0.5f * scale.y};
                const vec2 center{static_cast<float>(r.x0) * scale.x + half.x, static_cast<float>(r.y0) * scale.y + half.y};
                m_world->addBox(body, half, center, 0.0f, {});
            }
            list.push_back(body);
        }
    }
    if (list.empty()) m_bodies.erase(id);
}

void PhysicsSystem2D::removeEntity(Scene& scene, EntityId id) {
    const auto it = m_bodies.find(id);
    if (!m_world || it == m_bodies.end()) return;
    for (physics::BodyId b : it->second) m_world->destroyBody(b);
    m_bodies.erase(it);
    if (Entity* e = scene.get(id); e && e->rigidBody2D) e->rigidBody2D->body = {};
}

void PhysicsSystem2D::syncTransform(const Scene& scene, EntityId id) {
    const auto it = m_bodies.find(id);
    if (!m_world || it == m_bodies.end()) return;
    const mat4 w = scene.worldMatrix(id);
    for (physics::BodyId b : it->second)
        m_world->setTransform(b, {w.cols[3].x, w.cols[3].y}, std::atan2(w.cols[0].y, w.cols[0].x));
}

void PhysicsSystem2D::stop(Scene& scene) {
    m_bodies.clear();
    if (!m_world) return;
    for (const Entity& e : scene.entities())
        if (Entity* ent = scene.get(e.id); ent && ent->rigidBody2D) ent->rigidBody2D->body = {};
    m_world.reset();
}

void PhysicsSystem2D::step(Scene& scene, float dt) {
    if (!m_world) return;
    m_world->step(dt);
    for (const Entity& e : scene.entities()) {
        const Entity* ent = scene.get(e.id);
        if (!ent->rigidBody2D || !m_world->isValid(ent->rigidBody2D->body)) continue;
        if (ent->rigidBody2D->type == physics::BodyType::Static) continue;
        const physics::BodyId b = ent->rigidBody2D->body;
        scene.setWorldPose2D(e.id, m_world->position(b), m_world->angle(b));
    }
}

EntityId PhysicsSystem2D::entityOf(physics::BodyId body) const {
    if (!m_world || !m_world->isValid(body)) return kNoEntity;
    const u64 data = m_world->userData(body);
    if (data == 0) return kNoEntity;
    return static_cast<EntityId>(data - 1);
}

physics::BodyId PhysicsSystem2D::bodyOf(EntityId id) const {
    const auto it = m_bodies.find(id);
    return it != m_bodies.end() && !it->second.empty() ? it->second.front() : physics::BodyId{};
}

} // namespace ayana::scene
