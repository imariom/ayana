#include "ayana/scene/LightQueries.h"
#include "ayana/scene/PixelWorld.h"
#include "ayana/scene/PhysicsSystem2D.h"
#include "ayana/scene/Shape2D.h"

#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"

#include <ayana/physics/Character.h>
#include <ayana/physics/Polygon.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ayana::scene {

using namespace math;

namespace {

physics::ShapeDef layerShape(const physics::LayerMasks& layers, i32 layer) {
    const usize l = static_cast<usize>(std::clamp(layer, 0, physics::kLayerCount - 1));
    physics::ShapeDef def;
    def.category = static_cast<u16>(1u << l);
    def.mask = layers[l];
    return def;
}

physics::ShapeDef materialOf(const Collider2D& c, physics::ShapeDef def, const PhysicsSettings2D& settings);

// A polygon collider's corners in the body's space.
std::vector<vec2> polygonOf(const Collider2D& c, vec2 scale) {
    std::vector<vec2> out;
    for (const vec2 p : c.points) out.push_back({(c.offset.x + p.x) * scale.x, (c.offset.y + p.y) * scale.y});
    return out;
}

// What a shape with holes (D-461) is made of, in the body's space: the edges, and the convex pieces between them.
std::vector<vec2> scaled(std::span<const vec2> points, vec2 by) {
    std::vector<vec2> out;
    for (const vec2 p : points) out.push_back({p.x * by.x, p.y * by.y});
    return out;
}
std::vector<std::vector<vec2>> piecesOf(const ShapeRegion& region, vec2 scale) { return physics::convexPieces(scaled(region.points, scale), region.triangles); }

void addCollider(physics::World2D& world, physics::BodyId body, const Collider2D& c, vec2 scale, physics::ShapeDef def,
                 const PhysicsSettings2D& settings) {
    def = materialOf(c, def, settings);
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
    case ColliderShape2D::Polygon:
        if (c.region) world.addPieces(body, piecesOf(*c.region, scale), def);
        else world.addPolygon(body, polygonOf(c, scale), def);
        break;
    case ColliderShape2D::Outline: { // the line of a shape without an inside (colliderAsMade): a rounded piece from each point to the next
        const std::vector<vec2> p = polygonOf(c, scale);
        const float by = std::max(scale.x, scale.y);
        const auto radius = [&](usize i) { return (c.radii.size() == p.size() ? c.radii[i] : c.radius) * by; };
        for (usize i = 0; i + 1 < p.size(); ++i) {
            const float from = radius(i), to = radius(i + 1);
            const vec2 way = p[i + 1] - p[i];
            const float l = length(way);
            if (std::abs(from - to) < 1e-4f || !(l > 1e-4f)) {
                world.addCapsule(body, p[i], p[i + 1], std::max(from, to), def);
                continue;
            }
            // One that changes width (D-461) is a wedge, round at its ends.
            const vec2 side{-way.y / l, way.x / l};
            const std::vector<vec2> wedge{p[i] - side * from, p[i + 1] - side * to, p[i + 1] + side * to, p[i] + side * from};
            world.addPieces(body, {&wedge, 1}, def);
            world.addCircle(body, from, p[i], def);
            if (i + 2 == p.size() || std::abs(to - radius(i + 2)) < 1e-4f) world.addCircle(body, to, p[i + 1], def);
        }
        break;
    }
    }
}

// A shape that stays where it is (D-379): what rolls or walks over it follows its edge, as with tiles, and doesn't catch where the pieces
// that it's cut into meet. Those are for queries.
void addGround(physics::World2D& world, physics::BodyId body, const Collider2D& c, vec2 scale, physics::ShapeDef def, const PhysicsSettings2D& settings) {
    def = materialOf(c, def, settings);
    if (c.region) {
        bool all = true;
        for (const std::vector<vec2>& ring : c.region->rings) {
            std::vector<vec2> edge; // physics takes no corners closer than a centimeter
            for (const vec2 p : scaled(ring, scale))
                if (edge.empty() || length(p - edge.back()) >= 0.03f) edge.push_back(p);
            while (edge.size() > 3 && length(edge.front() - edge.back()) < 0.03f) edge.pop_back();
            if (edge.size() == 3) edge.push_back((edge[2] + edge[0]) * 0.5f); // it takes four or more
            all = world.addOutline(body, edge, def) && all;
        }
        if (all) def.use = physics::ShapeUse::Queries;
        world.addPieces(body, piecesOf(*c.region, scale), def);
        return;
    }
    const std::vector<vec2> p = polygonOf(c, scale);
    if (!world.addOutline(body, p, def)) {
        world.addPolygon(body, p, def);
        return;
    }
    def.use = physics::ShapeUse::Queries;
    world.addPolygon(body, p, def);
}

// Tile ground (D-216). Bodies meet its outline, which has no seams to catch on. An outline is hollow, though, so queries
// see boxes instead, and smaller boxes inside push out what ends up in the ground, such as a crate under a new tile.
void addTiles(physics::World2D& world, physics::BodyId body, const TileLayer& cells, const TileGrid& grid, vec2 scale, const physics::ShapeDef& def) {
    const std::vector<std::vector<CellCorner>> loops = outlineCells(cells, grid);
    const bool outlined = std::min(scale.x, scale.y) > 0.02f; // smaller than physics can tell apart
    if (outlined)
        for (const std::vector<CellCorner>& loop : loops) {
            std::vector<vec2> points;
            for (const CellCorner& c : loop) {
                const vec2 p = grid.point(c);
                points.push_back({p.x * scale.x, p.y * scale.y});
            }
            world.addOutline(body, points, def);
        }
    physics::ShapeDef seen = def, inside = def;
    if (outlined) {
        seen.use = physics::ShapeUse::Queries;
        inside.use = physics::ShapeUse::Contacts;
    }
    const float inset = std::min(0.1f, 0.2f * std::min(scale.x, scale.y));
    if (!grid.square()) {
        const auto add = [&](float smaller, const physics::ShapeDef& use) {
            for (std::vector<vec2>& shape : cellShapes(cells, grid, smaller)) {
                for (vec2& p : shape) p = {p.x * scale.x, p.y * scale.y};
                world.addPolygon(body, shape, use);
            }
        };
        add(0.0f, seen);
        if (outlined) add(0.1f, inside);
        return;
    }
    for (const CellRect& r : mergeCells(cells)) {
        const vec2 half{static_cast<float>(r.x1 - r.x0 + 1) * 0.5f * scale.x, static_cast<float>(r.y1 - r.y0 + 1) * 0.5f * scale.y};
        const vec2 center{static_cast<float>(r.x0) * scale.x + half.x, static_cast<float>(r.y0) * scale.y + half.y};
        world.addBox(body, half, center, 0.0f, seen);
        if (outlined) world.addBox(body, {half.x - inset, half.y - inset}, center, 0.0f, inside);
    }
}

bool finite(vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); }

// The controller that moves the object (D-215), when it has everything that takes.
const CharacterController2D* characterOf(const Scene& scene, EntityId id) {
    const CharacterController2D* c = scene.get<CharacterController2D>(id);
    const RigidBody2D* rb = scene.get<RigidBody2D>(id);
    const Collider2D* collider = scene.get<Collider2D>(id);
    const bool moves = c && c->enabled && rb && rb->enabled && rb->type != physics::BodyType::Static && collider && collider->enabled;
    return moves ? c : nullptr;
}

