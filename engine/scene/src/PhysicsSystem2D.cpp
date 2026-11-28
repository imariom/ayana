#include "ayana/scene/PhysicsSystem2D.h"

#include "ayana/core/Log.h"

#include <cmath>

namespace ayana::scene {

using namespace math;

namespace {

// Entity ids are stored in body user data as id + 1 (0 = no entity).
constexpr u64 kTilemapBody = ~0ull;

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
    usize bodies = 0, tileShapes = 0;
    for (const Entity& e : scene.entities()) {
        if (!scene.isActiveInHierarchy(e.id)) continue;
        Entity& ent = *scene.get(e.id);
        const mat4 w = scene.worldMatrix(e.id);
        const vec2 pos{w.cols[3].x, w.cols[3].y};
        const float angle = std::atan2(w.cols[0].y, w.cols[0].x);
        const vec2 scale{length(w.cols[0].xyz()), length(w.cols[1].xyz())};

        if (ent.collider2D || ent.rigidBody2D) {
            physics::BodyDef def;
            def.position = pos;
            def.angle = angle;
            def.userData = u64{e.id} + 1;
            if (ent.rigidBody2D) {
                def.type = ent.rigidBody2D->type;
                def.gravityScale = ent.rigidBody2D->gravityScale;
                def.linearDamping = ent.rigidBody2D->linearDamping;
                def.fixedRotation = ent.rigidBody2D->fixedRotation;
            } else {
                def.type = physics::BodyType::Static;
            }
            const physics::BodyId body = m_world->createBody(def);
            if (ent.collider2D) addCollider(*m_world, body, *ent.collider2D, scale);
            if (ent.rigidBody2D) ent.rigidBody2D->body = body;
            ++bodies;
        }
        if (ent.tilemap) {
            for (const TileLayer& layer : ent.tilemap->layers) {
                if (!layer.collision) continue;
                physics::BodyDef def;
                def.type = physics::BodyType::Static;
                def.position = pos;
                def.userData = kTilemapBody;
                const physics::BodyId body = m_world->createBody(def);
                for (const CellRect& r : mergeCells(layer)) {
                    const vec2 half{static_cast<float>(r.x1 - r.x0 + 1) * 0.5f * scale.x,
                                    static_cast<float>(r.y1 - r.y0 + 1) * 0.5f * scale.y};
                    const vec2 center{static_cast<float>(r.x0) * scale.x + half.x, static_cast<float>(r.y0) * scale.y + half.y};
                    m_world->addBox(body, half, center, 0.0f, {});
                    ++tileShapes;
                }
                ++bodies;
            }
        }
    }
    log::info("Physics started: {} bodies, {} tilemap shapes", bodies, tileShapes);
}

void PhysicsSystem2D::stop(Scene& scene) {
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
    if (data == 0 || data == kTilemapBody) return kNoEntity;
    return static_cast<EntityId>(data - 1);
}

} // namespace ayana::scene
