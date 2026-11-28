#include "ayana/scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace ayana::scene {

using namespace math;

EntityKind Entity::kind() const {
    if (camera) return EntityKind::Camera;
    if (light) return EntityKind::Light;
    if (meshRenderer) return EntityKind::Mesh;
    if (sprite) return EntityKind::Sprite;
    if (tilemap) return EntityKind::Tilemap;
    return EntityKind::Empty;
}

const char* toString(ColliderShape2D shape) {
    switch (shape) {
    case ColliderShape2D::Box: return "Box";
    case ColliderShape2D::Circle: return "Circle";
    case ColliderShape2D::Capsule: return "Capsule";
    }
    return "?";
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
    e.id = m_nextId++;
    e.name = std::move(name);
    e.parent = get(parent) ? parent : kNoEntity;
    m_index[e.id] = static_cast<u32>(m_entities.size());
    m_entities.push_back(std::move(e));
    return m_entities.back().id;
}

Entity* Scene::get(EntityId id) {
    const auto it = m_index.find(id);
    return it != m_index.end() ? &m_entities[it->second] : nullptr;
}
const Entity* Scene::get(EntityId id) const {
    const auto it = m_index.find(id);
    return it != m_index.end() ? &m_entities[it->second] : nullptr;
}

void Scene::reindex() {
    m_index.clear();
    for (u32 i = 0; i < m_entities.size(); ++i) m_index[m_entities[i].id] = i;
}

bool Scene::isDescendantOf(EntityId id, EntityId ancestor) const {
    for (const Entity* e = get(id); e; e = get(e->parent))
        if (e->id == ancestor) return true;
    return false;
}

void Scene::destroy(EntityId id) {
    if (!get(id)) return;
    // Decide first, then erase: erase_if moves entities while it runs, which
    // would make isDescendantOf() walk a stale index (and could loop forever).
    std::unordered_set<EntityId> doomed;
    for (const Entity& e : m_entities)
        if (isDescendantOf(e.id, id)) doomed.insert(e.id);
    std::erase_if(m_entities, [&](const Entity& e) { return doomed.contains(e.id); });
    reindex();
}

bool Scene::setParent(EntityId id, EntityId parent, EntityId before, bool keepWorld) {
    Entity* e = get(id);
    if (!e || id == before) return false;
    if (parent != kNoEntity && (!get(parent) || isDescendantOf(parent, id))) return false;
    if (keepWorld) {
        const mat4 world = worldMatrix(id);
        const mat4 local = parent != kNoEntity ? inverse(worldMatrix(parent)) * world : world;
        // Decompose: translation, per-axis scale, then rotation from the normalized basis.
        const vec3 s{length(local.cols[0].xyz()), length(local.cols[1].xyz()), length(local.cols[2].xyz())};
        e->transform.position = local.cols[3].xyz();
        if (s.x > 1e-6f && s.y > 1e-6f && s.z > 1e-6f) {
            e->transform.scale = s;
            e->transform.rotation =
                quat::fromBasis(local.cols[0].xyz() / s.x, local.cols[1].xyz() / s.y, local.cols[2].xyz() / s.z);
        }
    }
    e->parent = parent;
    // Move the entity in the list: just before `before`, or to the end.
    Entity moved = std::move(m_entities[m_index[id]]);
    m_entities.erase(m_entities.begin() + m_index[id]);
    reindex();
    const auto it = m_index.find(before);
    const usize at = it != m_index.end() ? it->second : m_entities.size();
    m_entities.insert(m_entities.begin() + static_cast<std::ptrdiff_t>(at), std::move(moved));
    reindex();
    return true;
}

std::vector<Entity> Scene::subtree(EntityId id) const {
    std::vector<Entity> out;
    if (const Entity* root = get(id)) out.push_back(*root);
    for (usize i = 0; i < out.size(); ++i)
        for (const Entity& e : m_entities)
            if (e.parent == out[i].id) out.push_back(e);
    return out;
}

EntityId Scene::instantiate(const std::vector<Entity>& entities, EntityId parent) {
    if (entities.empty()) return kNoEntity;
    std::unordered_map<EntityId, EntityId> remap;
    EntityId root = kNoEntity;
    for (const Entity& src : entities) {
        Entity e = src;
        e.id = m_nextId++;
        remap[src.id] = e.id;
        if (root == kNoEntity) {
            root = e.id;
            e.parent = get(parent) ? parent : kNoEntity;
        } else {
            const auto it = remap.find(src.parent);
            e.parent = it != remap.end() ? it->second : root;
        }
        if (e.rigidBody2D) e.rigidBody2D->body = {}; // runtime handles
        if (e.audioSource) e.audioSource->voice = 0;
        m_index[e.id] = static_cast<u32>(m_entities.size());
        m_entities.push_back(std::move(e));
    }
    return root;
}