// The body's settings as physics takes them: a character's is moved, not pushed.
RigidBody2D effectiveBody(const Scene& scene, EntityId id, RigidBody2D rb) {
    if (characterOf(scene, id)) rb.type = physics::BodyType::Kinematic;
    return rb;
}

physics::RoundShape characterShape(const Collider2D& c, vec2 scale, float angle) {
    const float cs = std::cos(angle), sn = std::sin(angle);
    const auto turn = [&](vec2 p) { return vec2{p.x * cs - p.y * sn, p.x * sn + p.y * cs}; };
    vec2 offset{c.offset.x * scale.x, c.offset.y * scale.y}, half{std::abs(c.size.x * scale.x) * 0.5f, std::abs(c.size.y * scale.y) * 0.5f};
    physics::RoundShape shape;
    switch (c.shape) {
    case ColliderShape2D::Circle: shape = physics::roundCircle(c.radius * std::max(std::abs(scale.x), std::abs(scale.y)), offset); break;
    case ColliderShape2D::Capsule: {
        const float up = std::max(0.0f, half.y - half.x);
        shape = physics::roundCapsule({offset.x, offset.y - up}, {offset.x, offset.y + up}, half.x);
        break;
    }
    case ColliderShape2D::Outline:
    case ColliderShape2D::Polygon:
        if (const std::vector<vec2> points = c.region ? scaled(c.region->points, scale) : polygonOf(c, scale); !points.empty()) {
            vec2 lo = points[0], hi = points[0];
            for (const vec2 p : points) {
                lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
                hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
            }
            offset = (lo + hi) * 0.5f;
            half = (hi - lo) * 0.5f;
        }
        [[fallthrough]];
    case ColliderShape2D::Box: shape = physics::roundBox(half, offset); break;
    }
    for (vec2& p : shape.points) p = turn(p);
    return shape;
}

physics::BodyDef bodyDef(const RigidBody2D& rb) {
    physics::BodyDef def;
    def.type = rb.type;
    def.gravityScale = rb.gravityScale;
    def.linearDamping = rb.linearDamping;
    def.angularDamping = rb.angularDamping;
    def.fixedRotation = rb.fixedRotation;
    def.bullet = rb.continuous;
    return def;
}

const assets::PhysicsMaterialSetting* findMaterial(const PhysicsSettings2D& settings, std::string_view name) {
    for (const assets::PhysicsMaterialSetting& m : settings.materials)
        if (m.name == name) return &m;
    return nullptr;
}

physics::ShapeDef materialOf(const Collider2D& c, physics::ShapeDef def, const PhysicsSettings2D& settings) {
    const assets::PhysicsMaterialSetting* m = c.material.empty() ? nullptr : findMaterial(settings, c.material);
    def.density = m ? m->density : c.density;
    def.friction = m ? m->friction : c.friction;
    def.restitution = m ? m->bounciness : c.restitution;
    def.sensor = c.sensor;
    def.oneWay = c.oneWay;
    return def;
}

bool sameBody(const RigidBody2D& a, const RigidBody2D& b) {
    return a.type == b.type && a.gravityScale == b.gravityScale && a.linearDamping == b.linearDamping &&
           a.angularDamping == b.angularDamping && a.fixedRotation == b.fixedRotation && a.continuous == b.continuous;
}
bool sameGeometry(const Collider2D& a, const Collider2D& b) {
    return a.shape == b.shape && a.size == b.size && a.radius == b.radius && a.offset == b.offset && a.sensor == b.sensor &&
           a.oneWay == b.oneWay && ((a.shape != ColliderShape2D::Polygon && a.shape != ColliderShape2D::Outline) || (a.points == b.points && a.region == b.region && a.radii == b.radii));
}
bool sameMaterial(const Collider2D& a, const Collider2D& b) {
    return a.friction == b.friction && a.restitution == b.restitution && a.density == b.density && a.material == b.material;
}
bool near(float a, float b) {
    if (!std::isfinite(a) || !std::isfinite(b)) return a == b || (std::isnan(a) && std::isnan(b)); // no change
    return std::abs(a - b) <= 1e-5f * std::max(1.0f, std::abs(a));
}
bool near(vec2 a, vec2 b) { return near(a.x, b.x) && near(a.y, b.y); }

// What's wrong with a collider's size, or null. The physics world clamps it to something tiny; this names it.
const char* sizeProblem(const Collider2D& c, vec2 scale) {
    constexpr float kTiny = 0.01f;
    const auto usable = [](float v) { return std::isfinite(v) && v >= kTiny; };
    if (!finite(c.offset)) return "its collider's offset isn't a number";
    if (c.shape == ColliderShape2D::Circle) {
        if (!std::isfinite(c.radius) || c.radius <= 0.0f) return "its circle collider's radius isn't above zero";
        if (!usable(c.radius * std::max(std::abs(scale.x), std::abs(scale.y))))
            return "its circle collider has no size (check the object's scale)";
        return nullptr;
    }
    if (c.shape == ColliderShape2D::Outline) return c.points.size() < 2 ? "its Outline collider needs a Shape 2D on the same object, with a size" : nullptr;
    if (c.shape == ColliderShape2D::Polygon && c.region) return c.region->triangles.empty() ? "its holes leave nothing of it" : nullptr;
    if (c.shape == ColliderShape2D::Polygon)
        return physics::convexPieces(polygonOf(c, scale)).empty()
                   ? "its polygon collider can't be used: it needs three corners or more, and edges that don't cross"
                   : nullptr;
    if (!usable(std::abs(c.size.x * scale.x)) || !usable(std::abs(c.size.y * scale.y)))
        return "its collider has no size (check the collider's size and the object's scale)";
    return nullptr;
}

} // namespace

void PhysicsSystem2D::start(Scene& scene, vec2 gravity, const physics::LayerMasks& layers) {
    PhysicsSettings2D settings;
    settings.gravity = gravity;
    settings.layers = layers;
    start(scene, settings);
}

void PhysicsSystem2D::start(Scene& scene, const PhysicsSettings2D& settings) {
    stop(scene);
    m_settings = settings;
    m_world = std::make_unique<physics::World2D>(settings.gravity);
    // Only what has physics, as syncActive() adds later ones: tracking every object made syncChanges() describe
    // each plain sprite every frame (polish 6.5).
    for (const EntityId id : scene.all())
        if ((scene.has<Collider2D>(id) || scene.has<RigidBody2D>(id) || scene.has<Tilemap>(id)) &&
            scene.isActiveInHierarchy(id))
            addEntity(scene, id);
    syncJoints(scene); // once every body is made
    usize bodies = 0;
    for (const auto& [id, list] : m_bodies) bodies += list.size();
    log::info("Physics started: {} bodies", bodies);
}

