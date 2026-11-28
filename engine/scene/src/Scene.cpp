#include "ayana/scene/Scene.h"

#include <algorithm>
#include <cmath>

namespace ayana::scene {

using namespace math;

EntityKind Entity::kind() const {
    if (camera) return EntityKind::Camera;
    if (light) return EntityKind::Light;
    if (meshRenderer) return EntityKind::Mesh;
    if (sprite) return EntityKind::Sprite;
    return EntityKind::Empty;
}

i32 SpriteRenderer::currentFrame() const {
    const i32 cells = std::max(1, columns * rows);
    const i32 count = std::max(1, frameCount);
    const i32 offset = fps > 0.0f ? static_cast<i32>(time * fps) % count : 0;
    return std::clamp(firstFrame + offset, 0, cells - 1);
}

namespace {
float srgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
} // namespace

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
    for (Entity& e : m_entities)
        if (e.sprite && e.sprite->fps > 0.0f) e.sprite->time += dt;
    for (Entity& e : m_entities) {
        if (!e.rotator || !isActiveInHierarchy(e.id)) continue;
        const quat delta = quat::fromAxisAngle(e.rotator->axis, radians(e.rotator->degreesPerSecond) * dt);
        e.transform.rotation = normalize(delta * e.transform.rotation);
    }
}

void Scene::buildRenderWorld(render::RenderWorld& out, render::TextureCache* textures) const {
    out.clear();
    bool haveSun = false;
    for (const Entity& e : m_entities) {
        if (!isActiveInHierarchy(e.id)) continue;
        if (e.sprite && textures) {
            const SpriteRenderer& s = *e.sprite;
            const render::CachedTexture* tex = textures->get(s.texture);
            if (tex && !tex->failed) {
                const mat4 w = worldMatrix(e.id);
                const i32 cols = std::max(1, s.columns), rows = std::max(1, s.rows);
                const i32 frame = s.currentFrame();
                const float fw = static_cast<float>(tex->width) / static_cast<float>(cols);
                const float fh = static_cast<float>(tex->height) / static_cast<float>(rows);
                const vec3 scale{length(w.cols[0].xyz()), length(w.cols[1].xyz()), 1.0f};
                render::SpriteDraw d;
                d.texture = tex->texture;
                d.center = {w.cols[3].x, w.cols[3].y};
                d.depth = w.cols[3].z;
                d.size = {fw / s.pixelsPerUnit * scale.x * (s.flipX ? -1.0f : 1.0f), fh / s.pixelsPerUnit * scale.y};
                d.rotation = std::atan2(w.cols[0].y, w.cols[0].x);
                const float u0 = static_cast<float>(frame % cols) / static_cast<float>(cols);
                const float v0 = static_cast<float>(frame / cols) / static_cast<float>(rows);
                d.uvRect = {u0, v0, u0 + 1.0f / static_cast<float>(cols), v0 + 1.0f / static_cast<float>(rows)};
                d.color = {srgbToLinear(s.color.x), srgbToLinear(s.color.y), srgbToLinear(s.color.z), s.color.w};
                d.order = s.order;
                out.sprites.push_back(d);
            }
        }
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
    // A small 2D demo on the z = -4 plane (visible in both the 3D and 2D views).
    const EntityId demo = s.create("2D Demo");
    s.get(demo)->transform.position = {0.0f, 0.0f, -4.0f};
    auto sprite = [&](const char* name, vec3 pos, SpriteRenderer sr) {
        const EntityId id = s.create(name, demo);
        Entity& e = *s.get(id);
        e.transform.position = pos;
        e.sprite = std::move(sr);
        return id;
    };
    {
        SpriteRenderer sky;
        sky.texture = "Textures/sky.png";
        sky.order = -100;
        sprite("Sky", {0.0f, 3.0f, -0.1f}, sky);
    }
    {
        SpriteRenderer p;
        p.texture = "Textures/player.png";
        p.columns = 6;
        p.firstFrame = 1;
        p.frameCount = 4;
        p.fps = 8.0f;
        sprite("Player", {-3.0f, 0.5f, 0.0f}, p);
    }
    for (int i = 0; i < 3; ++i) {
        SpriteRenderer c;
        c.texture = "Textures/coin.png";
        c.columns = 4;
        c.frameCount = 4;
        c.fps = 8.0f;
        c.time = 0.12f * static_cast<float>(i);
        sprite("Coin", {static_cast<float>(i) - 1.0f, 2.0f, 0.0f}, c);
    }
    {
        SpriteRenderer sl;
        sl.texture = "Textures/slime.png";
        sl.columns = 2;
        sl.frameCount = 2;
        sl.fps = 3.0f;
        sl.flipX = true;
        sprite("Slime", {3.0f, 0.5f, 0.0f}, sl);
    }
    return s;
}

} // namespace ayana::scene