std::string Scene::uniqueName(const std::string& base, EntityId parent) const {
    // Strip an existing " (N)" suffix so duplicates of "Cube (1)" become "Cube (2)".
    std::string stem = base;
    if (const auto open = stem.rfind(" ("); open != std::string::npos && stem.back() == ')') {
        const std::string digits = stem.substr(open + 2, stem.size() - open - 3);
        if (!digits.empty() && std::all_of(digits.begin(), digits.end(), [](char ch) { return ch >= '0' && ch <= '9'; }))
            stem = stem.substr(0, open);
    }
    auto taken = [&](const std::string& n) {
        for (const Entity& e : m_entities)
            if (e.parent == parent && e.name == n) return true;
        return false;
    };
    if (!taken(stem)) return stem;
    for (int i = 1;; ++i) {
        std::string n = stem + " (" + std::to_string(i) + ")";
        if (!taken(n)) return n;
    }
}

EntityId Scene::duplicate(EntityId id) {
    const Entity* src = get(id);
    if (!src) return kNoEntity;
    const EntityId parent = src->parent;
    const std::string name = uniqueName(src->name, parent);
    // Place the copy right after the original among its siblings.
    EntityId nextSibling = kNoEntity;
    bool seen = false;
    for (const Entity& e : m_entities) {
        if (e.parent != parent) continue;
        if (seen) {
            nextSibling = e.id;
            break;
        }
        seen = e.id == id;
    }
    const EntityId copy = instantiate(subtree(id), parent);
    get(copy)->name = name;
    setParent(copy, parent, nextSibling, false);
    return copy;
}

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

void Scene::setWorldPose2D(EntityId id, vec2 position, float angle) {
    Entity* e = get(id);
    if (!e) return;
    const mat4 parentWorld = e->parent != kNoEntity ? worldMatrix(e->parent) : mat4::identity();
    const float worldZ = worldMatrix(id).cols[3].z;
    const mat4 invParent = inverse(parentWorld);
    const vec3 local = transformPoint(invParent, {position.x, position.y, worldZ});
    e->transform.position = local;
    // Parent rotation around z (2D): subtract it.
    const float parentAngle = std::atan2(parentWorld.cols[0].y, parentWorld.cols[0].x);
    e->transform.rotation = quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, angle - parentAngle);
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
        if (!e.rotator || !e.rotator->enabled || !isActiveInHierarchy(e.id)) continue;
        const quat delta = quat::fromAxisAngle(e.rotator->axis, radians(e.rotator->degreesPerSecond) * dt);
        e.transform.rotation = normalize(delta * e.transform.rotation);
    }
}