void PhysicsSystem2D::addEntity(Scene& scene, EntityId id) {
    if (!m_world || !scene.exists(id) || m_bodies.contains(id)) return;
    m_added.insert(id);
    const Collider2D* own = scene.get<Collider2D>(id);
    const Collider2D made = own ? colliderAsMade(scene, id, *own) : Collider2D{};
    const Collider2D* collider = own ? &made : nullptr;
    RigidBody2D* rb = scene.get<RigidBody2D>(id);
    const Tilemap* tilemap = scene.get<Tilemap>(id);
    const mat4 w = scene.worldMatrix(id);
    const vec2 pos{w.cols[3].x, w.cols[3].y};
    const float angle = scene.worldAngle2D(id);
    const vec2 scale{length(w.cols[0].xyz()), length(w.cols[1].xyz())};
    if (!finite(pos) || !std::isfinite(angle) || !finite(scale)) {
        if (collider || rb || tilemap)
            log::warn("Physics: '{}' has a position, rotation or scale that isn't a number, so it gets no physics",
                      scene.name(id));
        m_built[id] = describe(scene, id); // as it is, so the warning isn't repeated every frame
        m_built[id].skipped = true;
        return;
    }
    const u64 user = id.bits(); // never 0: generations start at 1
    std::vector<physics::BodyId>& list = m_bodies[id];
    const physics::ShapeDef layerDef = layerShape(m_settings.layers, scene.info(id).layer);

    // Disabled components count as absent (a disabled body with a collider is static).
    const bool hasCollider = collider && collider->enabled;
    const bool hasBody = rb && rb->enabled;
    if (hasCollider)
        if (const char* problem = sizeProblem(*collider, scale))
            log::warn("Physics: '{}': {}", scene.name(id), problem);
    if (hasCollider || hasBody) {
        physics::BodyDef def = hasBody ? bodyDef(effectiveBody(scene, id, *rb)) : physics::BodyDef{.type = physics::BodyType::Static};
        def.position = pos;
        def.angle = angle;
        def.userData = user;
        const physics::BodyId body = m_world->createBody(def);
        const bool ground = hasCollider && own->shape == ColliderShape2D::Outline && made.shape == ColliderShape2D::Polygon && def.type == physics::BodyType::Static && !made.sensor && !made.oneWay;
        if (ground) addGround(*m_world, body, made, scale, layerDef, m_settings);
        else if (hasCollider) addCollider(*m_world, body, *collider, scale, layerDef, m_settings);
        if (hasBody) rb->body = body;
        list.push_back(body);
    }
    if (tilemap && tilemap->enabled) {
        TileLayer solid; // every layer with collision, so there's no seam where one takes over from another
        for (const TileLayer& layer : tilemap->layers)
            if (layer.collision) layer.forEach([&](i32 x, i32 y, i32 tile) { solid.set(x, y, tile); });
        if (solid.size() > 0) {
            physics::BodyDef def;
            def.type = physics::BodyType::Static;
            def.position = pos;
            def.userData = user;
            const physics::BodyId body = m_world->createBody(def);
            addTiles(*m_world, body, solid, tilemap->cells(), scale, layerDef);
            list.push_back(body);
        }
    }
    if (list.empty()) m_bodies.erase(id);
    m_built[id] = describe(scene, id);
}

PhysicsSystem2D::Built PhysicsSystem2D::describe(const Scene& scene, EntityId id) const {
    Built b;
    const Collider2D* collider = scene.get<Collider2D>(id);
    const RigidBody2D* rb = scene.get<RigidBody2D>(id);
    b.hasCollider = collider && collider->enabled;
    b.hasBody = rb && rb->enabled;
    if (b.hasCollider) b.collider = colliderAsMade(scene, id, *collider), b.outline = collider->shape == ColliderShape2D::Outline;
    if (b.hasBody) b.body = effectiveBody(scene, id, *rb);
    b.layer = scene.info(id).layer;
    const mat4 w = scene.worldMatrix(id);
    b.scale = {length(w.cols[0].xyz()), length(w.cols[1].xyz())};
    b.position = {w.cols[3].x, w.cols[3].y};
    b.angle = scene.worldAngle2D(id);
    return b;
}

void PhysicsSystem2D::rememberPose(const Scene& scene, EntityId id) {
    const auto it = m_built.find(id);
    if (it == m_built.end()) return;
    const mat4 w = scene.worldMatrix(id);
    it->second.position = {w.cols[3].x, w.cols[3].y};
    it->second.angle = scene.worldAngle2D(id);
}

void PhysicsSystem2D::syncChanges(Scene& scene) {
    std::vector<EntityId> ids;
    ids.reserve(m_built.size());
    for (const auto& [id, built] : m_built) ids.push_back(id);
    scene.world().view<Collider2D>().each([&](EntityId id, Collider2D&) { ids.push_back(id); });
    scene.world().view<RigidBody2D>().each([&](EntityId id, RigidBody2D&) { ids.push_back(id); });
    // A fixed order: Box2D reuses ids, so runs stay repeatable.
    std::sort(ids.begin(), ids.end(), [](EntityId a, EntityId b) { return a.bits() < b.bits(); });
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());

    for (const EntityId id : ids) {
        if (!m_added.contains(id) || !scene.exists(id)) continue; // new or gone: syncActive's job
        const Built now = describe(scene, id);
        const auto it = m_built.find(id);
        const Built was = it != m_built.end() ? it->second : Built{};

        // A body or collider added, removed, switched on or off: build again, keeping the velocity.
        const bool fixed = was.skipped && finite(now.position) && finite(now.scale) && std::isfinite(now.angle);
        if (fixed || now.hasBody != was.hasBody || now.hasCollider != was.hasCollider || !near(now.scale, was.scale) ||
            (now.hasCollider && !sameGeometry(now.collider, was.collider))) {
            const physics::BodyId old = bodyOf(id);
            const bool keep = was.hasBody && now.hasBody && m_world->isValid(old);
            const vec2 velocity = keep ? m_world->velocity(old) : vec2{};
            if (keep && now.hasCollider && was.hasCollider && now.collider.sensor == was.collider.sensor &&
                near(now.scale, was.scale) && now.collider.shape == was.collider.shape && !now.outline && !was.outline) {
                // Only the size or offset: new shapes on the same body (it keeps its pose and velocity).
                m_world->clearShapes(old);
                addCollider(*m_world, old, now.collider, now.scale, layerShape(m_settings.layers, now.layer), m_settings);
                m_built[id] = now;
            } else {
                removeEntity(scene, id);
                addEntity(scene, id);
                if (keep && m_world->isValid(bodyOf(id))) m_world->setVelocity(bodyOf(id), velocity);
            }
            continue;
        }
        Built& built = m_built[id];
        const auto bodies = m_bodies.find(id);
        if (bodies != m_bodies.end()) {
            if (now.hasBody && !sameBody(now.body, was.body)) m_world->setBodySettings(bodies->second.front(), bodyDef(now.body));
            if (now.layer != was.layer || (now.hasCollider && !sameMaterial(now.collider, was.collider))) {
                const physics::ShapeDef layer = layerShape(m_settings.layers, now.layer);
                for (usize i = 0; i < bodies->second.size(); ++i) {
                    // The first body has the collider; the rest (tile layers) keep the default material.
                    const bool collider = i == 0 && now.hasCollider;
                    m_world->setShapeSettings(bodies->second[i], collider ? materialOf(now.collider, layer, m_settings) : layer);
                }
            }
            // Moved by something other than physics (the Inspector, a gizmo, undo, a moving parent).
            if (!near(now.position, was.position) || !near(now.angle, was.angle)) syncTransform(scene, id);
        }
        const vec2 position = built.position;
        const float angle = built.angle;
        built = now;
        if (bodies == m_bodies.end()) { // no bodies (a tilemap without collision layers): nothing to move
            built.position = position;
            built.angle = angle;
        }
    }
}

