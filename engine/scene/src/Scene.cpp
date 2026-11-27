#include "ayana/scene/Scene.h"

#include <cmath>

namespace ayana::scene {

using namespace math;

EntityKind Entity::kind() const {
    if (camera) return EntityKind::Camera;
    if (light) return EntityKind::Light;
    if (meshRenderer) return EntityKind::Mesh;
    return EntityKind::Empty;
}

EntityId Scene::create(std::string name, EntityId parent) {
    Entity e;
    e.id = static_cast<EntityId>(m_entities.size());
    e.name = std::move(name);
    e.parent = parent;
    m_entities.push_back(std::move(e));
    return m_entities.back().id;
}

Entity* Scene::get(EntityId id) { return id < m_entities.size() ? &m_entities[id] : nullptr; }
const Entity* Scene::get(EntityId id) const { return id < m_entities.size() ? &m_entities[id] : nullptr; }

std::vector<EntityId> Scene::children(EntityId parent) const {
    std::vector<EntityId> out;
    for (const Entity& e : m_entities)
        if (e.parent == parent) out.push_back(e.id);
    return out;
}

mat4 Scene::worldMatrix(EntityId id) const {
    mat4 m = mat4::identity();
    for (const Entity* e = get(id); e; e = get(e->parent)) m = e->transform.local() * m;
    return m;
}

bool Scene::isActiveInHierarchy(EntityId id) const {
    for (const Entity* e = get(id); e; e = get(e->parent))
        if (!e->active) return false;
    return true;
}

void Scene::update(float dt) {
    for (Entity& e : m_entities) {
        if (!e.rotator || !isActiveInHierarchy(e.id)) continue;
        const quat delta = quat::fromAxisAngle(e.rotator->axis, radians(e.rotator->degreesPerSecond) * dt);
        e.transform.rotation = normalize(delta * e.transform.rotation);
    }
}

void Scene::buildRenderWorld(render::RenderWorld& out) const {
    out.clear();
    bool haveSun = false;
    for (const Entity& e : m_entities) {
        if (!isActiveInHierarchy(e.id)) continue;
        if (e.meshRenderer) {
            out.draws.push_back({e.meshRenderer->mesh, worldMatrix(e.id), e.meshRenderer->material});
        }
        if (e.light && !haveSun) {
            const mat4 w = worldMatrix(e.id);
            out.sun.direction = normalize(transformDir(w, {0.0f, 0.0f, -1.0f}));
            out.sun.color = e.light->color;
            out.sun.intensity = e.light->intensity;
            haveSun = true;
        }
    }
    if (!haveSun) out.sun.intensity = 0.0f;
}

bool Scene::applyMainCamera(render::Camera& camera) const {
    for (const Entity& e : m_entities) {
        if (!e.camera) continue;
        const mat4 w = worldMatrix(e.id);
        camera.position = transformPoint(w, {0, 0, 0});
        const vec3 fwd = normalize(transformDir(w, {0, 0, -1}));
        camera.pitch = std::asin(clamp(fwd.y, -1.0f, 1.0f));
        camera.yaw = std::atan2(-fwd.x, -fwd.z);
        camera.fovY = radians(e.camera->fovYDegrees);
        camera.nearPlane = e.camera->nearPlane;
        camera.farPlane = e.camera->farPlane;
        return true;
    }
    return false;
}

Scene Scene::makeDefault() {
    Scene s("Main");

    const EntityId cam = s.create("Main Camera");
    {
        Entity& e = *s.get(cam);
        e.camera = CameraComponent{};
        e.transform.position = {3.2f, 2.4f, 4.2f};
        // Look at the cube (slightly above the origin).
        const vec3 d = normalize(vec3{0.0f, 0.5f, 0.0f} - e.transform.position);
        const float pitch = std::asin(d.y);
        const float yaw = std::atan2(-d.x, -d.z);
        e.transform.rotation = quat::fromEuler({pitch, yaw, 0.0f});
    }

    const EntityId sun = s.create("Directional Light");
    {
        Entity& e = *s.get(sun);
        e.light = Light{};
        e.transform.position = {0.0f, 5.0f, 0.0f};
        e.transform.rotation = quat::fromEuler({radians(-48.0f), radians(35.0f), 0.0f});
    }

    const EntityId cube = s.create("Cube");
    {
        Entity& e = *s.get(cube);
        e.transform.position = {0.0f, 0.75f, 0.0f};
        e.transform.scale = {1.5f, 1.5f, 1.5f};
        MeshRenderer mr;
        mr.mesh = render::MeshId::Cube;
        mr.material.baseColor = {0.80f, 0.42f, 0.22f};
        mr.material.metallic = 0.0f;
        mr.material.roughness = 0.38f;
        e.meshRenderer = mr;
        e.rotator = Rotator{{0.25f, 1.0f, 0.1f}, 35.0f};
    }
    return s;
}

} // namespace ayana::scene