void Scene::buildRenderWorld(render::RenderWorld& out, render::TextureCache* textures, render::ModelCache* models) const {
    out.clear();
    bool haveSun = false;
    for (const Entity& e : m_entities) {
        if (!isActiveInHierarchy(e.id)) continue;
        if (e.sprite && e.sprite->enabled && textures) {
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
        if (e.meshRenderer && !e.meshRenderer->enabled) {
            // disabled: draws nothing
        } else if (e.meshRenderer && e.meshRenderer->model.empty()) {
            out.draws.push_back({e.meshRenderer->mesh, nullptr, worldMatrix(e.id), e.meshRenderer->material});
        } else if (e.meshRenderer && models) {
            const render::CachedModel* model = models->get(e.meshRenderer->model);
            if (model && !model->failed) {
                const mat4 w = worldMatrix(e.id);
                const vec3 tint = e.meshRenderer->material.baseColor;
                for (const render::CachedModel::Part& part : model->parts) {
                    render::Material m = part.material;
                    m.baseColor = m.baseColor * tint;
                    out.draws.push_back({render::MeshId::None, &part.mesh, w, m});
                }
            }
        }
        if (e.tilemap && e.tilemap->enabled && textures) {
            const Tilemap& tm = *e.tilemap;
            const render::CachedTexture* tex = textures->get(tm.tileset);
            if (tex && !tex->failed && tm.columns > 0 && tm.rows > 0) {
                const mat4 w = worldMatrix(e.id);
                const vec3 origin = w.cols[3].xyz();
                const vec2 scale{length(w.cols[0].xyz()), length(w.cols[1].xyz())};
                const float cw = 1.0f / static_cast<float>(tm.columns);
                const float ch = 1.0f / static_cast<float>(tm.rows);
                for (const TileLayer& layer : tm.layers) {
                    if (!layer.visible) continue;
                    layer.forEach([&](i32 x, i32 y, i32 tile) {
                        if (tile >= tm.tileCount()) return;
                        render::SpriteDraw d;
                        d.texture = tex->texture;
                        d.center = {origin.x + (static_cast<float>(x) + 0.5f) * scale.x,
                                    origin.y + (static_cast<float>(y) + 0.5f) * scale.y};
                        d.depth = origin.z;
                        d.size = scale;
                        const float u0 = static_cast<float>(tile % tm.columns) * cw;
                        const float v0 = static_cast<float>(tile / tm.columns) * ch;
                        d.uvRect = {u0, v0, u0 + cw, v0 + ch};
                        d.order = layer.order;
                        out.sprites.push_back(d);
                    });
                }
            }
        }
        if (e.light && e.light->enabled && !haveSun) {
            const mat4 w = worldMatrix(e.id);
            out.sun.direction = normalize(transformDir(w, {0.0f, 0.0f, -1.0f}));
            out.sun.color = e.light->color;
            out.sun.intensity = e.light->intensity;
            haveSun = true;
        }
    }
    if (!haveSun) out.sun.intensity = 0.0f;
}

bool Scene::mainCamera2D(render::Camera2D& out, float viewportHeightPoints) const {
    for (const Entity& e : m_entities) {
        if (!e.camera || !e.camera->enabled || e.camera->mode != CameraComponent::Mode::Orthographic2D ||
            !isActiveInHierarchy(e.id))
            continue;
        const mat4 w = worldMatrix(e.id);
        out.position = {w.cols[3].x, w.cols[3].y};
        out.pixelsPerUnit = e.camera->pixelsPerUnit;
        out.pixelPerfect = e.camera->pixelPerfect;
        out.zoom = std::max(1.0f, viewportHeightPoints / std::max(0.5f, e.camera->viewHeight));
        return true;
    }
    return false;
}

bool Scene::hasCamera2D() const {
    render::Camera2D unused;
    return mainCamera2D(unused, 100.0f);
}

bool Scene::applyMainCamera(render::Camera& camera) const {
    for (const Entity& e : m_entities) {
        if (!e.camera || !e.camera->enabled || !isActiveInHierarchy(e.id) ||
            e.camera->mode != CameraComponent::Mode::Perspective)
            continue;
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
        e.rotator = Rotator{.axis = {0.25f, 1.0f, 0.1f}, .degreesPerSecond = 35.0f};
    }
    // Imported glTF models (Assets/Models, generated by tools/gen_sample_models.py).
    auto model = [&](const char* name, const char* path, vec3 pos, float scale, float yawDeg) {
        const EntityId id = s.create(name);
        Entity& e = *s.get(id);
        e.transform.position = pos;
        e.transform.scale = {scale, scale, scale};
        e.transform.rotation = quat::fromAxisAngle({0, 1, 0}, radians(yawDeg));
        MeshRenderer mr;
        mr.model = path;
        mr.material.baseColor = {1, 1, 1}; // no tint
        e.meshRenderer = mr;
    };
    model("Tree", "Models/tree.gltf", {-2.2f, 0.0f, 0.6f}, 1.6f, 0.0f);
    model("Tree (1)", "Models/tree.gltf", {-3.0f, 0.0f, -0.9f}, 1.2f, 40.0f);
    model("Rock", "Models/rock.glb", {1.9f, 0.0f, 1.0f}, 1.0f, 25.0f);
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
        sprite("Sky", {0.0f, 3.5f, -0.1f}, sky);
    }
    {
        // Tile indices in Textures/tileset.png (8 x 4 cells, see tools/gen_sample_art.py).
        enum : i32 { Grass = 0, Dirt = 1, Stone = 2, GrassL = 3, GrassR = 4, DirtDeep = 5, StoneBrick = 6,
                     PlatL = 8, PlatM = 9, PlatR = 10, Crate = 11, Bonus = 13, Flower = 16, Bush = 17,
                     Rock = 18, Sign = 19, Mushroom = 20 };
        Tilemap tm;
        tm.tileset = "Textures/tileset.png";
        TileLayer back;
        back.name = "Background";
        back.order = -10;
        back.fillRect(-9, 0, -7, 3, StoneBrick);
        TileLayer ground;
        ground.name = "Ground";
        ground.order = 0;
        ground.fillRect(-10, -1, 10, -1, Grass);
        ground.set(-10, -1, GrassL);
        ground.set(10, -1, GrassR);
        ground.fillRect(-10, -3, 10, -2, Dirt);
        ground.fillRect(-10, -4, 10, -4, DirtDeep);
        ground.set(-1, 2, PlatL);
        ground.set(0, 2, PlatM);
        ground.set(1, 2, PlatM);
        ground.set(2, 2, PlatR);
        ground.set(5, 0, Crate);
        ground.set(-5, 3, Bonus);
        TileLayer decor;
        decor.name = "Decor";
        decor.order = 5;
        decor.set(-8, 0, Flower);
        decor.set(-6, 0, Bush);
        decor.set(-2, 0, Rock);
        decor.set(7, 0, Sign);
        decor.set(8, 0, Mushroom);
        decor.set(2, 0, Flower);
        ground.collision = true;
        tm.layers = {back, ground, decor};
        tm.activeLayer = 1;
        const EntityId level = s.create("Level", demo);
        s.get(level)->tilemap = std::move(tm);
    }
    {
        SpriteRenderer p;
        p.texture = "Textures/player.png";
        p.columns = 6;
        p.firstFrame = 1;
        p.frameCount = 4;
        p.fps = 8.0f;
        const EntityId player = sprite("Player", {-3.5f, 0.5f, 0.0f}, p);
        s.get(player)->rigidBody2D = RigidBody2D{};
        Collider2D col;
        col.shape = ColliderShape2D::Capsule;
        col.size = {0.5f, 0.9f};
        col.offset = {0.0f, -0.05f};
        col.friction = 0.0f;
        s.get(player)->collider2D = col;
        s.get(player)->script = LuaScript{"Scripts/player.lua", true};
    }
    for (int i = 0; i < 3; ++i) {
        SpriteRenderer c;
        c.texture = "Textures/coin.png";
        c.columns = 4;
        c.frameCount = 4;
        c.fps = 8.0f;
        c.time = 0.12f * static_cast<float>(i);
        const EntityId coin = sprite("Coin", {static_cast<float>(i) - 0.0f, 3.5f, 0.0f}, c);
        Collider2D trigger;
        trigger.shape = ColliderShape2D::Circle;
        trigger.radius = 0.3f;
        trigger.sensor = true;
        s.get(coin)->collider2D = trigger;
        s.get(coin)->script = LuaScript{"Scripts/coin.lua", true};
    }
    {
        SpriteRenderer sl;
        sl.texture = "Textures/slime.png";
        sl.columns = 2;
        sl.frameCount = 2;
        sl.fps = 3.0f;
        sl.flipX = true;
        const EntityId slime = sprite("Slime", {3.0f, 0.5f, 0.0f}, sl);
        s.get(slime)->rigidBody2D = RigidBody2D{};
        Collider2D col;
        col.size = {0.8f, 0.55f};
        col.offset = {0.0f, -0.2f};
        s.get(slime)->collider2D = col;
        s.get(slime)->script = LuaScript{"Scripts/slime.lua", true};
    }
    {
        // Background music, started by Play.
        const EntityId music = s.create("Music", demo);
        AudioSource src;
        src.clip = "Audio/music.wav";
        src.volume = 0.35f;
        src.loop = true;
        s.get(music)->audioSource = src;
    }
    // Crates that fall onto the level when physics runs.
    for (int i = 0; i < 3; ++i) {
        SpriteRenderer cr;
        cr.texture = "Textures/tileset.png";
        cr.columns = 8;
        cr.rows = 4;
        cr.firstFrame = 11; // crate tile
        const EntityId crate = sprite("Crate", {0.6f * static_cast<float>(i) + 0.2f, 6.0f + 1.2f * static_cast<float>(i), 0.0f}, cr);
        RigidBody2D rb;
        rb.fixedRotation = false;
        s.get(crate)->rigidBody2D = rb;
        s.get(crate)->collider2D = Collider2D{};
    }
    return s;
}

} // namespace ayana::scene