void PhysicsSystem2D::removeEntity(Scene& scene, EntityId id) {
    m_added.erase(id);
    m_built.erase(id);
    m_previous.erase(id);
    m_targets.erase(id);
    std::erase(m_moving, id);
    const auto it = m_bodies.find(id);
    if (!m_world || it == m_bodies.end()) return;
    for (physics::BodyId b : it->second) m_world->destroyBody(b);
    m_bodies.erase(it);
    if (RigidBody2D* rb = scene.get<RigidBody2D>(id)) rb->body = {};
}

void PhysicsSystem2D::rebuild(Scene& scene, EntityId id) {
    if (!m_world || !m_added.contains(id) || !scene.exists(id)) return;
    removeEntity(scene, id);
    addEntity(scene, id);
}

void PhysicsSystem2D::syncTransform(const Scene& scene, EntityId id) {
    const auto it = m_bodies.find(id);
    if (!m_world || it == m_bodies.end()) return;
    const mat4 w = scene.worldMatrix(id);
    // A kinematic body (a moving platform) goes there by velocity over the next steps, carrying what stands on it.
    // A big jump is a teleport: at that speed it would fling everything it touches.
    constexpr float kMaxGlide = 5.0f; // world units in one frame
    const RigidBody2D* rb = scene.get<RigidBody2D>(id);
    if (rb && rb->type == physics::BodyType::Kinematic && !characterOf(scene, id) && m_world->isValid(rb->body) && it->second.size() == 1) {
        const vec2 to{w.cols[3].x, w.cols[3].y};
        const vec2 d = to - m_world->position(rb->body);
        if (d.x * d.x + d.y * d.y <= kMaxGlide * kMaxGlide) {
            m_targets[id] = {to, scene.worldAngle2D(id)};
            rememberPose(scene, id);
            return;
        }
    }
    m_targets.erase(id);
    for (physics::BodyId b : it->second)
        m_world->setTransform(b, {w.cols[3].x, w.cols[3].y}, scene.worldAngle2D(id));
    rememberPose(scene, id);
    // Teleported: no blend from where it was (D-133).
    if (const auto prev = m_previous.find(id); prev != m_previous.end())
        prev->second = {{w.cols[3].x, w.cols[3].y}, scene.worldAngle2D(id)};
}

void PhysicsSystem2D::syncActive(Scene& scene) {
    if (!m_world) return;
    std::vector<EntityId> gone;
    for (const EntityId id : m_added)
        if (!scene.exists(id) || !scene.isActiveInHierarchy(id)) gone.push_back(id);
    // The set's order isn't fixed; Box2D reuses ids, so remove in a fixed order to keep runs repeatable.
    const auto byId = [](EntityId a, EntityId b) { return a.bits() < b.bits(); };
    std::sort(gone.begin(), gone.end(), byId);
    for (const EntityId id : gone) removeEntity(scene, id);

    std::vector<EntityId> fresh;
    const auto consider = [&](EntityId id) {
        if (!m_added.contains(id) && scene.isActiveInHierarchy(id)) fresh.push_back(id);
    };
    scene.world().view<Collider2D>().each([&](EntityId id, Collider2D&) { consider(id); });
    scene.world().view<RigidBody2D>().each([&](EntityId id, RigidBody2D&) { consider(id); });
    scene.world().view<Tilemap>().each([&](EntityId id, Tilemap&) { consider(id); });
    std::sort(fresh.begin(), fresh.end(), byId);
    fresh.erase(std::unique(fresh.begin(), fresh.end()), fresh.end());
    for (const EntityId id : fresh) addEntity(scene, id);
    syncChanges(scene);
    syncJoints(scene);
}

const assets::PhysicsMaterialSetting* PhysicsSystem2D::material(std::string_view name) const {
    return findMaterial(m_settings, name);
}

namespace {
bool sameJoint(const Joint2D& a, const Joint2D& b) {
    return a.kind == b.kind && a.connected == b.connected && a.anchor == b.anchor && a.connectedAnchor == b.connectedAnchor &&
           a.autoLength == b.autoLength && a.length == b.length && a.collideConnected == b.collideConnected &&
           a.useLimits == b.useLimits && a.lowerAngle == b.lowerAngle && a.upperAngle == b.upperAngle &&
           a.useMotor == b.useMotor && a.motorSpeed == b.motorSpeed && a.maxMotorTorque == b.maxMotorTorque &&
           a.frequency == b.frequency && a.dampingRatio == b.dampingRatio; // breakForce is read as it is
}
} // namespace

void PhysicsSystem2D::syncJoints(Scene& scene) {
    if (!m_world) return;
    const auto byId = [](EntityId a, EntityId b) { return a.bits() < b.bits(); };
    // Joints whose object or component is gone or off.
    std::vector<EntityId> stale;
    for (const auto& [id, j] : m_joints) {
        const Joint2D* c = scene.exists(id) ? scene.get<Joint2D>(id) : nullptr;
        if (!c || !c->enabled || !scene.isActiveInHierarchy(id)) stale.push_back(id);
    }
    std::sort(stale.begin(), stale.end(), byId);
    for (const EntityId id : stale) {
        m_world->destroyJoint(m_joints[id].joint);
        m_joints.erase(id);
        if (Joint2D* c = scene.exists(id) ? scene.get<Joint2D>(id) : nullptr) c->joint = {};
    }
    std::vector<EntityId> ids;
    scene.world().view<Joint2D>().each([&](EntityId id, Joint2D& c) {
        if (c.enabled && scene.isActiveInHierarchy(id)) ids.push_back(id);
    });
    std::sort(ids.begin(), ids.end(), byId);
    for (const EntityId id : ids) {
        Joint2D& c = *scene.get<Joint2D>(id);
        const bool wantsOther = c.connected != ecs::Entity{};
        const bool otherHere = wantsOther && scene.exists(c.connected) && scene.isActiveInHierarchy(c.connected);
        const physics::BodyId a = bodyOf(id);
        const physics::BodyId b = otherHere ? bodyOf(c.connected) : physics::BodyId{};
        if (!a.valid() || (wantsOther && !b.valid())) {
            if (m_warnedJoints.insert(id).second)
                log::warn("Physics: '{}' has a Joint 2D, but {} no Rigidbody 2D or Collider 2D", scene.name(id),
                          a.valid() ? "the object it's connected to has" : "it has");
            continue;
        }
        const auto it = m_joints.find(id);
        if (it != m_joints.end() && m_world->isValid(it->second.joint) && it->second.a == a && it->second.b == b &&
            sameJoint(it->second.from, c)) {
            c.joint = it->second.joint;
            continue;
        }
        if (it != m_joints.end()) m_world->destroyJoint(it->second.joint);
        // The anchors: in each body's own space (the object's scale applies), or a point in the world.
        const auto toBody = [&](physics::BodyId body, vec2 world) {
            const vec2 d = world - m_world->position(body);
            const float an = -m_world->angle(body), cs = std::cos(an), sn = std::sin(an);
            return vec2{d.x * cs - d.y * sn, d.x * sn + d.y * cs};
        };
        const vec3 wa3 = transformPoint(scene.worldMatrix(id), {c.anchor.x, c.anchor.y, 0.0f});
        const vec2 worldA{wa3.x, wa3.y};
        vec2 worldB = worldA + c.connectedAnchor; // to the world: an offset from where the anchor starts
        if (b.valid()) {
            const vec3 wb3 = transformPoint(scene.worldMatrix(c.connected), {c.connectedAnchor.x, c.connectedAnchor.y, 0.0f});
            worldB = {wb3.x, wb3.y};
        }
        physics::JointDef def;
        def.kind = c.kind;
        def.a = a;
        def.b = b;
        def.anchorA = toBody(a, worldA);
        def.anchorB = b.valid() ? toBody(b, worldB) : worldB;
        const vec2 span = worldB - worldA;
        def.length = c.autoLength ? std::max(0.01f, std::sqrt(span.x * span.x + span.y * span.y)) : c.length;
        def.collideConnected = c.collideConnected;
        def.limit = c.useLimits;
        def.lowerAngle = radians(c.lowerAngle);
        def.upperAngle = radians(c.upperAngle);
        def.motor = c.useMotor;
        def.motorSpeed = radians(c.motorSpeed);
        def.maxMotorTorque = c.maxMotorTorque;
        def.hertz = c.frequency;
        def.dampingRatio = c.dampingRatio;
        const physics::JointId joint = m_world->createJoint(def);
        c.joint = joint;
        m_joints[id] = {joint, c, a, b, def.length};
        m_warnedJoints.erase(id);
    }
}

void PhysicsSystem2D::breakJoints(Scene& scene) {
    std::vector<EntityId> broken;
    for (const auto& [id, j] : m_joints) {
        const Joint2D* c = scene.exists(id) ? scene.get<Joint2D>(id) : nullptr; // its Break Force as it is now
        if (c && c->breakForce > 0.0f && m_world->isValid(j.joint) && m_world->jointForce(j.joint) > c->breakForce)
            broken.push_back(id);
    }
    std::sort(broken.begin(), broken.end(), [](EntityId a, EntityId b) { return a.bits() < b.bits(); });
    for (const EntityId id : broken) {
        m_world->destroyJoint(m_joints[id].joint);
        m_joints.erase(id);
        if (Joint2D* c = scene.exists(id) ? scene.get<Joint2D>(id) : nullptr) {
            c->joint = {};
            c->enabled = false; // broken: switched off, as the Inspector shows
        }
    }
}

void PhysicsSystem2D::stop(Scene& scene) {
    m_added.clear();
    m_built.clear();
    m_previous.clear();
    m_targets.clear();
    m_moving.clear();
    m_gliding.clear();
    resetClock();
    m_bodies.clear();
    m_joints.clear();
    m_warnedJoints.clear();
    m_pixelWorlds.clear(); // the world goes with its bodies
    m_lastVelocity.clear();
    m_shadows.clear();
    m_warnedShadows.clear();
    m_stoodOn.clear();
    m_sinking.clear();
    m_warnedCharacters.clear();
    m_walking.clear();
    if (!m_world) return;
    scene.world().view<RigidBody2D>().each([](RigidBody2D& rb) { rb.body = {}; });
    scene.world().view<Joint2D>().each([](Joint2D& j) { j.joint = {}; });
    m_world.reset();
}

void PhysicsSystem2D::beginFrame(Scene& scene, int steps) {
    if (!m_world) return;
    AYANA_PROFILE_SCOPE_IN(Physics, "Physics 2D");
    m_world->clearEvents();
    // Fixed updates and steps start from where the bodies really are, not last frame's blend (D-133).
    if (m_settings.interpolate) writePoses(scene);
    // Last frame's glides keep their velocity until a step: between frames a script reads how fast a platform
    // moves (a controller adds it to its own, D-136). The first step stops the ones not moved again.
    m_stepsLeft = steps;
    if (steps > 0) m_gliding = std::exchange(m_moving, {}); // else: still on their way
}

void PhysicsSystem2D::beginStep(Scene& scene) {
    if (m_world) capturePrevious(scene); // before the fixed update: a script that teleports a body resets its blend
}

void PhysicsSystem2D::stepOnce(Scene& scene) {
    if (!m_world) return;
    AYANA_PROFILE_SCOPE_IN(Physics, "Physics 2D");
    for (const EntityId id : m_gliding)
        if (!m_targets.contains(id))
            if (const RigidBody2D* rb = scene.get<RigidBody2D>(id); rb && m_world->isValid(rb->body)) m_world->halt(rb->body);
    m_gliding.clear();
    applyTargets();
    solidShadows(scene);
    moveCharacters(scene); // after the platforms know where they're going
    --m_stepsLeft;
    m_world->stepOnce();
    writePoses(scene);
    breakJoints(scene); // pulled too hard this step (D-187)
    pixelWorlds(scene);  // their colliders, and what broke them (D-298)
}

void PhysicsSystem2D::endFrame(Scene& scene, float fraction) {
    if (!m_world) return;
    AYANA_PROFILE_SCOPE_IN(Physics, "Physics 2D");
    writePoses(scene); // also on frames too short for a step: the bodies stay in charge of their objects
    if (m_settings.interpolate) writeBlended(scene, fraction);
}

void PhysicsSystem2D::eachEvent(const std::function<void(const PhysicsEvent&)>& f) const {
    if (!m_world) return;
    // Copies: what hears of one may spawn or destroy bodies, or end the simulation.
    const std::vector<physics::SensorEvent> sensors = m_world->sensorEvents();
    const std::vector<physics::ContactEvent> contacts = m_world->contactEvents();
    using Kind = PhysicsEvent::Kind;
    for (const physics::SensorEvent& e : sensors)
        f({entityOf(e.sensor), entityOf(e.visitor), e.begin ? Kind::TriggerEnter : Kind::TriggerExit});
    for (const physics::ContactEvent& e : contacts)
        f({entityOf(e.a), entityOf(e.b), e.begin ? Kind::CollisionEnter : Kind::CollisionExit});
}

void PhysicsSystem2D::pixelWorlds(Scene& scene) {
    if (scene.world().count<PixelWorld>() == 0) return;
    AYANA_PROFILE_SCOPE_IN(Physics, "Pixel worlds");
    constexpr u32 kBlock = 2; // cells across a block of the colliders: a block is solid when half its cells are
    constexpr u32 kMostAStep = 24; // chunks made again in one step, the rest in the next
    scene.world().view<PixelWorld>().each([&](EntityId id, PixelWorld& w) {
        if (!w.enabled || w.cells.empty() || !scene.isActiveInHierarchy(id)) return;
        const u32 cx = (w.width + kPixelChunk - 1) / kPixelChunk, cy = (w.height + kPixelChunk - 1) / kPixelChunk;
        PixelBodies& pb = m_pixelWorlds[id];
        if (pb.generation != w.generation || pb.bodies.size() != usize{cx} * cy) {
            for (const physics::BodyId b : pb.bodies)
                if (b.valid()) m_world->destroyBody(b);
            pb.bodies.assign(usize{cx} * cy, {});
            pb.built.assign(usize{cx} * cy, ~0u);
            pb.generation = w.generation;
        }
        const mat4 world = scene.worldMatrix(id);
        const vec2 origin{world.cols[3].x, world.cols[3].y};
        const vec2 cell{w.cellSize * length(world.cols[0].xyz()), w.cellSize * length(world.cols[1].xyz())};
        const physics::ShapeDef def = layerShape(m_settings.layers, scene.info(id).layer);
        u32 rebuilt = 0;
        for (u32 c = 0; c < cx * cy && rebuilt < kMostAStep; ++c) {
            if (pb.built[c] == w.solids[c]) continue;
            pb.built[c] = w.solids[c];
            ++rebuilt;
            if (pb.bodies[c].valid()) m_world->destroyBody(pb.bodies[c]);
            pb.bodies[c] = {};
            const u32 x0 = (c % cx) * kPixelChunk, y0 = (c / cx) * kPixelChunk;
            TileLayer blocks;
            for (u32 by = 0; by < kPixelChunk / kBlock; ++by)
                for (u32 bx = 0; bx < kPixelChunk / kBlock; ++bx) {
                    u32 solid = 0;
                    for (u32 k = 0; k < kBlock * kBlock; ++k) {
                        const u32 x = x0 + bx * kBlock + k % kBlock, y = y0 + by * kBlock + k / kBlock;
                        if (x >= w.width || y >= w.height) continue;
                        const auto m = static_cast<PixelMaterial>(w.cells[usize{y} * w.width + x]);
                        // Sand counts where it rests on something: a stream pouring down is no pillar to stand on.
                        const auto below = y > 0 ? static_cast<PixelMaterial>(w.cells[usize{y - 1} * w.width + x]) : PixelMaterial::Stone;
                        const bool resting = below == PixelMaterial::Stone || below == PixelMaterial::Wood || below == PixelMaterial::Sand;
                        if (pixelSolid(m) && (m != PixelMaterial::Sand || resting)) ++solid;
                    }
                    if (solid * 2 >= kBlock * kBlock) blocks.set(static_cast<i32>(bx), static_cast<i32>(by), 0);
                }
            if (blocks.size() == 0) continue;
            physics::BodyDef bd;
            bd.type = physics::BodyType::Static;
            bd.position = origin + vec2{static_cast<float>(x0) * cell.x, static_cast<float>(y0) * cell.y};
            bd.userData = id.bits();
            const physics::BodyId body = m_world->createBody(bd);
            for (const std::vector<CellCorner>& loop : outlineCells(blocks)) {
                std::vector<vec2> points;
                for (const CellCorner& p : loop) points.push_back({static_cast<float>(p.x * static_cast<i32>(kBlock)) * cell.x, static_cast<float>(p.y * static_cast<i32>(kBlock)) * cell.y});
                m_world->addOutline(body, points, def);
            }
            pb.bodies[c] = body;
        }
        // A body that was moving faster than Break Speed and all but stopped against the world breaks what it hit.
        const vec2 high = origin + vec2{static_cast<float>(w.width) * cell.x, static_cast<float>(w.height) * cell.y};
        scene.world().view<RigidBody2D>().each([&](EntityId e, RigidBody2D& rb) {
            if (!rb.enabled || rb.type != physics::BodyType::Dynamic || !m_world->isValid(rb.body)) return;
            const vec2 at = m_world->position(rb.body), v = m_world->velocity(rb.body);
            vec2& was = m_lastVelocity[rb.body.value];
            const vec2 before = was;
            was = v;
            if (at.x < origin.x || at.y < origin.y || at.x > high.x || at.y > high.y) return;
            const float speed = length(before);
            if (speed < w.breakSpeed || length(v) > speed * 0.5f) return;
            float reach = 0.5f; // the body's size: its collider's, as the object is scaled
            if (const Collider2D* col = scene.get<Collider2D>(e)) {
                const mat4 m = scene.worldMatrix(e);
                const vec2 grown{length(m.cols[0].xyz()), length(m.cols[1].xyz())};
                reach = col->shape == ColliderShape2D::Circle ? col->radius * std::max(grown.x, grown.y)
                                                              : 0.5f * std::max(col->size.x * grown.x, col->size.y * grown.y);
            }
            const vec2 hit = at + before * (reach / speed);
            crumblePixels(w, world, hit, reach * 0.9f + 2.0f * std::max(cell.x, cell.y));
        });
    });
}

bool PhysicsSystem2D::isShadow(physics::BodyId body) const {
    for (const auto& [id, s] : m_shadows)
        if (s.bodies[0] == body || s.bodies[1] == body) return true;
    return false;
}

void PhysicsSystem2D::solidShadows(Scene& scene) {
    if (scene.world().count<SolidShadow2D>() == 0 && m_shadows.empty()) return;
    AYANA_PROFILE_SCOPE_IN(Physics, "Solid shadows");
    const auto drop = [&](ShadowBodies& s) {
        for (const physics::BodyId b : s.bodies)
            if (m_world->isValid(b)) m_world->destroyBody(b);
    };
    std::vector<EntityId> ids;
    scene.world().view<SolidShadow2D>().each([&](EntityId id, SolidShadow2D&) { ids.push_back(id); });
    std::sort(ids.begin(), ids.end(), [](EntityId a, EntityId b) { return a.bits() < b.bits(); }); // runs stay repeatable
    std::erase_if(m_shadows, [&](auto& entry) {
        if (scene.exists(entry.first) && scene.has<SolidShadow2D>(entry.first)) return false;
        drop(entry.second);
        return true;
    });
    const float seconds = static_cast<float>(std::max(m_stepsLeft, 1)) * physics::World2D::kFixedStep;
    for (const EntityId id : ids) {
        const auto now = solidShadow(scene, id);
        const auto it = m_shadows.find(id);
        if (!now) {
            if (it != m_shadows.end()) {
                drop(it->second);
                m_shadows.erase(it);
            }
            continue;
        }
        const SolidShadow2D& solid = *scene.get<SolidShadow2D>(id);
        // On its own layer; or on the object's, which then doesn't meet it: it would be pushed out of its own shadow.
        i32 layer = scene.info(id).layer;
        const u16 named = layerBit(solid.layer);
        if (named)
            for (i32 l = 0; l < physics::kLayerCount; ++l)
                if (named == (1u << l)) layer = l;
        if (!solid.layer.empty() && !named && m_warnedShadows.insert(id).second)
            log::warn("Physics: '{}' has a Solid Shadow 2D on the layer '{}', which the project doesn't have", scene.name(id), solid.layer);
        physics::ShapeDef def = layerShape(m_settings.layers, layer);
        def.mask = static_cast<u16>(def.mask & ~(1u << std::clamp(scene.info(id).layer, 0, physics::kLayerCount - 1)));
        def.friction = solid.friction;
        ShadowBodies& s = m_shadows[id];
        const bool sameDef = s.def.category == def.category && s.def.mask == def.mask && s.def.friction == def.friction;
        s.def = def;
        for (usize side = 0; side < 2; ++side) {
            const ShadowHalf& half = (*now)[side];
            physics::BodyId& body = s.bodies[side];
            bool fresh = !m_world->isValid(body);
            if (fresh) {
                physics::BodyDef bd;
                bd.type = physics::BodyType::Kinematic;
                bd.position = half.origin;
                bd.angle = half.angle;
                bd.userData = id.bits();
                body = m_world->createBody(bd);
            }
            // Its shape, when it changed by more than can be seen: made again each step, contacts would never settle.
            const auto near = [](vec2 a, vec2 b) { return std::abs(a.x - b.x) < 0.01f && std::abs(a.y - b.y) < 0.01f; };
            if (fresh || !sameDef || s.points[side].size() != half.points.size() ||
                !std::equal(half.points.begin(), half.points.end(), s.points[side].begin(), near)) {
                m_world->clearShapes(body);
                m_world->addPolygon(body, half.points, def);
                s.points[side] = half.points;
            }
            if (fresh) continue;
            // Along its edge a shadow doesn't move anything, however the light and the object go: so the body first slides
            // along the edge as it was to beside the corner where it starts now, and only the rest is a movement.
            const vec2 at = m_world->position(body);
            const float angle = m_world->angle(body);
            const vec2 along{std::cos(angle), std::sin(angle)}, to = half.origin - at;
            const float slid = dot(to, along);
            const vec2 beside = at + along * slid;
            const float turn = std::remainder(half.angle - angle, kTwoPi), lift = length(half.origin - beside);
            // Too far for a step: another light throws it now, or one was put elsewhere. It's just there.
            constexpr float kTurn = 0.3f, kLift = 1.0f; // radians and units, a step
            const float steps = static_cast<float>(std::max(m_stepsLeft, 1));
            if (std::abs(turn) > kTurn * steps || lift > kLift * steps) {
                m_world->setTransform(body, half.origin, half.angle);
                m_world->halt(body);
                continue;
            }
            if (std::abs(slid) > 1e-5f) m_world->setTransform(body, beside, angle);
            if (std::abs(turn) < 1e-6f && lift < 1e-5f) m_world->halt(body);
            else m_world->moveTo(body, half.origin, half.angle, seconds);
        }
    }
}

void PhysicsSystem2D::applyTargets() {
    if (m_targets.empty() || m_stepsLeft <= 0) return;
    // In a fixed order: runs stay repeatable.
    std::vector<std::pair<EntityId, Pose>> targets(m_targets.begin(), m_targets.end());
    std::sort(targets.begin(), targets.end(), [](const auto& a, const auto& b) { return a.first.bits() < b.first.bits(); });
    for (const auto& [id, pose] : targets) {
        const physics::BodyId body = bodyOf(id);
        // Spread over this frame's remaining steps, so the platform keeps an even speed.
        m_world->moveTo(body, pose.position, pose.angle, static_cast<float>(m_stepsLeft) * physics::World2D::kFixedStep);
        if (std::find(m_moving.begin(), m_moving.end(), id) == m_moving.end()) m_moving.push_back(id);
    }
    m_targets.clear();
}

void PhysicsSystem2D::moveCharacters(Scene& scene) {
    std::vector<EntityId> ids;
    scene.world().view<CharacterController2D>().each([&](EntityId id, CharacterController2D& c) {
        if (c.enabled && scene.isActiveInHierarchy(id)) ids.push_back(id);
    });
    std::sort(ids.begin(), ids.end(), [](EntityId a, EntityId b) { return a.bits() < b.bits(); });
    std::erase_if(m_walking, [&](EntityId id) { // its controller was switched off or taken away: it stops
        if (scene.exists(id) && characterOf(scene, id)) return false;
        const physics::BodyId body = bodyOf(id);
        if (m_world->isValid(body) && m_world->type(body) == physics::BodyType::Kinematic) m_world->halt(body);
        return true;
    });
    constexpr float dt = physics::World2D::kFixedStep;
    for (const EntityId id : ids) {
        const physics::BodyId body = bodyOf(id);
        if (!characterOf(scene, id) || !m_world->isValid(body)) {
            if (m_warnedCharacters.insert(id).second)
                log::warn("Physics: '{}' has a Character Controller 2D, which needs a Collider 2D and a Rigidbody 2D that isn't Static",
                          scene.name(id));
            continue;
        }
        CharacterController2D& c = *scene.get<CharacterController2D>(id);
        if (c.led) { // syncTransform has put it there
            if (m_world->type(body) == physics::BodyType::Kinematic) m_world->halt(body);
            continue;
        }
        const vec2 from = m_world->position(body);
        const mat4 w = scene.worldMatrix(id);
        physics::CharacterDef def;
        def.shape = characterShape(colliderAsMade(scene, id, *scene.get<Collider2D>(id)), {length(w.cols[0].xyz()), length(w.cols[1].xyz())}, m_world->angle(body));
        def.maxSlope = c.maxSlope;
        def.stepHeight = c.stepHeight;
        def.gravityScale = c.gravityScale;
        def.pushForce = c.pushForce;
        def.fallThrough = c.fallThrough;
        def.filter.layers = layerShape(m_settings.layers, scene.info(id).layer).mask;
        def.filter.ignore = id.bits();
        if (!m_shadows.empty()) {
            std::vector<physics::BodyId>& sinking = m_sinking[id];
            const std::vector<physics::Separation> close = m_world->separations(from, def.shape, 0.005f, def.filter);
            std::erase_if(sinking, [&](physics::BodyId b) { return std::ranges::none_of(close, [&](const auto& s) { return s.body == b; }); });
            std::vector<physics::BodyId> shadows;
            for (const auto& [caster, s] : m_shadows) shadows.insert(shadows.end(), s.bodies.begin(), s.bodies.end());
            physics::QueryFilter rest = def.filter;
            rest.ignoreBodies = shadows;
            for (const physics::Separation& s : close) {
                if (s.distance >= -0.002f || !isShadow(s.body) || std::ranges::find(sinking, s.body) != sinking.end()) continue;
                if (m_world->castShape(from, s.normal * (0.02f - s.distance), def.shape, rest)) sinking.push_back(s.body); // no way out
            }
            def.filter.ignoreBodies = sinking;
        }
        physics::CharacterState state{.position = from, .velocity = c.velocity, .onGround = c.onGround, .groundNormal = c.groundNormal};
        if (c.ground != ecs::Entity{} && scene.exists(c.ground)) {
            const auto on = m_stoodOn.find(id);
            state.ground = on != m_stoodOn.end() && m_world->isValid(on->second) && entityOf(on->second) == c.ground ? on->second : bodyOf(c.ground);
        }
        physics::moveCharacter(*m_world, def, state, dt);
        c.velocity = state.velocity;
        c.onGround = state.onGround;
        c.onCeiling = state.onCeiling;
        c.onWall = state.onWall;
        c.groundNormal = state.groundNormal;
        c.ground = state.ground.valid() ? entityOf(state.ground) : ecs::Entity{};
        m_stoodOn[id] = state.ground;
        m_walking.insert(id);
        // Its body goes there during the step, so triggers and other bodies meet it on the way.
        m_world->setAngularVelocity(body, 0.0f);
        m_world->setVelocity(body, (state.position - from) * (1.0f / dt));
    }
}

vec2 PhysicsSystem2D::velocity(const Scene& scene, EntityId id) const {
    if (const CharacterController2D* c = characterOf(scene, id)) return c->velocity;
    const physics::BodyId body = bodyOf(id);
    return m_world && m_world->isValid(body) ? m_world->velocity(body) : vec2{};
}

void PhysicsSystem2D::setVelocity(Scene& scene, EntityId id, vec2 velocity) {
    if (!finite(velocity)) return;
    if (characterOf(scene, id)) scene.get<CharacterController2D>(id)->velocity = velocity;
    else if (const physics::BodyId body = bodyOf(id); m_world && m_world->isValid(body)) m_world->setVelocity(body, velocity);
}

void PhysicsSystem2D::capturePrevious(Scene& scene) {
    scene.world().view<RigidBody2D>().each([&](EntityId id, RigidBody2D& rb) {
        if (rb.type == physics::BodyType::Static || !m_world->isValid(rb.body)) return;
        m_previous[id] = {m_world->position(rb.body), m_world->angle(rb.body)};
    });
}

void PhysicsSystem2D::writeBlended(Scene& scene, float t) {
    // Display order (parents first), as writePoses.
    for (const EntityId id : scene.all()) {
        const RigidBody2D* rb = scene.get<RigidBody2D>(id);
        if (!rb || !rb->interpolate || rb->type == physics::BodyType::Static || !m_world->isValid(rb->body)) continue;
        // Moved by a script: it already moves every frame, and a blend would put it behind where the script reads
        // it from next frame.
        if (m_targets.contains(id) || std::find(m_moving.begin(), m_moving.end(), id) != m_moving.end()) continue;
        const auto prev = m_previous.find(id);
        if (prev == m_previous.end()) continue; // no step yet: it's where its body is
        const vec2 now = m_world->position(rb->body);
        const float angleNow = m_world->angle(rb->body);
        float turn = angleNow - prev->second.angle; // the short way round
        turn = std::remainder(turn, 2.0f * kPi);
        scene.setWorldPose2D(id, prev->second.position + (now - prev->second.position) * t, prev->second.angle + turn * t);
        rememberPose(scene, id);
    }
}

void PhysicsSystem2D::writePoses(Scene& scene) {
    // Display order (parents first), so a dynamic child sees its parent's new pose.
    for (const EntityId id : scene.all()) {
        const RigidBody2D* rb = scene.get<RigidBody2D>(id);
        if (!rb || !m_world->isValid(rb->body) || rb->type == physics::BodyType::Static) continue;
        if (m_targets.contains(id)) continue; // moved by a script, not there yet: its object says where it's going
        scene.setWorldPose2D(id, m_world->position(rb->body), m_world->angle(rb->body));
        rememberPose(scene, id);
    }
}

void PhysicsSystem2D::setGravity(vec2 gravity) {
    if (!m_world || !finite(gravity)) return;
    m_world->setGravity(gravity);
    m_settings.gravity = gravity;
    for (const auto& [id, bodies] : m_bodies)
        for (const physics::BodyId b : bodies) m_world->wake(b);
}

u16 PhysicsSystem2D::layerBit(std::string_view name) const {
    for (usize i = 0; i < m_settings.layerNames.size(); ++i)
        if (!name.empty() && m_settings.layerNames[i] == name) return static_cast<u16>(1u << i);
    return 0;
}

namespace {
physics::QueryFilter filterFor(u16 layers, bool triggers, EntityId ignore) {
    return {.layers = layers, .triggers = triggers, .ignore = ignore == kNoEntity ? 0 : ignore.bits()};
}
} // namespace

std::optional<PhysicsSystem2D::RayHit> PhysicsSystem2D::raycast(vec2 from, vec2 to, u16 layers, bool triggers,
                                                                EntityId ignore) const {
    if (!m_world) return std::nullopt;
    const auto hit = m_world->raycast(from, to, filterFor(layers, triggers, ignore));
    if (!hit) return std::nullopt;
    return RayHit{entityOf(hit->body), hit->point, hit->normal, hit->fraction};
}

std::optional<PhysicsSystem2D::RayHit> PhysicsSystem2D::castCircle(vec2 from, vec2 to, float radius, u16 layers,
                                                                   bool triggers, EntityId ignore) const {
    if (!m_world) return std::nullopt;
    const auto hit = m_world->castCircle(from, to, radius, filterFor(layers, triggers, ignore));
    if (!hit) return std::nullopt;
    return RayHit{entityOf(hit->body), hit->point, hit->normal, hit->fraction};
}

std::optional<PhysicsSystem2D::RayHit> PhysicsSystem2D::castBox(vec2 from, vec2 to, vec2 size, float angle, u16 layers,
                                                                bool triggers, EntityId ignore) const {
    if (!m_world) return std::nullopt;
    const auto hit = m_world->castBox(from, to, size * 0.5f, angle, filterFor(layers, triggers, ignore));
    if (!hit) return std::nullopt;
    return RayHit{entityOf(hit->body), hit->point, hit->normal, hit->fraction};
}

std::vector<PhysicsSystem2D::Contact> PhysicsSystem2D::contacts(EntityId id) const {
    std::vector<Contact> out;
    if (!m_world) return out;
    const auto it = m_bodies.find(id);
    if (it == m_bodies.end()) return out;
    for (const physics::BodyId body : it->second)
        for (const physics::Contact& c : m_world->contacts(body)) out.push_back({entityOf(c.other), c.point, c.normal});
    return out;
}

std::vector<EntityId> PhysicsSystem2D::entitiesNearestFirst(const std::vector<physics::BodyId>& bodies, vec2 center) const {
    struct Found {
        EntityId id;
        float distance;
    };
    std::vector<Found> found;
    for (const physics::BodyId b : bodies) {
        const EntityId id = entityOf(b);
        if (id == kNoEntity) continue;
        if (std::any_of(found.begin(), found.end(), [&](const Found& f) { return f.id == id; })) continue;
        const vec2 d = m_world->position(b) - center;
        found.push_back({id, d.x * d.x + d.y * d.y});
    }
    // Ties by id, so the order is the same on every run.
    std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
        return a.distance != b.distance ? a.distance < b.distance : a.id.bits() < b.id.bits();
    });
    std::vector<EntityId> out;
    out.reserve(found.size());
    for (const Found& f : found) out.push_back(f.id);
    return out;
}

std::vector<EntityId> PhysicsSystem2D::overlapCircle(vec2 center, float radius, u16 layers, bool triggers,
                                                     EntityId ignore) const {
    if (!m_world) return {};
    return entitiesNearestFirst(m_world->overlapCircle(center, radius, filterFor(layers, triggers, ignore)), center);
}

std::vector<EntityId> PhysicsSystem2D::overlapBox(vec2 center, vec2 size, float angle, u16 layers, bool triggers,
                                                  EntityId ignore) const {
    if (!m_world) return {};
    return entitiesNearestFirst(
        m_world->overlapBox(center, {std::abs(size.x) * 0.5f, std::abs(size.y) * 0.5f}, angle,
                            filterFor(layers, triggers, ignore)),
        center);
}

EntityId PhysicsSystem2D::entityOf(physics::BodyId body) const {
    if (!m_world || !m_world->isValid(body)) return kNoEntity;
    const u64 data = m_world->userData(body);
    if (data == 0) return kNoEntity;
    return EntityId{static_cast<u32>(data), static_cast<u32>(data >> 32)};
}

physics::BodyId PhysicsSystem2D::bodyOf(EntityId id) const {
    const auto it = m_bodies.find(id);
    return it != m_bodies.end() && !it->second.empty() ? it->second.front() : physics::BodyId{};
}

} // namespace ayana::scene
