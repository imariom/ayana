#include "ayana/scene/Scene.h"
#include "ayana/scene/FarCells.h"
#include "ayana/scene/Accessibility.h"
#include "ayana/scene/Shape2D.h"
#include "ayana/scene/SpriteSkin.h"

#include "ayana/scene/ClothShape.h"
#include "ayana/scene/Fracture.h"
#include "ayana/scene/Animation3D.h"
#include "ayana/scene/Ui.h"
#include "ayana/scene/ScriptList.h"
#include "ayana/scene/Sprites.h"
#include "ayana/scene/Terrain3D.h"
#include "ayana/scene/Weather.h"
#include "ayana/scene/Parallax.h"
#include "ayana/scene/Particles.h"
#include "ayana/scene/PixelWorld.h"
#include "ayana/scene/Shadows2D.h"
#include "ayana/core/Profile.h"

#include <ayana/assets/Look.h>
#include <ayana/reflect/Registry.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <utility>
#include <limits>
#include <unordered_map>

namespace ayana::scene {


using namespace math;

namespace {

// Points every entity field in `value` (a component, or a struct or vector inside one) that names a copied object at
// its copy (D-194). One that names something outside the copied objects is left as it is: a duplicate's button
// still calls the same menu, and a pasted one the object it called when it was copied.
void remapEntities(const reflect::TypeDesc& t, void* value, const std::vector<std::pair<EntityId, EntityId>>& copies) {
    switch (t.kind) {
    case reflect::Kind::Entity: {
        EntityId& e = *static_cast<EntityId*>(value);
        if (e == kNoEntity) return;
        const auto it = std::find_if(copies.begin(), copies.end(), [e](const auto& c) { return c.first == e; });
        if (it != copies.end()) e = it->second;
        return;
    }
    case reflect::Kind::Struct: {
        const reflect::TypeInfo* st = reflect::registry().find(t.type);
        if (!st) return;
        for (const reflect::FieldInfo& f : st->fields) remapEntities(*f.type, f.get(value), copies);
        return;
    }
    case reflect::Kind::Vector: {
        if (!t.element || (t.element->kind != reflect::Kind::Entity && t.element->kind != reflect::Kind::Struct &&
                           t.element->kind != reflect::Kind::Vector))
            return;
        const usize n = t.vector.size(value);
        for (usize i = 0; i < n; ++i) remapEntities(*t.element, t.vector.at(value, i), copies);
        return;
    }
    default: return;
    }
}

} // namespace

EntityKind Scene::kind(EntityId id) const {
    if (has<CameraComponent>(id)) return EntityKind::Camera;
    if (has<Light>(id)) return EntityKind::Light;
    if (has<MeshRenderer>(id)) return EntityKind::Mesh;
    if (has<SpriteRenderer>(id) || has<Shape2D>(id)) return EntityKind::Sprite;
    if (has<Tilemap>(id)) return EntityKind::Tilemap;
    if (has<Light2D>(id)) return EntityKind::Light;
    if (has<ParticleEmitter2D>(id)) return EntityKind::Particles;
    if (has<UiCanvas>(id) || has<UiRect>(id)) return EntityKind::Ui;
    return EntityKind::Empty;
}

const char* toString(ColliderShape2D shape) {
    switch (shape) {
    case ColliderShape2D::Box: return "Box";
    case ColliderShape2D::Circle: return "Circle";
    case ColliderShape2D::Capsule: return "Capsule";
    case ColliderShape2D::Polygon: return "Polygon";
    case ColliderShape2D::Outline: return "Outline";
    }
    return "?";
}

i32 SpriteRenderer::currentFrame(i32 frames) const {
    const i32 count = std::max(1, frameCount);
    const i32 offset = fps > 0.0f ? static_cast<i32>(time * fps) % count : 0;
    return std::clamp(firstFrame + offset, 0, std::max(1, frames) - 1);
}

namespace {
float srgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

// A tilemap's blocks of tiles that are in `view`, with its cell (0, 0) at `origin`.
void appendTiles(render::RenderWorld& out, const Tilemap& tm, render::TextureCache& textures, vec3 origin, vec2 scale,
                 const math::vec4* view) {
    // The cells inside the view, plus one of margin (the map's rotation isn't drawn, so neither is it here).
    CellRect in{std::numeric_limits<i32>::min(), std::numeric_limits<i32>::min(), std::numeric_limits<i32>::max(),
                std::numeric_limits<i32>::max()};
    const TileGrid grid = tm.cells();
    const bool culls = view && scale.x > 0.0f && scale.y > 0.0f;
    const vec2 low = culls ? vec2{(view->x - origin.x) / scale.x, (view->y - origin.y) / scale.y} : vec2{};
    const vec2 high = culls ? vec2{(view->z - origin.x) / scale.x, (view->w - origin.y) / scale.y} : vec2{};
    for (const TileLayer& layer : tm.layers) {
        if (!layer.visible) continue;
        const Tileset tiles = tm.tilesetOf(layer);
        const render::CachedTexture* tex = textures.get(tiles.texture);
        if (!tex || tex->failed) continue;
        const std::string& relief = tm.normalMapOf(layer);
        const render::CachedTexture* normals = relief.empty() ? nullptr : textures.get(relief);
        if (normals && normals->failed) normals = nullptr;
        const DrawOrder drawn = drawOrder(out.sortingLayers, layer.sortingLayer, layer.order, 1.0f);
        const bool byY = drawn.sortY != 0.0f;
        CellRect near = in;
        if (culls) { // tiles that are larger than their cell, or moved, reach in from cells outside the view
            const auto reach = [](float v) { return std::clamp(v, 0.0f, 256.0f); };
            const vec2 size = layer.tileSize, by = layer.tileOffset;
            near = grid.cellsIn(low - vec2{reach(by.x + size.x - 1.0f), reach(by.y + size.y - grid.height)}, high + vec2{reach(-by.x), reach(-by.y)});
        }
        const usize begun = out.sprites.size();
        layer.drawChunks(*tex, tiles, grid, near, [&](const TileLayer::DrawnChunk& chunk) {
            render::SpriteDraw d;
            d.texture = tex->texture;
            d.filter = tex->filter;
            if (normals) d.normalMap = normals->texture, d.normalRegion = tex->region; // D-458
            d.center = {origin.x, origin.y};
            d.depth = origin.z;
            d.size = scale;
            d.order = drawn.order;
            d.chunk = static_cast<i32>(out.chunks.size());
            d.count = static_cast<u32>(chunk.sprites->quads.size());
            out.chunks.push_back(chunk.sprites);
            // Hexagons reach into the next block's lines, so theirs are put in order below.
            if (!byY && !grid.hexagonal()) {
                out.sprites.push_back(d);
                return;
            }
            for (i32 i = 0; i < TileLayer::kLines; ++i) { // line by line, among the sprites
                const i32 line = chunk.line - i;
                d.first = chunk.lines[static_cast<usize>(i)];
                d.count = chunk.lines[static_cast<usize>(i) + 1] - d.first;
                if (d.count == 0 || (grid.square() && (line < near.y0 || line > near.y1))) continue;
                d.sortY = -(origin.y + grid.lineY(line) * scale.y);
                out.sprites.push_back(d);
            }
        });
        if (!byY && grid.hexagonal()) {
            const auto mine = std::span(out.sprites).subspan(begun);
            std::ranges::stable_sort(mine, {}, &render::SpriteDraw::sortY);
            for (render::SpriteDraw& d : mine) d.sortY = 0.0f;
        }
    }
}

void appendParticles(render::RenderWorld& out, const ParticleEmitter2D& e, const render::CachedTexture& tex,
                     const math::mat4& w, vec2 shift, const math::vec4* view) {
    const i32 frames = render::frameCount(tex, e.columns, e.rows);
    const DrawOrder drawn = drawOrder(out.sortingLayers, e.sortingLayer, e.order,
                                      w.cols[3].y + shift.y + e.ySortOffset * length(w.cols[1].xyz()));
    const ParticleOrigin origin{{w.cols[3].x, w.cols[3].y},
                                std::atan2(w.cols[0].y, w.cols[0].x),
                                {length(w.cols[0].xyz()), length(w.cols[1].xyz())}};
    for (const Particle2D& p : e.state.particles) {
        const float t = std::clamp(p.age / p.life, 0.0f, 1.0f);
        const float size = particleSize(e, t);
        const math::vec4 color = particleColor(e, t);
        if (size <= 0.0f || color.w <= 0.0f) continue;
        const i32 frame = e.frames == ParticleEmitter2D::ParticleFrames::Random
                              ? static_cast<i32>(p.frame) % frames
                              : std::min(frames - 1, static_cast<i32>(t * static_cast<float>(frames)));
        render::SpriteDraw d;
        d.texture = tex.texture;
        const ParticlePose pose = particlePose(e, p, origin);
        d.center = pose.center + shift;
        d.depth = w.cols[3].z;
        const render::FrameView shown = render::frameView(tex, e.columns, e.rows, frame); // centered: its pivot isn't used
        d.size = {size * pose.scale.x, size * (shown.size.y / std::max(1.0f, shown.size.x)) * pose.scale.y};
        d.rotation = pose.rotation;
        d.uvRect = tex.inTexture(shown.uv);
        if (view && !rectInView(d.center, d.size, d.rotation, *view)) continue;
        const float k = std::max(0.0f, e.brightness);
        d.color = {srgbToLinear(color.x) * k, srgbToLinear(color.y) * k, srgbToLinear(color.z) * k,
                   color.w};
        d.order = drawn.order;
        d.sortY = drawn.sortY;
        d.blend = e.blend;
        d.emissive = std::clamp(e.emissive, 0.0f, 1.0f);
        out.sprites.push_back(d);
    }
}

// A Shape 2D (D-379): what's inside it, the strips along its edge, and the line around it.
void appendShape(render::RenderWorld& out, const Scene& scene, EntityId id, const Shape2D& s, render::TextureCache& textures, const mat4& w, vec2 period, const vec4* view) {
    const std::optional<vec4> bounds = shapeBounds(s);
    if (!bounds) return;
    const vec2 scale{length(w.cols[0].xyz()), length(w.cols[1].xyz())};
    if (!(scale.x > 0.0f) || !(scale.y > 0.0f)) return;
    const float turn = std::atan2(w.cols[0].y, w.cols[0].x), cs = std::cos(turn), sn = std::sin(turn);
    // A shape mirrored by its scale (one side of it negative) keeps its look: turned by half a circle and mirrored.
    const vec2 facing{scale.x, w.cols[0].x * w.cols[1].y - w.cols[0].y * w.cols[1].x < 0.0f ? -scale.y : scale.y};
    const vec2 at{w.cols[3].x, w.cols[3].y}, mid{(bounds->x + bounds->z) * 0.5f * facing.x, (bounds->y + bounds->w) * 0.5f * facing.y};
    const vec2 middle = at + vec2{mid.x * cs - mid.y * sn, mid.x * sn + mid.y * cs}, seen{(bounds->z - bounds->x) * scale.x, (bounds->w - bounds->y) * scale.y};
    std::shared_ptr<const ShapeMesh> mesh;
    const float across = view ? view->z - view->x : 8.0f * std::max(seen.x, seen.y);
    const float tolerance = shapeTolerance(across / 8000.0f / std::max(scale.x, scale.y)); // a quarter of a pixel off at most, if the view is 2000 pixels wide; without a view, a thousandth of its size
    const std::shared_ptr<const ShapeRegion> region = shapeRegion(scene, id, tolerance, false); // D-461
    const bool path = s.kind == ShapeKind::Path || region;
    if (path) {
        std::vector<float> aspects;
        for (const PathEdge& e : s.edges) {
            const render::CachedTexture* t = e.texture.empty() ? nullptr : textures.get(e.texture);
            aspects.push_back(t && !t->failed && t->height > 0 ? static_cast<float>(t->width) / static_cast<float>(t->height) : 1.0f);
        }
        mesh = shapeMesh(s, tolerance, aspects, region);
    }
    const float k = std::max(0.0f, s.brightness);
    const auto linear = [&](const vec4& c) { return vec4{srgbToLinear(c.x) * k, srgbToLinear(c.y) * k, srgbToLinear(c.z) * k, c.w}; };
    const render::CachedTexture* own = s.texture.empty() ? nullptr : textures.get(s.texture);
    if (!own || own->failed) own = textures.white();
    if (!own) return;
    const float reach = length(seen) * 0.5f;
    eachParallaxCopy(period, vec4{middle.x - reach, middle.y - reach, middle.x + reach, middle.y + reach}, view, [&](vec2 copy) {
        if (view && !rectInView(middle + copy, seen, turn, *view)) return;
        render::SpriteDraw d;
        d.texture = own->texture;
        d.filter = own->filter;
        d.uvRect = own->inTexture({0.0f, 0.0f, 1.0f, 1.0f});
        d.center = middle + copy;
        d.size = seen;
        d.rotation = turn;
        d.depth = w.cols[3].z;
        d.color = linear(s.color);
        const DrawOrder drawn = drawOrder(out.sortingLayers, s.sortingLayer, s.order, w.cols[3].y + copy.y + s.ySortOffset * scale.y);
        d.order = drawn.order;
        d.sortY = drawn.sortY;
        d.blend = s.blend;
        d.emissive = std::clamp(s.emissive, 0.0f, 1.0f);
        render::SpriteShape shape;
        shape.origin = at + copy;
        shape.scale = facing;
        shape.outlineColor = linear(s.outlineColor);
        shape.outline = std::max(0.0f, s.outline);
        shape.glow = std::max(0.0f, s.glow);
        shape.tiles = {1.0f / std::max(0.001f, s.textureSize.x), 1.0f / std::max(0.001f, s.textureSize.y)};
        if (s.gradient != ShapeGradient::None && std::isfinite(s.gradientAngle)) { // D-461
            const vec4 box = mesh ? mesh->box : vec4{s.size.x * -0.5f, s.size.y * -0.5f, s.size.x * 0.5f, s.size.y * 0.5f};
            const vec2 half{std::max(std::abs(box.z - box.x) * 0.5f, 1e-6f), std::max(std::abs(box.w - box.y) * 0.5f, 1e-6f)};
            shape.gradient = s.gradient == ShapeGradient::Linear ? render::SpriteShape::Gradient::Linear : render::SpriteShape::Gradient::Radial;
            shape.second = linear(s.gradientColor);
            if (!s.filled) shape.second.w = 0.0f;
            shape.gradientMid = {(box.x + box.z) * 0.5f, (box.y + box.w) * 0.5f};
            const vec2 way{std::cos(radians(s.gradientAngle)), std::sin(radians(s.gradientAngle))};
            const float reaches = 2.0f * (std::abs(way.x) * half.x + std::abs(way.y) * half.y); // from one end of it to the other, that way
            shape.gradientPer = s.gradient == ShapeGradient::Linear ? way * (1.0f / reaches) : vec2{1.0f / half.x, 1.0f / half.y};
        }
        if (!path) {
            shape.kind = s.kind == ShapeKind::Rectangle ? render::SpriteShape::Kind::Rectangle : s.kind == ShapeKind::Ellipse ? render::SpriteShape::Kind::Ellipse : render::SpriteShape::Kind::Star;
            shape.units = {std::abs(s.size.x), std::abs(s.size.y)};
            shape.rounding = std::clamp(s.rounding, 0.0f, std::min(shape.units.x, shape.units.y) * 0.5f);
            shape.tips = static_cast<float>(std::clamp(s.tips, 3, 64));
            shape.inner = std::clamp(s.inner, 0.05f, 1.0f);
            if (!s.filled) d.color.w = 0.0f;
            d.shape = std::make_shared<const render::SpriteShape>(shape);
            out.sprites.push_back(std::move(d));
            return;
        }
        shape.noInnerGlow = shapeCloses(s) && s.filled;
        const render::SpriteShape::Gradient gradient = shape.gradient;
        for (const ShapeMesh::Part& part : mesh->parts) {
            render::SpriteDraw piece = d;
            shape.kind = part.outline ? render::SpriteShape::Kind::Line : render::SpriteShape::Kind::Inside;
            shape.corners = part.corners;
            shape.gradient = part.outline || part.strip >= 0 ? render::SpriteShape::Gradient::None : gradient;
            shape.glow = part.strip >= 0 || (!part.outline && s.outline > 0.0f) ? 0.0f : std::max(0.0f, s.glow);
            if (part.strip >= 0) {
                const render::CachedTexture* t = textures.get(s.edges[static_cast<usize>(part.strip)].texture);
                if (!t || t->failed) continue;
                piece.texture = t->texture;
                piece.filter = t->filter;
                piece.uvRect = t->inTexture({0.0f, 0.0f, 1.0f, 1.0f});
                piece.color = linear({1.0f, 1.0f, 1.0f, s.color.w});
            }
            piece.shape = std::make_shared<const render::SpriteShape>(shape);
            out.sprites.push_back(std::move(piece));
        }
    });
}

// How much of each of a model's morph targets an object shows: what its clips say, or the model itself, and over that its Morph Targets (D-454).
void appendMorphs(std::vector<float>& out, const render::CachedModel& model, const Animator3D* animator, const MorphTargets* own) {
    const usize first = out.size();
    if (animator && animator->morphs.size() == model.shapes.size()) out.insert(out.end(), animator->morphs.begin(), animator->morphs.end());
    else
        for (const assets::ModelShape& s : model.shapes) out.push_back(s.rest);
    if (!own || !own->enabled) return;
    for (const MorphValue& v : own->values)
        if (const auto it = std::ranges::find(model.shapes, v.name, &assets::ModelShape::name); it != model.shapes.end() && std::isfinite(v.value))
            out[first + static_cast<usize>(it - model.shapes.begin())] = v.value;
}

} // namespace

Scene::Scene(std::string name) : m_name(std::move(name)) {
    registerReflection(); // subtree()/instantiate() copy components through the registry
}

EntityId Scene::create(std::string name, EntityId parent) { return create(std::move(name), parent, Guid::generate()); }

EntityId Scene::create(std::string name, EntityId parent, const Guid& guid) {
    const EntityId id = m_world.create(guid);
    if (id == kNoEntity) return kNoEntity;
    m_world.add<EntityInfo>(id, std::move(name));
    m_world.add<Hierarchy>(id);
    m_world.add<Transform>(id);
    link(id, exists(parent) ? parent : kNoEntity, kNoEntity);
    return id;
}

// ---- Hierarchy ----

std::vector<EntityId>& Scene::siblingsOf(EntityId parent) {
    m_allValid = false; // the caller changes the hierarchy
    return parent == kNoEntity ? m_roots : m_world.get<Hierarchy>(parent).children;
}

const std::vector<EntityId>& Scene::children(EntityId parent) const {
    static const std::vector<EntityId> kNone;
    if (parent == kNoEntity) return m_roots;
    const Hierarchy* h = m_world.tryGet<Hierarchy>(parent);
    return h ? h->children : kNone;
}

EntityId Scene::parent(EntityId id) const {
    const Hierarchy* h = m_world.tryGet<Hierarchy>(id);
    return h ? h->parent : kNoEntity;
}

void Scene::unlink(EntityId id) {
    std::erase(siblingsOf(parent(id)), id);
    m_world.get<Hierarchy>(id).parent = kNoEntity;
}

void Scene::link(EntityId id, EntityId parent, EntityId before) {
    std::vector<EntityId>& list = siblingsOf(parent);
    const auto it = std::find(list.begin(), list.end(), before);
    list.insert(it, id); // end() when `before` isn't a sibling
    m_world.get<Hierarchy>(id).parent = parent;
}

std::vector<EntityId> Scene::all() const {
    if (m_allValid && m_allOrder.size() == size()) return m_allOrder;
    m_allOrder.clear();
    m_allOrder.reserve(size());
    std::vector<EntityId> stack(m_roots.rbegin(), m_roots.rend());
    while (!stack.empty()) {
        const EntityId id = stack.back();
        stack.pop_back();
        m_allOrder.push_back(id);
        const std::vector<EntityId>& kids = children(id);
        stack.insert(stack.end(), kids.rbegin(), kids.rend());
    }
    m_allValid = true;
    return m_allOrder;
}

bool Scene::isDescendantOf(EntityId id, EntityId ancestor) const {
    for (EntityId e = id; exists(e); e = parent(e))
        if (e == ancestor) return true;
    return false;
}

void Scene::destroy(EntityId id) {
    if (!exists(id)) return;
    // Collect first: destroying edits the hierarchy lists being walked.
    std::vector<EntityId> doomed{id};
    for (usize i = 0; i < doomed.size(); ++i) {
        const std::vector<EntityId>& kids = children(doomed[i]);
        doomed.insert(doomed.end(), kids.begin(), kids.end());
    }
    unlink(id);
    for (const EntityId e : doomed) m_world.destroy(e);
    m_allValid = false;
}

bool Scene::setParent(EntityId id, EntityId parent, EntityId before, bool keepWorld) {
    if (!exists(id) || id == before) return false;
    if (parent != kNoEntity && (!exists(parent) || isDescendantOf(parent, id))) return false;
    if (keepWorld) {
        const mat4 world = worldMatrix(id);
        const mat4 local = parent != kNoEntity ? inverse(worldMatrix(parent)) * world : world;
        // Decompose: translation, per-axis scale, then rotation from the normalized basis.
        const vec3 s{length(local.cols[0].xyz()), length(local.cols[1].xyz()), length(local.cols[2].xyz())};
        Transform& t = transform(id);
        t.position = local.cols[3].xyz();
        if (s.x > 1e-6f && s.y > 1e-6f && s.z > 1e-6f) {
            t.scale = s;
            t.rotation = quat::fromBasis(local.cols[0].xyz() / s.x, local.cols[1].xyz() / s.y, local.cols[2].xyz() / s.z);
        }
    }
    unlink(id);
    link(id, parent, before);
    return true;
}

EntityId Scene::copyTreeRec(const Scene& src, EntityId srcId, EntityId parent, EntityId before,
                            std::vector<std::pair<Guid, EntityId>>& made, bool keepGuids) {
    EntityId id = keepGuids ? m_world.create(src.guid(srcId)) : kNoEntity;
    if (id == kNoEntity) id = m_world.create();
    // Copy every reflected component (built-in or not) through the registry.
    ecs::World& from = const_cast<ecs::World&>(src.m_world); // ComponentOps::get isn't const; we only read
    for (const reflect::TypeInfo* type : reflect::registry().components()) {
        const reflect::ComponentOps& ops = *type->component;
        if (!ops.has(from, srcId)) continue;
        // Add first, then look the source up: when copying within one World the add
        // can grow the pool and move the source component.
        void* dst = ops.add(m_world, id);
        type->copy(dst, ops.get(from, srcId));
    }
    // A component type that isn't reflected would be lost; the three core ones always are.
    AYANA_VERIFY(m_world.has<EntityInfo>(id) && m_world.has<Hierarchy>(id) && m_world.has<Transform>(id),
                 "scene components aren't registered");
    // Runtime handles don't carry over.
    if (RigidBody2D* rb = get<RigidBody2D>(id)) rb->body = {};
    if (AudioSource* a = get<AudioSource>(id)) a->voice = 0, a->behind = -1.0f;
    if (ParticleEmitter2D* p = get<ParticleEmitter2D>(id)) p->state = {};

    Hierarchy& h = m_world.get<Hierarchy>(id);
    const std::vector<EntityId> srcChildren = h.children;
    h.children.clear();
    h.parent = kNoEntity;
    link(id, parent, before);
    made.emplace_back(src.guid(srcId), id);
    for (const EntityId c : srcChildren) copyTreeRec(src, c, id, kNoEntity, made, keepGuids);
    return id;
}

void Scene::pointReferencesAtCopies(const Scene& src, const std::vector<std::pair<EntityId, EntityId>>& roots) {
    // References between the copied objects (a button's On Click target, a canvas's First Selected, a slider's
    // fill) go to the copies (D-194). Each copy has its source's shape: walk them side by side.
    std::vector<std::pair<EntityId, EntityId>> copies; // source -> copy
    const auto pair = [&](const auto& self, EntityId from, EntityId to) -> void {
        copies.emplace_back(from, to);
        const std::vector<EntityId>& a = src.children(from);
        const std::vector<EntityId>& b = children(to);
        for (usize i = 0; i < a.size() && i < b.size(); ++i) self(self, a[i], b[i]);
    };
    for (const auto& [from, to] : roots) pair(pair, from, to);
    const reflect::TypeInfo* hierarchy = reflect::registry().find(reflect::typeId<Hierarchy>());
    for (const auto& [from, copy] : copies) {
        for (const reflect::TypeInfo* type : reflect::registry().components()) {
            if (type == hierarchy) continue; // parent and children are set by link()
            void* component = type->component->get(m_world, copy);
            if (!component) continue;
            for (const reflect::FieldInfo& f : type->fields) remapEntities(*f.type, f.get(component), copies);
        }
    }
}

EntityId Scene::copyTree(const Scene& src, EntityId srcId, EntityId parent, EntityId before, bool remap, bool keepGuids) {
    std::vector<std::pair<Guid, EntityId>> made; // source Guid -> copy
    const EntityId id = copyTreeRec(src, srcId, parent, before, made, keepGuids);
    if (remap) pointReferencesAtCopies(src, {{srcId, id}});
    // Prefab links point at their instance root: a copied instance links to the copied root;
    // a copy of only part of an instance becomes a plain object (D-037).
    for (const auto& [oldGuid, copy] : made) {
        PrefabLink* link = get<PrefabLink>(copy);
        if (!link) continue;
        const auto root = std::find_if(made.begin(), made.end(), [&](const auto& m) { return m.first == link->instance; });
        if (root == made.end()) remove<PrefabLink>(copy);
        else link->instance = guid(root->second);
    }
    return id;
}

Scene Scene::subtree(EntityId id) const {
    Scene out(m_name);
    if (exists(id)) out.copyTree(*this, id, kNoEntity, kNoEntity);
    return out;
}

EntityId Scene::instantiate(const Scene& tree, EntityId parent, EntityId before, bool keepGuids) {
    if (parent != kNoEntity && !exists(parent)) parent = kNoEntity;
    EntityId first = kNoEntity;
    std::vector<std::pair<EntityId, EntityId>> copies; // the roots: references between them are kept too
    for (const EntityId root : tree.roots()) {
        const EntityId id = copyTree(tree, root, parent, before, false, keepGuids);
        copies.emplace_back(root, id);
        if (first == kNoEntity) first = id;
    }
    pointReferencesAtCopies(tree, copies);
    return first;
}

std::string Scene::uniqueName(const std::string& base, EntityId parent) const {
    // Strip an existing " (N)" suffix so duplicates of "Cube (1)" become "Cube (2)".
    std::string stem = base;
    if (const auto open = stem.rfind(" ("); open != std::string::npos && stem.back() == ')') {
        const std::string digits = stem.substr(open + 2, stem.size() - open - 3);
        if (!digits.empty() && std::all_of(digits.begin(), digits.end(), [](char ch) { return ch >= '0' && ch <= '9'; }))
            stem = stem.substr(0, open);
    }
    // One look at each sibling, as a game may spawn thousands: which numbers are taken. One more than the siblings is free in any case.
    const std::vector<EntityId>& siblings = children(parent);
    std::vector<bool> taken(siblings.size() + 2);
    for (const EntityId e : siblings) {
        const std::string_view n = name(e);
        if (!n.starts_with(stem)) continue;
        std::string_view rest = n.substr(stem.size());
        if (rest.empty()) taken[0] = true;
        if (!rest.starts_with(" (") || !rest.ends_with(')')) continue;
        rest = rest.substr(2, rest.size() - 3);
        usize number = 0;
        const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), number);
        if (error == std::errc() && end == rest.data() + rest.size() && rest[0] != '0' && number < taken.size()) taken[number] = true;
    }
    if (!taken[0]) return stem;
    return stem + " (" + std::to_string(std::find(taken.begin() + 1, taken.end(), false) - taken.begin()) + ")";
}

EntityId Scene::duplicate(EntityId id) {
    if (!exists(id)) return kNoEntity;
    const EntityId par = parent(id);
    const std::string newName = uniqueName(name(id), par);
    // Place the copy right after the original among its siblings.
    const std::vector<EntityId>& sibs = children(par);
    const auto it = std::find(sibs.begin(), sibs.end(), id);
    const EntityId nextSibling = it != sibs.end() && it + 1 != sibs.end() ? *(it + 1) : kNoEntity;
    const EntityId copy = copyTree(*this, id, par, nextSibling);
    info(copy).name = newName;
    return copy;
}

// ---- Transforms ----

mat4 Scene::worldMatrix(EntityId id) const { return exists(id) ? matrixOf(id).world : mat4::identity(); }

const Scene::WorldMatrices::Entry& Scene::matrixOf(EntityId id) const {
    WorldMatrices& m = m_matrices;
    if (id.index >= m.entries.size()) m.entries.resize(std::max<usize>(id.index + 1, m.entries.size() * 2));
    if (m.pass && m.entries[id.index].seen == m.pass) return m.entries[id.index];
    const EntityId up = parent(id);
    const bool under = exists(up);
    const u64 above = under ? matrixOf(up).version : 0; // can move the entries
    WorldMatrices::Entry& e = m.entries[id.index];
    const Transform& t = transform(id);
    if (!e.version || e.above != above || e.local.position != t.position || e.local.scale != t.scale || e.local.rotation != t.rotation) {
        e.local = t;
        e.above = above;
        e.world = under ? m.entries[up.index].world * t.local() : t.local();
        e.version = ++m.made;
    }
    e.seen = m.pass;
    return e;
}

quat Scene::worldRotation(EntityId id) const {
    quat q = quat::identity();
    for (EntityId e = id; exists(e); e = parent(e)) q = transform(e).rotation * q;
    return normalize(q);
}

void Scene::setWorldRotation(EntityId id, quat rotation) {
    if (exists(id)) transform(id).rotation = normalize(conjugate(worldRotation(parent(id))) * rotation);
}

bool Scene::isFlat(EntityId id) const {
    for (EntityId e = id; exists(e); e = parent(e))
        if (const quat& q = transform(e).rotation; q.x * q.x + q.y * q.y > 1e-10f) return false;
    return true;
}

float Scene::worldAngle2D(EntityId id) const {
    if (!isFlat(id)) return toEuler(worldRotation(id)).z;
    const mat4 w = worldMatrix(id); // with the scales: a mirrored parent turns the angle too
    return std::atan2(w.cols[0].y, w.cols[0].x);
}

void Scene::setWorldPose2D(EntityId id, vec2 position, float angle) {
    if (!exists(id)) return;
    const EntityId par = parent(id);
    const mat4 parentWorld = par != kNoEntity ? worldMatrix(par) : mat4::identity();
    const float worldZ = worldMatrix(id).cols[3].z;
    const mat4 invParent = inverse(parentWorld);
    const vec3 local = transformPoint(invParent, {position.x, position.y, worldZ});
    // A parent scaled to zero can't be inverted: leave the object where it is.
    if (!std::isfinite(local.x) || !std::isfinite(local.y) || !std::isfinite(local.z)) return;
    Transform& t = transform(id);
    t.position = local;
    if (!isFlat(id)) {
        // The z-rotation comes first (R = Ry * Rx * Rz), so turning by the difference there leaves x and y alone.
        t.rotation = normalize(t.rotation * quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, angle - worldAngle2D(id)));
        return;
    }
    // Parent rotation around z (2D): subtract it.
    const float parentAngle = std::atan2(parentWorld.cols[0].y, parentWorld.cols[0].x);
    t.rotation = quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, angle - parentAngle);
}

bool Scene::isActiveInHierarchy(EntityId id) const {
    for (EntityId e = id; exists(e); e = parent(e))
        if (!info(e).active) return false;
    return true;
}

// ---- Runtime ----

void updateLooks(PostProcessing3D& p, float dt, bool simulate) {
    PostProcessing3D::Looks& l = p.looks;
    if (!simulate) {
        if (l.began) l = {};
        return;
    }
    if (!l.began || l.wanted != p.look) { // from what's to be seen now, wherever a fade was
        for (auto& s : l.shown) s.from = s.now;
        std::erase_if(l.shown, [](const auto& s) { return s.from <= 0.0f; });
        const auto had = std::ranges::find(l.shown, p.look, &PostProcessing3D::Looks::Shown::look);
        const float from = had != l.shown.end() ? had->from : 0.0f;
        if (had != l.shown.end()) l.shown.erase(had);
        while (l.shown.size() > render::PostProcess::kMostFadingLooks) l.shown.erase(std::ranges::min_element(l.shown, {}, &PostProcessing3D::Looks::Shown::from));
        if (!p.look.empty()) l.shown.push_back({p.look, from, from});
        l.done = l.began && p.lookFade > 0.0f ? 0.0f : 1.0f;
        l.wanted = p.look;
        l.began = true;
    }
    if (l.done < 1.0f) l.done = p.lookFade > 0.0f ? std::min(l.done + std::max(dt, 0.0f) / p.lookFade, 1.0f) : 1.0f;
    for (auto& s : l.shown) s.now = s.from + ((s.look == l.wanted ? 1.0f : 0.0f) - s.from) * l.done;
    if (l.done >= 1.0f) std::erase_if(l.shown, [&](const auto& s) { return s.look != l.wanted; });
}

void Scene::update(float dt, bool simulate, bool particles) {
    AYANA_PROFILE_SCOPE_IN(Game, "Sprites and particles");
    m_world.view<SpriteRenderer>().each([&](SpriteRenderer& s) {
        if (s.fps > 0.0f) s.time += dt;
    });
    m_world.view<ParticleEmitter2D>().each([&](EntityId id, ParticleEmitter2D& e) {
        if (!e.enabled || !isActiveInHierarchy(id)) {
            e.state = {}; // it starts afresh when it comes back
            return;
        }
        const bool wasFinished = e.state.finished;
        updateParticles(e, e.state, particleOrigin(id), particles ? dt : 0.0f);
        if (simulate && e.state.finished && !wasFinished && e.whenDone != ParticleEmitter2D::ParticleDone::Nothing)
            m_finishedEffects.push_back(id);
    });
    m_world.view<PostProcessing3D>().each([&](EntityId id, PostProcessing3D& p) { updateLooks(p, dt, simulate && p.enabled && isActiveInHierarchy(id)); });
    m_world.view<Weather>().each([&](EntityId id, Weather& w) {
        if (w.enabled && isActiveInHierarchy(id)) updateWeather(w, dt, simulate, particles); // D-369
    });
    for (const EntityId id : all()) // the first one, whose weather is drawn
        if (Weather* w = get<Weather>(id); w && w->enabled && isActiveInHierarchy(id)) {
            updateTracks(*w, *this, dt, simulate);
            updateRoofs(*w, *this, dt);
            break;
        }
    // 3D particles (D-287): how many each emitter starts this frame and where; the GPU does the rest.
    m_world.view<ParticleEmitter3D>().each([&](EntityId id, ParticleEmitter3D& e) {
        e.spawn = 0;
        e.dt = 0.0f;
        if (!e.enabled || !isActiveInHierarchy(id)) {
            if (e.started) ++e.generation;
            e.started = false;
            return;
        }
        if (!e.started) { // afresh: the GPU drops what it had
            e.started = true;
            e.time = e.carry = e.nextBurst = 0.0f;
            e.nextHead = 0;
            e.nextEmitted = 0;
            ++e.generation;
        }
        const u32 max = static_cast<u32>(std::clamp(e.maxParticles, 1, 1 << 20));
        e.head = e.nextHead % max;
        e.emitted = e.nextEmitted;
        const float step = particles ? std::max(dt, 0.0f) : 0.0f;
        e.dt = step;
        if (step <= 0.0f) return;
        u64 n = 0;
        if (e.emitting && (e.loop || e.time < e.duration)) {
            e.carry += std::max(e.rate, 0.0f) * step;
            const float whole = std::floor(e.carry);
            n = static_cast<u64>(whole);
            e.carry -= whole;
            if (e.burst > 0 && e.time >= e.nextBurst) {
                n += static_cast<u64>(e.burst);
                e.nextBurst = e.burstInterval > 0.0f ? e.nextBurst + e.burstInterval : std::numeric_limits<float>::infinity();
            }
        }
        n += std::exchange(e.pending, 0u);
        e.time += step;
        e.spawn = static_cast<u32>(std::min<u64>(n, max));
        e.nextHead = (e.head + e.spawn) % max;
        e.nextEmitted = e.emitted + e.spawn;
    });
    // Pixel worlds (D-298): made from their settings (also in the editor, to show), stepped 60 times a second while the
    // game runs, at most twice a frame.
    m_world.view<PixelWorld>().each([&](EntityId id, PixelWorld& w) {
        if (!w.enabled || !isActiveInHierarchy(id)) return;
        preparePixelWorld(w);
        if (!particles || !(dt > 0.0f)) return;
        w.carry = std::min(w.carry + dt, 2.0f / 60.0f);
        while (w.carry >= 1.0f / 60.0f) {
            w.carry -= 1.0f / 60.0f;
            stepPixelWorld(w);
        }
    });
    // Hair (D-295): the step its strands take this frame; on starting again, they're placed as they grew.
    m_world.view<Hair>().each([&](EntityId id, Hair& h) {
        h.dt = 0.0f;
        if (!h.enabled || !isActiveInHierarchy(id)) {
            if (h.started) ++h.generation;
            h.started = false;
            return;
        }
        if (!h.started) {
            h.started = true;
            ++h.generation;
        }
        h.dt = particles ? std::max(dt, 0.0f) : 0.0f;
    });
    // Fluid particles (D-294): how many start this frame, as particles do.
    m_world.view<Fluid>().each([&](EntityId id, Fluid& f) {
        f.emit = 0;
        f.dt = 0.0f;
        if (!f.enabled || !isActiveInHierarchy(id)) {
            if (f.started) ++f.generation;
            f.started = false;
            return;
        }
        if (!f.started) {
            f.started = true;
            f.active = 0;
            f.carry = 0.0f;
            ++f.generation;
        }
        const float step = particles ? std::max(dt, 0.0f) : 0.0f;
        f.dt = step;
        if (step <= 0.0f) return;
        f.carry += std::max(f.pourRate, 0.0f) * step;
        const float whole = std::floor(f.carry);
        f.carry -= whole;
        const u32 room = std::clamp<u32>(f.maxParticles, 64u, 200000u) - std::min(f.active, std::clamp<u32>(f.maxParticles, 64u, 200000u));
        f.emit = std::min(static_cast<u32>(whole), room);
        f.active += f.emit;
    });
    if (!simulate) return;
    updateWater(dt);
    m_world.view<Rotator, Transform>().each([&](EntityId id, Rotator& r, Transform& t) {
        if (!r.enabled || !isActiveInHierarchy(id)) return;
        const quat delta = quat::fromAxisAngle(r.axis, radians(r.degreesPerSecond) * dt);
        t.rotation = normalize(delta * t.rotation);
    });
}

void Scene::fluidSolids(EntityId id, render::FluidDraw& out) const {
    std::vector<std::pair<float, render::FluidSolid>> found;
    const vec3 middle = (out.low + out.high) * 0.5f;
    const_cast<ecs::World&>(m_world).view<Collider3D>().each([&](EntityId other, const Collider3D& c) { // only read
        if (!c.enabled || c.sensor || other == id || !isActiveInHierarchy(other)) return;
        const bool box = c.shape == ColliderShape3D::Box, ball = c.shape == ColliderShape3D::Sphere;
        if (!box && !ball && c.shape != ColliderShape3D::Capsule) return;
        const mat4 m = worldMatrix(other);
        const vec3 scale{length(m.cols[0].xyz()), length(m.cols[1].xyz()), length(m.cols[2].xyz())};
        if (scale.x < 1e-6f || scale.y < 1e-6f || scale.z < 1e-6f) return;
        const vec3 at = transformPoint(m, c.offset);
        render::FluidSolid s;
        s.id = other.bits();
        vec3 around{}; // half of the box around it, along the world's axes
        if (box) {
            s.half = vec3(c.size.x * scale.x, c.size.y * scale.y, c.size.z * scale.z) * 0.5f;
        } else {
            s.radius = std::max(c.radius * (ball ? std::max({scale.x, scale.y, scale.z}) : std::max(scale.x, scale.z)), 1e-4f);
            s.half.y = ball ? 0.0f : std::max(0.5f * c.height * scale.y - s.radius, 0.0f);
            around = vec3(s.radius);
        }
        const float halves[] = {s.half.x, s.half.y, s.half.z}, scales[] = {scale.x, scale.y, scale.z};
        for (int a = 0; a < 3; ++a) {
            const vec3 axis = m.cols[a].xyz() / scales[a];
            s.toLocal[a] = vec4(axis, -dot(axis, at));
            around += vec3{std::abs(axis.x), std::abs(axis.y), std::abs(axis.z)} * halves[a];
        }
        const vec3 low = at - around, high = at + around;
        // What only touches the basin's edge, such as the walls built around it, isn't met: the basin keeps the water off it already.
        const vec3 inLow = out.low + vec3(out.radius), inHigh = out.high - vec3(out.radius);
        if (low.x > inHigh.x || low.y > inHigh.y || low.z > inHigh.z || high.x < inLow.x || high.y < inLow.y || high.z < inLow.z) return;
        found.push_back({length(math::max(math::max(low - middle, middle - high), vec3{})), s});
    });
    if (found.size() > render::FluidSolid::kMost) { // the nearest to its middle
        std::ranges::stable_sort(found, {}, [](const auto& f) { return f.first; });
        found.resize(render::FluidSolid::kMost);
    }
    for (const auto& [away, s] : found) out.solids.push_back(s);
}

void Scene::waterSolids(EntityId id, const Water3D& w, u32 n, std::vector<float>& sunk, std::vector<u8>& stands) const {
    const mat4 world = worldMatrix(id);
    const vec3 middle = world.cols[3].xyz();
    const vec2 size{std::max(w.size.x, 0.1f), std::max(w.size.y, 0.1f)};
    const float dx = size.x / static_cast<float>(n - 1), dz = size.y / static_cast<float>(n - 1);
    const vec3 corner{middle.x - size.x * 0.5f, middle.y, middle.z - size.y * 0.5f};
    // How deep what has a Collider 3D is in it now, at each point.
    sunk.assign(usize{n} * n, 0.0f);
    stands.assign(usize{n} * n, 0);
    const_cast<ecs::World&>(m_world).view<Collider3D>().each([&](EntityId other, const Collider3D& c) { // only read
        if (!c.enabled || other == id || !isActiveInHierarchy(other)) return;
        const mat4 m = worldMatrix(other);
        const vec3 scale{length(m.cols[0].xyz()), length(m.cols[1].xyz()), length(m.cols[2].xyz())};
        const vec3 at = transformPoint(m, c.offset);
        const bool shaped = c.shape == ColliderShape3D::Box || c.shape == ColliderShape3D::Sphere || c.shape == ColliderShape3D::Capsule; // the others are taken for boxes here
        const bool ball = c.shape == ColliderShape3D::Sphere, box = c.shape != ColliderShape3D::Sphere && c.shape != ColliderShape3D::Capsule;
        // A box by its footprint in its own space (turned as it is); a ball or a capsule round.
        const vec3 corners = box ? vec3(c.size.x * scale.x, c.size.y * scale.y, c.size.z * scale.z) * 0.5f : vec3{};
        const float reach = ball ? c.radius * std::max({scale.x, scale.y, scale.z})
                          : c.shape == ColliderShape3D::Capsule ? c.radius * std::max(scale.x, scale.z)
                                                                 : std::sqrt(corners.x * corners.x + corners.z * corners.z);
        const float half = ball ? reach : c.shape == ColliderShape3D::Capsule ? 0.5f * c.height * scale.y : corners.y;
        const mat4 toBox = box ? math::inverse(m) : mat4::identity();
        if (at.y - half > corner.y + 1.0f || at.y + half < corner.y - 4.0f || reach <= 0.0f) return; // far above or below
        const i32 i0 = std::max(0, static_cast<i32>(std::floor((at.x - reach - corner.x) / dx))), i1 = std::min(static_cast<i32>(n) - 1, static_cast<i32>(std::ceil((at.x + reach - corner.x) / dx)));
        const i32 j0 = std::max(0, static_cast<i32>(std::floor((at.z - reach - corner.z) / dz))), j1 = std::min(static_cast<i32>(n) - 1, static_cast<i32>(std::ceil((at.z + reach - corner.z) / dz)));
        for (i32 j = j0; j <= j1; ++j)
            for (i32 i = i0; i <= i1; ++i) {
                const float px = corner.x + static_cast<float>(i) * dx - at.x, pz = corner.z + static_cast<float>(j) * dz - at.z;
                const float r2 = px * px + pz * pz;
                if (r2 > reach * reach) continue;
                if (box) {
                    const vec3 inside = transformPoint(toBox, {corner.x + static_cast<float>(i) * dx, at.y, corner.z + static_cast<float>(j) * dz}) - c.offset;
                    if (std::abs(inside.x) > 0.5f * c.size.x || std::abs(inside.z) > 0.5f * c.size.z) continue;
                }
                const float down = ball ? std::sqrt(reach * reach - r2) : half; // how far its bottom is below its middle there
                const float bottom = at.y - down, top = at.y + down;
                sunk[static_cast<usize>(j) * n + static_cast<usize>(i)] += std::max(0.0f, std::min(corner.y, top) - bottom);
                if (shaped && bottom < corner.y && top > corner.y) stands[static_cast<usize>(j) * n + static_cast<usize>(i)] = 1;
            }
    });
}

// For each point of the water: the foam left there, and how near something is that stands in it, 1 at it to 0 at Foam Width (D-443).
void Scene::foamAlong(EntityId id, const Water3D& w, u32 n, std::vector<vec2>& out) const {
    std::vector<float> sunk;
    std::vector<u8> stands;
    waterSolids(id, w, n, sunk, stands);
    const float dx = std::max(w.size.x, 0.1f) / static_cast<float>(n - 1), dz = std::max(w.size.y, 0.1f) / static_cast<float>(n - 1), slant = std::sqrt(dx * dx + dz * dz);
    // How far from the nearest: from its neighbours, once down and right, once up and left.
    std::vector<float> far(stands.size());
    for (usize k = 0; k < far.size(); ++k) far[k] = stands[k] ? 0.0f : 1e9f;
    const i32 last = static_cast<i32>(n) - 1;
    const auto from = [&](i32 i, i32 j, float step) { return i < 0 || j < 0 || i > last || j > last ? 1e9f : far[static_cast<usize>(j) * n + static_cast<usize>(i)] + step; };
    for (i32 j = 0; j <= last; ++j)
        for (i32 i = 0; i <= last; ++i) {
            float& f = far[static_cast<usize>(j) * n + static_cast<usize>(i)];
            f = std::min({f, from(i - 1, j, dx), from(i, j - 1, dz), from(i - 1, j - 1, slant), from(i + 1, j - 1, slant)});
        }
    for (i32 j = last; j >= 0; --j)
        for (i32 i = last; i >= 0; --i) {
            float& f = far[static_cast<usize>(j) * n + static_cast<usize>(i)];
            f = std::min({f, from(i + 1, j, dx), from(i, j + 1, dz), from(i + 1, j + 1, slant), from(i - 1, j + 1, slant)});
        }
    const float width = std::max(w.foamWidth, 0.01f);
    const bool kept = w.grid == n && w.left.size() == far.size();
    out.resize(far.size());
    for (usize k = 0; k < far.size(); ++k) out[k] = {kept ? w.left[k] : 0.0f, std::clamp(1.0f - far[k] / width, 0.0f, 1.0f)};
}

// A lake's waves (D-294): the wave equation on its grid, waves reflected at its edges; what moves through it pushes
// the water by how much deeper, or shallower, it's in it than it was.
void Scene::updateWater(float dt) {
    if (m_world.count<Water3D>() == 0 || dt <= 0.0f) return;
    m_world.view<Water3D>().each([&](EntityId id, Water3D& w) {
        if (!w.enabled || !isActiveInHierarchy(id)) return;
        const u32 n = std::clamp(w.resolution, 8u, 256u);
        const bool fresh = w.grid != n || w.heights.size() != usize{n} * n;
        if (fresh) {
            w.grid = n;
            w.heights.assign(usize{n} * n, 0.0f);
            w.speeds.assign(usize{n} * n, 0.0f);
            w.sunk.assign(usize{n} * n, 0.0f);
            w.left.assign(usize{n} * n, 0.0f);
        }
        const float dx = std::max(w.size.x, 0.1f) / static_cast<float>(n - 1), dz = std::max(w.size.y, 0.1f) / static_cast<float>(n - 1);
        std::vector<float> sunk;
        std::vector<u8> stands;
        waterSolids(id, w, n, sunk, stands);
        // Steps short enough for the waves to cross no more than half a point each.
        const float c = std::max(w.waveSpeed, 0.01f), spacing = std::min(dx, dz);
        const int steps = std::clamp(static_cast<int>(std::ceil(c * dt / (0.5f * spacing))), 1, 16);
        const float h = dt / static_cast<float>(steps), keep = std::exp(-std::max(w.damping, 0.0f) * h);
        // What was in it from the start (its bed, its banks) pushes nothing: only what goes in or out, by at most a
        // quarter of a unit a frame.
        if (!fresh)
            for (usize k = 0; k < sunk.size(); ++k) w.heights[k] -= std::clamp((sunk[k] - w.sunk[k]) * std::max(w.push, 0.0f) * 0.5f, -0.25f, 0.25f);
        // Foam is left where something goes in, out or across, and where the water itself moves fast; it stays there and fades (D-443).
        if (w.foam > 0.0f) {
            if (w.left.size() != sunk.size()) w.left.assign(sunk.size(), 0.0f);
            const float fades = std::exp(-dt / std::max(w.foamTime, 0.1f) * 1.6f);
            for (usize k = 0; k < sunk.size(); ++k) {
                const float moved = fresh ? 0.0f : std::abs(sunk[k] - w.sunk[k]) * 5.0f + std::max(0.0f, std::abs(w.speeds[k]) - 0.7f) * dt * 4.0f;
                w.left[k] = std::min(1.0f, w.left[k] * fades + moved);
            }
        }
        w.sunk = std::move(sunk);
        const auto at = [&](i32 i, i32 j) { return w.heights[static_cast<usize>(std::clamp(j, 0, static_cast<i32>(n) - 1)) * n + static_cast<usize>(std::clamp(i, 0, static_cast<i32>(n) - 1))]; };
        for (int step = 0; step < steps; ++step) {
            for (i32 j = 0; j < static_cast<i32>(n); ++j)
                for (i32 i = 0; i < static_cast<i32>(n); ++i) {
                    const float here = at(i, j);
                    const float bend = (at(i - 1, j) + at(i + 1, j) - 2.0f * here) / (dx * dx) + (at(i, j - 1) + at(i, j + 1) - 2.0f * here) / (dz * dz);
                    float& v = w.speeds[static_cast<usize>(j) * n + static_cast<usize>(i)];
                    v = (v + c * c * bend * h) * keep;
                }
            // A little smoothing of how they move, so what pushes one point doesn't ring at the grid's own size.
            std::vector<float> smooth(w.speeds.size());
            const auto speed = [&](i32 i, i32 j) { return w.speeds[static_cast<usize>(std::clamp(j, 0, static_cast<i32>(n) - 1)) * n + static_cast<usize>(std::clamp(i, 0, static_cast<i32>(n) - 1))]; };
            for (i32 j = 0; j < static_cast<i32>(n); ++j)
                for (i32 i = 0; i < static_cast<i32>(n); ++i)
                    smooth[static_cast<usize>(j) * n + static_cast<usize>(i)] = speed(i, j) * 0.8f + (speed(i - 1, j) + speed(i + 1, j) + speed(i, j - 1) + speed(i, j + 1)) * 0.05f;
            w.speeds = std::move(smooth);
            for (usize k = 0; k < w.heights.size(); ++k) w.heights[k] += w.speeds[k] * h;
        }
    });
}

ParticleOrigin Scene::particleOrigin(EntityId id) const {
    const mat4 w = worldMatrix(id);
    return {{w.cols[3].x, w.cols[3].y},
            std::atan2(w.cols[0].y, w.cols[0].x),
            {length(w.cols[0].xyz()), length(w.cols[1].xyz())}};
}

void Scene::restartParticles(EntityId id) {
    ParticleEmitter2D* e = get<ParticleEmitter2D>(id);
    if (e && e->enabled && isActiveInHierarchy(id)) scene::restartParticles(*e, e->state, particleOrigin(id));
}

std::vector<EntityId> Scene::takeFinishedEffects() {
    std::vector<EntityId> out;
    out.swap(m_finishedEffects);
    return out;
}

void Scene::resetParticles() {
    m_world.view<ParticleEmitter2D>().each([](ParticleEmitter2D& e) { e.state = {}; });
    m_world.view<ParticleEmitter3D>().each([](ParticleEmitter3D& e) { e.started = false; }); // a new generation when it next runs
}

void Scene::emitParticles(EntityId id, i32 count) {
    ParticleEmitter2D* e = get<ParticleEmitter2D>(id);
    if (e && e->enabled && isActiveInHierarchy(id)) scene::emitParticles(*e, e->state, particleOrigin(id), count);
}

// DrawItem::id for a part of what an object shows.
static u64 drawId(EntityId e, u32 part) { return ((u64{e.generation} << 32 | e.index) * 1024 + part) | u64{1} << 63; }

static void appendTerrain(render::RenderWorld& out, const render::CachedTerrain& ground, const mat4& place, bool shadows, EntityId id) { // D-367
    u32 number = 0;
    const auto add = [&](const render::CachedTerrain::Chunk& c) {
        render::DrawItem d{render::MeshId::None, nullptr, place, {}, &ground.material, vec3{1, 1, 1}, shadows};
        d.shape = &c.mesh;
        d.shapeKey = c.key;
        d.shapeRevision = c.revision;
        d.id = drawId(id, ++number);
        out.draws.push_back(d);
    };
    for (const render::CachedTerrain::Chunk& c : ground.chunks) add(c);
    for (const auto& caves : ground.caves) // D-468
        for (const render::CachedTerrain::Chunk& c : caves) add(c);
}

void Scene::buildRenderWorld(render::RenderWorld& out, render::TextureCache* textures, render::ModelCache* models,
                             const math::vec4* tileView, const ParallaxView* parallax, render::MaterialCache* materials) const {
    AYANA_PROFILE_SCOPE_IN(Render, "Gather the scene");
    out.clear();
    struct Pass { // nothing moves until this is done, so one look at each object is enough
        WorldMatrices& m;
        explicit Pass(WorldMatrices& matrices) : m(matrices) { m.pass = ++m.passes; }
        ~Pass() { m.pass = 0; }
    } pass(m_matrices);
    // Parallax (D-219): what each object with one does to itself and those under it.
    std::unordered_map<EntityId, ParallaxDraw> layers;
    if (parallax)
        for (const EntityId id : all())
            if (const Parallax2D* p = get<Parallax2D>(id); p && p->enabled && isActiveInHierarchy(id))
                layers.emplace(id, parallaxDraw(*this, id, *parallax, textures));
    const auto parallaxAt = [&](EntityId id) {
        if (layers.empty()) return ParallaxDraw{};
        const auto it = layers.find(parallaxOf(*this, id));
        return it == layers.end() ? ParallaxDraw{} : it->second;
    };
    const auto moved = [](mat4 m, vec2 by) {
        m.cols[3].x += by.x;
        m.cols[3].y += by.y;
        return m;
    };
    // Decals on characters (D-460) go to their models' draws, once all of both are known.
    struct Skin {
        const render::CachedModel* model;
        i32 firstJoint;
        usize firstDraw, lastDraw;
        bool playing;
    };
    struct Own {
        OnSkin on;
        EntityId id;
        render::DecalDraw draw;
    };
    std::unordered_map<EntityId, Skin> skins;
    std::vector<Own> worn;
    std::unordered_map<EntityId, std::vector<std::string>> clothes; // parts of a character that are cloth: it doesn't draw them itself (D-462)
    if (models && m_world.count<Cloth>() > 0)
        for (const EntityId id : all()) {
            const Cloth* c = get<Cloth>(id);
            if (!c || !c->enabled || !clothModeled(*c) || !isActiveInHierarchy(id)) continue;
            if (const ClothSource from = clothSource(*this, id, *c); from.character != kNoEntity && models->cloth(from.model, c->part, true)) clothes[from.character].push_back(c->part);
        }
    // 2D water first (D-143): a reflection shows what's above its water, so the tiles there are needed too, even
    // above the view.
    math::vec4 extended = tileView ? *tileView : math::vec4{};
    for (const EntityId id : all()) {
        const Water2D* water = get<Water2D>(id);
        if (!water || !water->enabled || water->size.x <= 0.0f || water->size.y <= 0.0f || !isActiveInHierarchy(id))
            continue;
        const Water2D& w = *water;
        const mat4 m = moved(worldMatrix(id), parallaxAt(id).shift);
        const vec2 scale{length(m.cols[0].xyz()), length(m.cols[1].xyz())};
        const vec2 center{m.cols[3].x + w.offset.x * scale.x, m.cols[3].y + w.offset.y * scale.y};
        const vec2 half{w.size.x * scale.x * 0.5f, w.size.y * scale.y * 0.5f};
        render::Water2DDraw d;
        d.rect = {center.x - half.x, center.y - half.y, center.x + half.x, center.y + half.y};
        const float depth = half.y * 2.0f;
        d.band = w.fade > 0.0f ? std::min(depth, 1.0f / w.fade) : depth; // past it the reflection has faded out
        d.tint = {srgbToLinear(w.tint.x), srgbToLinear(w.tint.y), srgbToLinear(w.tint.z), std::clamp(w.tint.w, 0.0f, 1.0f)};
        d.strength = std::clamp(w.strength, 0.0f, 1.0f);
        d.fade = std::max(0.0f, w.fade);
        d.rippleAmplitude = std::max(0.0f, w.rippleAmplitude);
        d.rippleWavelength = std::max(0.01f, w.rippleWavelength);
        d.rippleSpeed = w.rippleSpeed;
        d.order = drawOrder(out.sortingLayers, w.sortingLayer, w.order, 0.0f).order;
        d.reflectFromOrder = drawOrder(out.sortingLayers, w.sortingLayer, w.reflectFromOrder, 0.0f).order;
        d.ellipse = w.shape == Water2DShape::Ellipse;
        out.water2D.push_back(d);
        if (tileView && d.rect.x <= tileView->z && d.rect.z >= tileView->x && d.rect.y <= tileView->w &&
            d.rect.w >= tileView->y) { // visible: the band above it too
            extended = {std::min(extended.x, d.rect.x), std::min(extended.y, d.rect.w),
                        std::max(extended.z, d.rect.z), std::max(extended.w, d.rect.w + d.band)};
        }
    }
    if (tileView) tileView = &extended;
    // An object's own values for its material's shader (D-354).
    const auto ownValues = [&](EntityId id) -> std::shared_ptr<const std::vector<render::MaterialSetting>> {
        const MaterialValues* v = get<MaterialValues>(id);
        if (!v || !v->enabled || v->values.empty()) return nullptr;
        auto own = std::make_shared<std::vector<render::MaterialSetting>>();
        for (const MaterialValue& m : v->values) own->push_back({m.name, m.value, {}});
        return own;
    };
    bool haveSun = false;
    bool haveAmbient = false;
    bool haveCamera3D = false;
    const EntityId shown = m_cameraEffects.shot.on && exists(m_cameraEffects.shot.to) ? m_cameraEffects.shot.to : kNoEntity; // D-365
    for (const EntityId id : all()) {
        if (!isActiveInHierarchy(id)) continue;
        // What it adds to the world, if there's to be a line around it (D-471).
        const bool lined = !out.outline.objects.empty() && std::ranges::binary_search(out.outline.objects, id.bits());
        const auto line = [lined](std::vector<render::OutlineDraw::Range>& ranges, usize from, usize to) {
            if (lined && to > from) ranges.push_back({static_cast<u32>(from), static_cast<u32>(to - from)});
        };
        const usize drawsBefore = out.draws.size(), clothsBefore = out.cloths.size();
        usize spritesBefore = out.sprites.size();
        const ParallaxDraw layered = parallaxAt(id);
        const SpriteRenderer* sprite = get<SpriteRenderer>(id);
        if (sprite && sprite->enabled && textures) {
            const SpriteRenderer& s = *sprite;
            const render::CachedTexture* tex = textures->get(s.texture);
            const SpriteSkin* skin = get<SpriteSkin>(id);
            if (skin && !skin->enabled) skin = nullptr;
            if (tex && !tex->failed) {
                const mat4 w = moved(worldMatrix(id), layered.shift);
                const SpritePlacement at = placeSprite(s, *tex, w);
                const render::GpuMaterial* look = materials && !s.material.empty() ? materials->get(s.material) : nullptr;
                if (look && !look->shaderFor(render::ShaderUse::Sprite)) look = nullptr;
                const auto own = look ? ownValues(id) : nullptr;
                const float around = look && s.pixelsPerUnit > 0.0f ? 2.0f * look->shader->asset.margin / s.pixelsPerUnit : 0.0f; // it draws there too
                vec2 seen = at.size + vec2{length(w.cols[0].xyz()), length(w.cols[1].xyz())} * around, middle = at.center;
                const vec2 scale{length(w.cols[0].xyz()), length(w.cols[1].xyz())};
                if (skin && !skinReady(*skin)) skin = nullptr;
                const bool parts = skin && !skin->slots.empty(); // the picture is only where they come from (D-378)
                if (skin) { // as far as its bones take it
                    const std::optional<vec4> b = skinBounds(*skin);
                    const vec4 far = b.value_or(vec4{});
                    const vec2 mid{(far.x + far.z) * 0.5f * scale.x * (s.flipX ? -1.0f : 1.0f), (far.y + far.w) * 0.5f * scale.y};
                    const float c = std::cos(at.rotation), sn = std::sin(at.rotation);
                    middle = at.center + vec2{mid.x * c - mid.y * sn, mid.x * sn + mid.y * c};
                    seen = vec2{(far.z - far.x) * scale.x, (far.w - far.y) * scale.y} + scale * around;
                }
                const float reach = length(seen) * 0.5f; // however it's turned
                const vec4 box{middle.x - reach, middle.y - reach, middle.x + reach, middle.y + reach};
                eachParallaxCopy(layered.period, box, tileView, [&](vec2 copy) {
                    if (tileView && !rectInView(middle + copy, seen, at.rotation, *tileView)) return;
                    render::SpriteDraw d;
                    d.texture = tex->texture;
                    d.filter = tex->filter;
                    d.center = at.center + copy;
                    d.depth = w.cols[3].z;
                    d.size = {at.size.x * (s.flipX ? -1.0f : 1.0f), at.size.y};
                    d.rotation = at.rotation;
                    d.uvRect = tex->inTexture(at.uv);
                    const float k = std::max(0.0f, s.brightness);
                    d.color = {srgbToLinear(s.color.x) * k, srgbToLinear(s.color.y) * k, srgbToLinear(s.color.z) * k,
                               s.color.w};
                    const DrawOrder drawn = drawOrder(out.sortingLayers, s.sortingLayer, s.order,
                                                      w.cols[3].y + copy.y + s.ySortOffset * length(w.cols[1].xyz()));
                    d.order = drawn.order;
                    d.sortY = drawn.sortY;
                    d.blend = s.blend;
                    d.emissive = std::clamp(s.emissive, 0.0f, 1.0f);
                    if (!s.normalMap.empty()) // D-278: laid out as the texture is
                        if (const render::CachedTexture* n = textures->get(s.normalMap); n && !n->failed) d.normalMap = n->texture, d.normalRegion = tex->region;
                    d.material = look;
                    d.values = own;
                    d.only2D = s.in3D != Sprite3D::Unlit;
                    // Bent by its bones (D-299): its mesh's triangles, where they are now.
                    std::vector<SkinMesh> meshes;
                    if (skin) {
                        const vec2 frame{scale.x > 0.0f ? at.size.x / scale.x : 0.0f, scale.y > 0.0f ? at.size.y / scale.y : 0.0f};
                        meshes = skinMeshes(*skin, d.center, scale, s.flipX, at.rotation, d.uvRect, frame);
                        if (parts) d.center = middle + copy, d.size = seen;
                    }
                    // Ghosts (D-285): where it was, fading, drawn first so they're behind it.
                    if (const Rewind* rw = get<Rewind>(id); rw && rw->ghosts > 0)
                        for (const RewindGhost& g : rewindGhosts(*rw, w.cols[3].xyz())) {
                            render::SpriteDraw ghost = d;
                            ghost.mesh = nullptr; // as it rests
                            ghost.center += vec2{g.offset.x, g.offset.y};
                            ghost.rotation = g.angle;
                            ghost.color.w *= g.alpha;
                            if (!parts) {
                                out.sprites.push_back(ghost);
                                continue;
                            }
                            for (const SkinMesh& run : meshes) { // its parts as they are now
                                auto trail = std::make_shared<render::SpriteMesh>(run.mesh);
                                for (vec2& corner : trail->corners) corner += vec2{g.offset.x, g.offset.y};
                                ghost.mesh = std::move(trail);
                                ghost.blend = run.additive ? render::SpriteBlend::Additive : s.blend;
                                out.sprites.push_back(ghost);
                            }
                        }
                    if (!skin) out.sprites.push_back(d);
                    for (SkinMesh& run : meshes) {
                        d.mesh = std::make_shared<render::SpriteMesh>(std::move(run.mesh));
                        d.blend = run.additive ? render::SpriteBlend::Additive : s.blend;
                        out.sprites.push_back(d);
                    }
                });
                if (s.in3D != Sprite3D::Unlit && !parts) { // in 3D, a quad in the light (D-280)
                    render::DrawItem q;
                    q.mesh = render::MeshId::Quad;
                    q.model = spriteModel3D(s, *tex, w, s.in3D == Sprite3D::FacingCamera);
                    q.sprite = tex->texture;
                    if (!s.normalMap.empty())
                        if (const render::CachedTexture* n = textures->get(s.normalMap); n && !n->failed) q.spriteNormal = n->texture, q.normalRegion = tex->region;
                    q.uvRect = tex->inTexture(at.uv);
                    q.pixelated = tex->filter == render::SpriteFilter::Nearest;
                    q.faceCamera = s.in3D == Sprite3D::FacingCamera;
                    const float k = std::max(0.0f, s.brightness);
                    q.tint = vec3{srgbToLinear(s.color.x), srgbToLinear(s.color.y), srgbToLinear(s.color.z)} * k;
                    q.boxMin = {-0.5f, -0.5f, 0.0f};
                    q.boxMax = {0.5f, 0.5f, 0.0f};
                    q.id = drawId(id, 0xFFFFu); // apart from a mesh on the same object
                    q.decals = false;
                    out.draws.push_back(q);
                }
            }
        }
        if (const Shape2D* s = get<Shape2D>(id); s && s->enabled && !s->hole && textures) appendShape(out, *this, id, *s, *textures, moved(worldMatrix(id), layered.shift), layered.period, tileView);
        line(out.outline.sprites, spritesBefore, out.sprites.size());
        if (const ParticleEmitter2D* e = get<ParticleEmitter2D>(id);
            e && e->enabled && textures && !e->state.particles.empty()) {
            const render::CachedTexture* tex = e->texture.empty() ? textures->white() : textures->get(e->texture);
            if (tex && !tex->failed) appendParticles(out, *e, *tex, worldMatrix(id), layered.shift, tileView);
        }
        spritesBefore = out.sprites.size(); // not around each particle
        if (const MeshRenderer* mr = get<MeshRenderer>(id); mr && mr->enabled) {
            const render::GpuMaterial* shared = materials && !mr->materialAsset.empty() ? materials->get(mr->materialAsset) : nullptr;
            const auto own = shared && shared->shaderFor(render::ShaderUse::Mesh) ? ownValues(id) : nullptr;
            const usize firstDraw = out.draws.size();
            const Breakable* broken = get<Breakable>(id);
            if (broken && broken->broken && broken->fracture && broken->state.size() == broken->fracture->pieces.size()) { // its pieces (D-293)
                for (usize k = 0; k < broken->state.size(); ++k) {
                    render::DrawItem d{render::MeshId::None, nullptr, broken->state[k].place, mr->material, shared, vec3{1, 1, 1}, mr->castShadows};
                    d.shape = &broken->fracture->pieces[k].mesh;
                    d.shapeKey = reinterpret_cast<u64>(broken->fracture.get()) * 131u + k;
                    d.id = drawId(id, static_cast<u32>(k + 1));
                    out.draws.push_back(d);
                }
            } else if (mr->model.empty()) {
                out.draws.push_back({mr->mesh, nullptr, worldMatrix(id), mr->material, shared, vec3{1, 1, 1}, mr->castShadows});
                out.draws.back().id = drawId(id, 0);
            } else if (models) {
                const Animator3D* animator = get<Animator3D>(id);
                const render::CachedModel* model = animator ? models->animated(mr->model, clothes.contains(id) ? clothes.at(id) : std::vector<std::string>{}) : models->get(mr->model, mr->part);
                i32 firstJoint = -1;
                vec3 boxMin, boxMax;
                if (animator && model && !model->failed && !model->joints.empty()) {
                    firstJoint = static_cast<i32>(out.joints.size());
                    if (animator->joints.size() == model->joints.size()) {
                        out.joints.insert(out.joints.end(), animator->joints.begin(), animator->joints.end());
                        boxMin = animator->boxMin;
                        boxMax = animator->boxMax;
                    } else { // not playing: at rest
                        const Rig rest{model->nodes, model->joints, {}};
                        const Skinning s = skinning(rest, nodePlaces(rest, restPose(rest)));
                        out.joints.insert(out.joints.end(), s.joints.begin(), s.joints.end());
                        boxMin = s.boxMin;
                        boxMax = s.boxMax;
                    }
                }
                const usize firstShape = out.shapes.size();
                if (model && !model->failed && !model->shapes.empty()) appendMorphs(out.shapes, *model, animator, get<MorphTargets>(id));
                if (model && !model->failed) {
                    const mat4 w = worldMatrix(id);
                    const vec3 tint = mr->material.baseColor;
                    for (const render::CachedModel::Part& part : model->parts) {
                        render::Material m = part.material;
                        m.baseColor = m.baseColor * tint;
                        const render::GpuMaterial* look =
                            shared && !shared->bare ? shared : materials ? materials->ofModel(mr->model, part.index, model->materials[part.index]) : nullptr;
                        if (look && shared && shared->bare) look = materials->styled(*look, *shared, std::format("{}#{}", mr->model, part.index)); // the model's own, with the style (D-355)
                        out.draws.push_back({render::MeshId::None, &part.mesh, w, m, look, shared && !shared->bare ? vec3{1, 1, 1} : tint, mr->castShadows, firstJoint, firstJoint >= 0 ? static_cast<u32>(model->joints.size()) : 0u, boxMin, boxMax});
                        out.draws.back().id = drawId(id, static_cast<u32>(&part - model->parts.data()));
                        if (part.morph && part.morph->shownBy(std::span(out.shapes).subspan(firstShape))) {
                            out.draws.back().morph = part.morph;
                            out.draws.back().firstShape = static_cast<u32>(firstShape);
                            out.draws.back().shapeCount = static_cast<u32>(out.shapes.size() - firstShape);
                        }
                    }
                    if (out.draws.size() > firstDraw) out.draws[firstDraw].parts = static_cast<u32>(out.draws.size() - firstDraw);
                    if (animator && animator->moments && animator->onlyClip >= 0 && firstJoint >= 0 && animator->moments->joints == model->joints.size())
                        for (usize i = firstDraw; i < out.draws.size(); ++i) out.draws[i].moments = animator->moments, out.draws[i].moment = animator->moments->at(animator->onlyPhase);
                    if (animator && m_world.count<Decal>() > 0) skins.emplace(id, Skin{model, firstJoint, firstDraw, out.draws.size(), animator->joints.size() == model->joints.size()});
                }
            }
            if (own)
                for (usize i = firstDraw; i < out.draws.size(); ++i) out.draws[i].values = own;
            if (!mr->decals)
                for (usize i = firstDraw; i < out.draws.size(); ++i) out.draws[i].decals = false;
        }
        if (const Terrain3D* t = get<Terrain3D>(id); t && t->enabled && materials && !t->asset.empty()) // D-367
            if (const render::CachedTerrain* ground = materials->terrains->get(id.bits(), t->asset, terrainShape(*t), terrainLook(*t)))
                appendTerrain(out, *ground, worldMatrix(id), t->castShadows, id);
        if (const Foliage* f = get<Foliage>(id); f && f->enabled && materials) // D-368
            if (const Terrain3D* t = get<Terrain3D>(id); t && t->enabled && !t->asset.empty())
                if (const render::GrownPlants* grown = materials->terrains->plants(id.bits(), t->asset, terrainShape(*t), plantRules(*f, *t), f->seed)) {
                    const auto linear = [](vec3 c) { return vec3{srgbToLinear(c.x), srgbToLinear(c.y), srgbToLinear(c.z)}; };
                    render::FoliageDraw d;
                    d.id = id.bits();
                    d.revision = grown->revision;
                    d.plants = grown->all;
                    d.model = worldMatrix(id);
                    d.wind = f->wind;
                    d.gusts = f->gusts;
                    float tall = 0.0f;
                    for (usize i = 0; i < std::min(f->kinds.size(), assets::kPlantKinds); ++i) {
                        const PlantKind& k = f->kinds[i];
                        render::FoliageDraw::Kind kind{.shape = k.shape == PlantLook::Flower ? render::PlantShape::Flower : render::PlantShape::Grass, .parts = {}, .color = linear(k.color), .tip = linear(k.tipColor)};
                        kind.variation = clamp(k.variation, 0.0f, 1.0f) * 0.5f;
                        kind.sway = std::max(k.sway, 0.0f);
                        kind.bend = clamp(k.bend, 0.0f, 1.0f);
                        kind.distance = std::max(k.distance, 1.0f);
                        kind.shadows = k.castShadows;
                        kind.leans = k.leans;
                        if (const render::CachedModel* model = models && !k.model.empty() ? models->get(k.model) : nullptr; model && !model->failed) {
                            kind.color = {1, 1, 1};
                            for (const render::CachedModel::Part& part : model->parts) kind.parts.push_back({&part.mesh, materials->ofModel(k.model, part.index, model->materials[part.index]), part.material});
                        }
                        float top = 1.0f; // the shapes are one unit high
                        if (!kind.parts.empty()) top = 0.0f;
                        for (const auto& p : kind.parts) top = std::max({top, length(p.mesh->boundsMax), length(p.mesh->boundsMin)}); // it may lean
                        if (kind.shadows) tall = std::max(tall, top * k.size * (1.0f + k.variation));
                        d.kinds.push_back(std::move(kind));
                    }
                    d.boxMin = {-t->size.x * 0.5f, -t->depth, -t->size.y * 0.5f};
                    d.boxMax = {t->size.x * 0.5f, t->height + tall, t->size.y * 0.5f};
                    out.foliage.push_back(std::move(d));
                }
        // What plants bend away from: characters, and bodies that move (D-368).
        if (const Collider3D* c = get<Collider3D>(id); c && c->enabled && !c->sensor) {
            const RigidBody3D* body = get<RigidBody3D>(id);
            if (get<CharacterController3D>(id) || (body && body->type != physics::BodyType::Static)) {
                const mat4 w = worldMatrix(id);
                const float scale = std::max(length(w.cols[0].xyz()), length(w.cols[2].xyz()));
                const float wide = c->shape == ColliderShape3D::Sphere || c->shape == ColliderShape3D::Capsule ? c->radius : std::max(c->size.x, c->size.z) * 0.5f;
                out.pushers.push_back(vec4(transformPoint(w, c->offset), wide * scale));
            }
        }
        if (const Decal* d = get<Decal>(id); d && d->enabled && d->color.w > 0.0f) { // D-360
            render::DecalDraw draw{.box = worldMatrix(id) * scaling(max(d->size, vec3(0.001f))), .color = {srgbToLinear(d->color.x), srgbToLinear(d->color.y), srgbToLinear(d->color.z)},
                                   .opacity = clamp(d->color.w, 0.0f, 1.0f), .cover = clamp(d->cover, 0.0f, 1.0f), .minCosine = std::cos(radians(clamp(d->maxAngle, 1.0f, 89.0f))),
                                   .fadeDistance = std::max(d->fadeDistance, 0.0f), .order = d->order};
            if (const render::GpuMaterial* m = materials && !d->material.empty() ? materials->get(d->material) : nullptr) {
                draw.picture = m->baseColor;
                draw.normal = m->normal;
                draw.color = draw.color * m->asset.baseColor;
                draw.opacity *= m->asset.opacity;
                draw.metallic = m->asset.metallic;
                draw.roughness = m->asset.roughness;
                draw.normalStrength = m->asset.normalStrength;
                draw.glow = m->asset.emissive * m->asset.emissiveStrength;
            }
            if (const OnSkin on = d->onCharacter ? onSkin(*this, id) : OnSkin{}; exists(on.character)) {
                draw.at = draw.box.cols[3].xyz();
                worn.push_back({on, id, std::move(draw)});
            } else {
                out.decals.push_back(draw);
            }
        }
        const Tilemap* tilemap = get<Tilemap>(id);
        if (tilemap && tilemap->enabled && textures) {
            const Tilemap& tm = *tilemap;
            const mat4 w = moved(worldMatrix(id), layered.shift);
            const vec2 scale{length(w.cols[0].xyz()), length(w.cols[1].xyz())};
            const vec3 origin = w.cols[3].xyz();
            vec4 box{};
            if (vec4 b; (layered.period.x > 0.0f || layered.period.y > 0.0f) && tileExtent(tm, b))
                box = {origin.x + b.x * scale.x, origin.y + b.y * scale.y, origin.x + b.z * scale.x, origin.y + b.w * scale.y};
            eachParallaxCopy(layered.period, box, tileView, [&](vec2 copy) {
                appendTiles(out, tm, *textures, {origin.x + copy.x, origin.y + copy.y, origin.z}, scale, tileView);
            });
        }
        // The ambient light comes from the 2D game camera (the first one, as in mainCamera2D), so the Scene
        // view shows the same night.
        if (const CameraComponent* cam = get<CameraComponent>(id);
            !haveAmbient && cam && cam->enabled && cam->drawsInto.empty() && cam->mode == CameraComponent::Mode::Orthographic2D) {
            out.ambient2D = {srgbToLinear(cam->ambientColor.x), srgbToLinear(cam->ambientColor.y),
                             srgbToLinear(cam->ambientColor.z)};
            out.bloomStrength = std::max(0.0f, cam->bloomStrength);
            out.bloomSpread = cam->bloomSpread;
            haveAmbient = true;
        }
        // The 3D view's bloom: its game camera's (the chosen one, else the first), so the Scene view shows it too.
        if (const CameraComponent* cam = get<CameraComponent>(id); cam && (cam->enabled || id == shown) && cam->drawsInto.empty() && cam->mode != CameraComponent::Mode::Orthographic2D &&
                                                                   (!haveCamera3D || id == shown || (id == m_cameraEffects.main && shown == kNoEntity))) {
            out.bloomStrength3D = std::max(0.0f, cam->bloomStrength);
            out.bloomSpread3D = cam->bloomSpread;
            haveCamera3D = true;
        }
        if (const ParticleEmitter3D* e = get<ParticleEmitter3D>(id); e && e->enabled && e->started) { // D-287
            render::ParticleDraw3D p;
            p.id = id.bits();
            p.generation = e->generation;
            p.model = worldMatrix(id);
            p.maxParticles = static_cast<u32>(std::clamp(e->maxParticles, 1, 1 << 20));
            p.spawn = e->spawn;
            p.head = e->head;
            p.emitted = e->emitted;
            p.dt = e->dt;
            p.seed = e->seed;
            p.shape = static_cast<u32>(e->shape);
            p.spawnSize = e->spawnSize;
            p.lifetime = {std::max(0.01f, std::min(e->lifetime.x, e->lifetime.y)), std::max(0.01f, std::max(e->lifetime.x, e->lifetime.y))};
            p.speed = e->speed;
            p.direction = e->direction;
            p.spread = std::clamp(e->spread, 0.0f, 180.0f);
            p.gravity = e->gravity;
            p.drag = std::max(e->drag, 0.0f);
            const auto linear = [](math::vec4 c) { return math::vec4{srgbToLinear(c.x), srgbToLinear(c.y), srgbToLinear(c.z), c.w}; };
            p.startColor = linear(e->startColor);
            p.endColor = linear(e->endColor);
            p.startSize = std::max(e->startSize, 0.0f);
            p.endSize = std::max(e->endSize, 0.0f);
            p.blend = e->blend;
            p.lit = e->lit;
            p.lamps = e->lamps;
            p.shadow = std::clamp(e->shadow, 0.0f, 1.0f);
            p.brightness = std::max(e->brightness, 0.0f);
            p.collide = e->collide;
            p.bounce = std::clamp(e->bounce, 0.0f, 1.0f);
            if (!e->texture.empty() && textures)
                if (const render::CachedTexture* t = textures->get(e->texture); t && !t->failed) p.texture = t->texture;
            out.particles3D.push_back(p);
        }
        if (const Cloth* c = get<Cloth>(id); c && c->enabled && (clothModeled(*c) || clothFits(*c))) { // D-292, D-462: as physics left it, or at rest
            render::ClothDraw d;
            d.id = id.bits();
            d.columns = c->columns;
            d.rows = c->rows;
            d.material = c->material;
            const render::GpuMaterial* own = materials && !c->materialAsset.empty() ? materials->get(c->materialAsset) : nullptr;
            const ClothSource from = clothModeled(*c) ? clothSource(*this, id, *c) : ClothSource{};
            d.mesh = c->mesh ? c->mesh : clothModeled(*c) && models && !from.model.empty() ? models->cloth(from.model, c->part, from.character != kNoEntity) : nullptr;
            if (d.mesh) {
                for (const render::ClothMesh::Look& look : d.mesh->looks)
                    d.looks.push_back(own ? own : materials && look.material < d.mesh->materials.size() ? materials->ofModel(from.model, look.material, d.mesh->materials[look.material]) : nullptr);
            } else {
                d.looks.push_back(own);
            }
            const usize count = d.mesh ? d.mesh->rest.size() : usize{c->columns} * c->rows;
            if (c->points.size() == count) {
                d.points = c->points;
            } else if (d.mesh) {
                const Animator3D* a = from.character != kNoEntity ? get<Animator3D>(from.character) : nullptr;
                d.points = clothWorn(*d.mesh, a && a->joints.size() == d.mesh->restJoints.size() ? a->joints : d.mesh->restJoints);
                const mat4 w = worldMatrix(from.character != kNoEntity ? from.character : id);
                for (vec3& p : d.points) p = math::transformPoint(w, p);
            } else {
                const mat4 w = worldMatrix(id);
                d.points.reserve(count);
                for (u32 j = 0; j < c->rows; ++j)
                    for (u32 i = 0; i < c->columns; ++i) d.points.push_back(math::transformPoint(w, clothRestPoint(*c, i, j)));
            }
            if (d.mesh || !clothModeled(*c)) out.cloths.push_back(std::move(d));
        }
        if (const Water3D* w = get<Water3D>(id); w && w->enabled) { // D-294: its surface, at rest until it's moved
            const u32 n = std::clamp(w->resolution, 8u, 256u);
            const bool moving = w->grid == n && w->heights.size() == usize{n} * n;
            const vec3 middle = worldMatrix(id).cols[3].xyz();
            const vec2 size{std::max(w->size.x, 0.1f), std::max(w->size.y, 0.1f)};
            render::ClothDraw d;
            d.id = id.bits() ^ 0x5741u;
            d.columns = n;
            d.rows = n;
            d.material = w->material;
            d.castsShadow = false;
            d.opacity = std::clamp(w->opacity, 0.0f, 1.0f);
            if (w->foam > 0.0f) {
                d.foam = std::clamp(w->foam, 0.0f, 1.0f);
                d.foamWidth = std::max(w->foamWidth, 0.01f);
                foamAlong(id, *w, n, d.foamAt);
            }
            d.points.reserve(usize{n} * n);
            // Rows from the far side (-Z) to the near, as a cloth's from its top: its front faces up.
            for (u32 j = 0; j < n; ++j)
                for (u32 i = 0; i < n; ++i)
                    d.points.push_back({middle.x + (static_cast<float>(i) / static_cast<float>(n - 1) - 0.5f) * size.x,
                                        middle.y + (moving ? w->heights[usize{j} * n + i] : 0.0f),
                                        middle.z + (static_cast<float>(j) / static_cast<float>(n - 1) - 0.5f) * size.y});
            out.cloths.push_back(std::move(d));
        }
        if (const Fluid* f = get<Fluid>(id); f && f->enabled && f->started) { // D-294
            const mat4 w = worldMatrix(id);
            const vec3 at = w.cols[3].xyz();
            render::FluidDraw d;
            d.id = id.bits();
            d.generation = f->generation;
            d.low = {at.x - f->basin.x * 0.5f, at.y, at.z - f->basin.z * 0.5f};
            d.high = {at.x + f->basin.x * 0.5f, at.y + std::max(f->basin.y, f->spout.y + 0.2f), at.z + f->basin.z * 0.5f};
            d.rim = at.y + f->basin.y;
            d.spout = transformPoint(w, f->spout);
            d.velocity = transformDir(w, f->pourVelocity);
            d.spoutRadius = std::max(f->spoutRadius, 0.0f);
            d.maxParticles = std::clamp<u32>(f->maxParticles, 64u, 200000u);
            d.active = f->active;
            d.emit = f->emit;
            d.radius = std::clamp(f->particleSize, 0.005f, 0.2f);
            d.dt = f->dt;
            d.color = {srgbToLinear(f->color.x), srgbToLinear(f->color.y), srgbToLinear(f->color.z)};
            if (f->colliders) fluidSolids(id, d);
            out.fluids.push_back(std::move(d));
        }
        if (const PixelWorld* p = get<PixelWorld>(id); p && p->enabled && !p->cells.empty()) {
            const mat4 w = worldMatrix(id);
            render::PixelWorldDraw d;
            d.id = id.bits();
            d.generation = p->generation;
            d.width = p->width;
            d.height = p->height;
            d.pixels = p->pixels.data();
            d.chunkCounts = p->drawn.data();
            d.size = {static_cast<float>(p->width) * p->cellSize * length(w.cols[0].xyz()), static_cast<float>(p->height) * p->cellSize * length(w.cols[1].xyz())};
            d.center = vec2{w.cols[3].x, w.cols[3].y} + d.size * 0.5f;
            d.order = drawOrder(out.sortingLayers, {}, p->order, 0.0f).order; // the default sorting layer
            out.pixelWorlds.push_back(d);
        }
        if (const Hair* h = get<Hair>(id); h && h->enabled && h->strands > 0) {
            const auto linear = [](vec3 c) { return vec3{srgbToLinear(c.x), srgbToLinear(c.y), srgbToLinear(c.z)}; };
            render::HairDraw d;
            d.id = id.bits();
            d.generation = h->generation;
            d.model = worldMatrix(id);
            d.strands = std::clamp<u32>(h->strands, 1u, 100000u);
            d.points = std::clamp<u32>(h->points, 3u, 32u);
            d.length = std::max(h->length, 0.001f);
            d.scalpRadius = std::max(h->scalpRadius, 0.001f);
            d.reach = clamp(h->coverage, -1.0f, 1.0f);
            d.stiffness = clamp(h->stiffness, 0.0f, 1.0f);
            d.width = std::max(h->width, 0.0001f);
            d.curl = clamp(h->curl, 0.0f, 1.0f);
            d.rootColor = linear(h->rootColor);
            d.tipColor = linear(h->tipColor);
            d.wind = h->wind;
            d.gusts = clamp(h->gusts, 0.0f, 1.0f);
            d.seed = h->seed;
            d.dt = h->dt;
            d.lamps = h->lamps;
            d.shadows = h->shadows;
            out.hair.push_back(d);
        }
        if (const Light2D* l = get<Light2D>(id); l && l->enabled && l->radius > 0.0f && l->intensity > 0.0f) {
            const mat4 w = moved(worldMatrix(id), layered.shift);
            const vec3 color{srgbToLinear(l->color.x), srgbToLinear(l->color.y), srgbToLinear(l->color.z)};
            // The radius grows with the object, by the larger of its scales, as a circle collider does (D-140).
            const float scale = std::max(length(w.cols[0].xyz()), length(w.cols[1].xyz()));
            render::Light2DDraw draw{{w.cols[3].x, w.cols[3].y}, l->radius * scale, l->falloff, color * l->intensity};
            draw.softness = std::clamp(l->softness, 0.0f, 1.0f);
            draw.shadowStrength = std::clamp(l->shadowStrength, 0.0f, 1.0f);
            draw.height = std::max(0.01f, l->height) * scale; // D-278
            if (l->angle < 360.0f) draw.halfAngle = radians(std::max(l->angle, 1.0f)) * 0.5f; // a cone (D-356)
            draw.direction = std::atan2(w.cols[0].y, w.cols[0].x);
            draw.edge = clamp(l->edge, 0.0f, 1.0f);
            if (!l->pattern.empty() && textures)
                if (const render::CachedTexture* t = textures->get(l->pattern); t && !t->failed) {
                    draw.pattern = t->texture;
                    draw.patternRect = t->inTexture({0, 0, 1, 1});
                }
            draw.beam = std::max(l->beam, 0.0f);
            draw.beamOrder = drawOrder(out.sortingLayers, l->beamLayer, l->beamOrder, 0.0f).order;
            // Shadows only for lights that can reach the view (D-141): a row costs CPU time.
            const bool reaches = !tileView || (draw.center.x + draw.radius >= tileView->x &&
                                               draw.center.x - draw.radius <= tileView->z &&
                                               draw.center.y + draw.radius >= tileView->y &&
                                               draw.center.y - draw.radius <= tileView->w);
            if (l->shadows && draw.shadowStrength > 0.0f && reaches) draw.shadowRow = 0; // numbered below
            out.lights2D.push_back(draw);
        }
        if (const Haze2D* h = get<Haze2D>(id); h && h->enabled && h->amount > 0.0f) { // D-356
            const mat4 w = worldMatrix(id);
            render::Haze2DDraw d;
            d.color = {srgbToLinear(h->color.x), srgbToLinear(h->color.y), srgbToLinear(h->color.z), clamp(h->amount, 0.0f, 1.0f)};
            d.bottom = w.cols[3].y;
            d.thins = std::max(h->thins, 0.0f) * length(w.cols[1].xyz());
            d.patches = clamp(h->patches, 0.0f, 1.0f);
            d.patchSize = std::max(h->patchSize, 0.1f);
            d.drift = h->drift;
            d.moved = {layered.shift.x, layered.shift.y};
            d.lit = clamp(h->lit, 0.0f, 1.0f);
            d.order = drawOrder(out.sortingLayers, h->sortingLayer, h->order, 0.0f).order;
            const i64 front = d.order;
            out.haze2D.push_back(d);
            if (h->everyLayer)
                for (const assets::SortingLayer& layer : out.sortingLayers)
                    if (const i64 behind = drawOrder(out.sortingLayers, layer.name, std::numeric_limits<i32>::max(), 0.0f).order; behind < front) {
                        d.order = behind;
                        out.haze2D.push_back(d);
                    }
        }
        const Light* light = get<Light>(id);
        if (light && light->enabled && light->kind != Light::Kind::Directional && light->intensity > 0.0f && light->range > 0.0f) {
            const mat4 w = worldMatrix(id);
            render::LocalLight l{.position = w.cols[3].xyz(), .range = light->range, .color = light->color * light->intensity,
                                 .shadows = light->shadows, .shadowStrength = clamp(light->shadowStrength, 0.0f, 1.0f), .shadowStart = light->shadowStart, .id = id.bits() + 1, .inFog = std::max(light->inFog, 0.0f)};
            if (light->kind == Light::Kind::Spot) {
                const float half = radians(std::clamp(light->spotAngle, 1.0f, 179.0f)) * 0.5f;
                l.direction = normalize(transformDir(w, {0.0f, 0.0f, -1.0f}));
                l.cosOuter = std::cos(half);
                l.cosInner = std::cos(half * (1.0f - std::clamp(light->spotSoftness, 0.0f, 1.0f)));
            }
            out.lights.push_back(l);
        }
        if (light && light->enabled && light->kind == Light::Kind::Directional && !haveSun) {
            const mat4 w = worldMatrix(id);
            out.sun.direction = normalize(transformDir(w, {0.0f, 0.0f, -1.0f}));
            out.sun.color = light->color;
            out.sun.intensity = light->intensity;
            out.sun.shadows = light->shadows;
            out.sun.shadowStrength = clamp(light->shadowStrength, 0.0f, 1.0f);
            out.sun.shadowDistance = std::max(light->shadowDistance, 1.0f);
            out.sun.cascades = static_cast<u32>(std::clamp(light->shadowCascades, 1, 4));
            out.sun.inFog = std::max(light->inFog, 0.0f);
            haveSun = true;
        }
        line(out.outline.sprites, spritesBefore, out.sprites.size());
        line(out.outline.draws, drawsBefore, out.draws.size());
        if (lined)
            for (usize i = clothsBefore; i < out.cloths.size(); ++i) out.outline.cloths.push_back(out.cloths[i].id);
    }
    // Each character's decals together, by their order; of too many the last ones (D-460).
    // Cells that are seen but not loaded (D-467). What's only a few pixels large is left out.
    if (!m_farCells.empty() && models) {
        vec3 eye{};
        float few = 0.0f; // units, one unit away
        if (const EntityId e = mainCamera(); e != kNoEntity)
            if (const CameraComponent* c = get<CameraComponent>(e); c && c->mode == CameraComponent::Mode::Perspective) eye = worldMatrix(e).cols[3].xyz(), few = 0.005f * std::tan(radians(clamp(c->fovYDegrees, 1.0f, 170.0f)) * 0.5f);
        for (const std::shared_ptr<const FarCell>& cell : m_farCells) {
            for (const FarCell::Model& m : cell->models) {
                const float away = length(m.place.cols[3].xyz() - eye);
                const MeshRenderer& mr = m.look;
                const render::GpuMaterial* shared = materials && !mr.materialAsset.empty() ? materials->get(mr.materialAsset) : nullptr;
                const usize first = out.draws.size();
                if (mr.model.empty()) {
                    if (m.scale * 1.8f < few * away) continue;
                    out.draws.push_back({mr.mesh, nullptr, m.place, mr.material, shared, vec3{1, 1, 1}, mr.castShadows});
                    out.draws.back().id = drawId(m.id, 0);
                } else if (const render::CachedModel* model = models->get(mr.model, mr.part); model && !model->failed) {
                    vec3 low{1e9f, 1e9f, 1e9f}, high = -low;
                    for (const render::CachedModel::Part& part : model->parts) low = min(low, part.mesh.boundsMin), high = max(high, part.mesh.boundsMax);
                    if (model->parts.empty() || length(high - low) * m.scale < few * away) continue;
                    for (const render::CachedModel::Part& part : model->parts) {
                        render::Material own = part.material;
                        own.baseColor = own.baseColor * mr.material.baseColor;
                        const render::GpuMaterial* look = shared && !shared->bare ? shared : materials ? materials->ofModel(mr.model, part.index, model->materials[part.index]) : nullptr;
                        if (look && shared && shared->bare) look = materials->styled(*look, *shared, std::format("{}#{}", mr.model, part.index));
                        out.draws.push_back({render::MeshId::None, &part.mesh, m.place, own, look, shared && !shared->bare ? vec3{1, 1, 1} : mr.material.baseColor, mr.castShadows});
                        out.draws.back().id = drawId(m.id, static_cast<u32>(&part - model->parts.data()));
                    }
                    out.draws[first].parts = static_cast<u32>(out.draws.size() - first);
                }
                if (!mr.decals)
                    for (usize i = first; i < out.draws.size(); ++i) out.draws[i].decals = false;
            }
            for (const FarCell::Ground& g : cell->grounds)
                if (const render::CachedTerrain* ground = materials ? materials->terrains->get(g.id.bits(), g.look.asset, terrainShape(g.look), terrainLook(g.look)) : nullptr)
                    appendTerrain(out, *ground, g.place, g.look.castShadows, g.id);
        }
    }
    std::ranges::stable_sort(worn, {}, [](const Own& o) { return std::pair(o.on.character.bits(), o.draw.order); });
    for (auto from = worn.begin(); from != worn.end();) {
        const auto to = std::find_if(from, worn.end(), [&](const Own& o) { return o.on.character != from->on.character; });
        if (const auto at = skins.find(from->on.character); at != skins.end()) {
            const Skin& skin = at->second;
            const auto count = static_cast<u32>(std::min<std::ptrdiff_t>(to - from, render::kMostOwnDecals));
            const auto first = static_cast<u32>(out.ownDecals.size());
            for (auto it = to - count; it != to; ++it) {
                if (skin.firstJoint < 0) { // nothing of it bends
                    out.decals.push_back(it->draw);
                    continue;
                }
                const Decal& d = *get<Decal>(it->id);
                const mat4 place = skin.playing && d.stuckTo == it->on.character && std::memcmp(&d.stuckFrom, &it->on.from, sizeof(mat4)) == 0
                                       ? d.stuckAt
                                       : placeOnSkin(*this, it->id, it->on, skin.model->nodes, skin.model->joints, std::span<const mat4>(out.joints).subspan(static_cast<usize>(skin.firstJoint), skin.model->joints.size()));
                it->draw.box = place * scaling(max(d.size, vec3(0.001f)));
                out.ownDecals.push_back(it->draw);
            }
            for (usize i = skin.firstDraw; skin.firstJoint >= 0 && i < skin.lastDraw; ++i) {
                out.draws[i].firstDecal = first;
                out.draws[i].decalCount = count;
            }
        }
        from = to;
    }
    if (!haveSun) out.sun.intensity = 0.0f;

    // The sky and the fog of the 3D view.
    static const render::RenderWorld plain;
    out.environment = plain.environment;
    out.skyAmbient = plain.skyAmbient;
    out.groundAmbient = plain.groundAmbient;
    for (const EntityId id : all()) {
        const Environment3D* e = get<Environment3D>(id);
        if (!e || !e->enabled || !isActiveInHierarchy(id)) continue;
        const auto linear = [](vec3 c) { return vec3{srgbToLinear(c.x), srgbToLinear(c.y), srgbToLinear(c.z)}; };
        out.environment = {.skyTop = linear(e->skyTop), .skyHorizon = linear(e->skyHorizon), .skyGround = linear(e->skyGround),
                           .clouds = clamp(e->clouds, 0.0f, 1.0f), .cloudColor = linear(e->cloudColor), .cloudSpeed = e->cloudSpeed,
                           .fogColor = linear(e->fogColor), .fogDensity = std::max(e->fogDensity, 0.0f), .fogStart = std::max(e->fogStart, 0.0f),
                           .fogFloor = e->fogFloor, .fogFalloff = std::max(e->fogFalloff, 0.0f), .sunGlow = std::max(e->sunGlow, 0.0f),
                           .sunShafts = std::max(e->sunShafts, 0.0f), .fogLight = std::max(e->fogLight, 0.0f), .fogLightRange = std::max(e->fogLightRange, 1.0f),
                           .fogPatches = clamp(e->fogPatches, 0.0f, 1.0f), .fogPatchSize = std::max(e->fogPatchSize, 0.01f), .fogDrift = e->fogDrift,
                           .fogOnEffects = e->fogOnEffects};
        if (materials && !e->skyPicture.empty()) out.environment.picture = materials->skies.get(e->skyPicture);
        out.environment.pictureTurn = radians(e->pictureTurn);
        out.environment.pictureStrength = std::max(e->pictureStrength, 0.0f);
        out.environment.pictureLight = std::max(e->ambientStrength, 0.0f);
        out.skyAmbient = linear(e->ambientSky) * std::max(e->ambientStrength, 0.0f);
        out.groundAmbient = linear(e->ambientGround) * std::max(e->ambientStrength, 0.0f);
        break;
    }

    for (const EntityId id : all()) // D-369
        if (const Weather* w = get<Weather>(id); w && w->enabled && isActiveInHierarchy(id)) {
            applyWeather(*w, out);
            if (haveAmbient) applyWeather2D(*w, out, tileView); // a 2D scene (D-447)
            break;
        }

    out.globalLight = {};
    for (const EntityId id : all()) {
        const GlobalIllumination* g = get<GlobalIllumination>(id);
        if (!g || !g->enabled || !isActiveInHierarchy(id)) continue;
        const mat4 w = worldMatrix(id);
        const vec3 scale{length(w.cols[0].xyz()), length(w.cols[1].xyz()), length(w.cols[2].xyz())};
        out.globalLight = {.enabled = true, .center = w.cols[3].xyz(), .size = max(g->size * scale, vec3(0.1f)), .spacing = clamp(g->spacing, 0.25f, 8.0f),
                           .intensity = std::max(g->intensity, 0.0f)};
        break;
    }

    for (const EntityId id : all()) {
        const ReflectionProbe* r = get<ReflectionProbe>(id);
        if (!r || !r->enabled || !isActiveInHierarchy(id)) continue;
        const mat4 w = worldMatrix(id);
        const vec3 scale{length(w.cols[0].xyz()), length(w.cols[1].xyz()), length(w.cols[2].xyz())};
        out.reflectionProbes.push_back({.id = drawId(id, 0), .center = w.cols[3].xyz(), .half = max(r->size * scale, vec3(0.1f)) * 0.5f, .rotation = worldRotation(id),
                                        .blend = std::max(r->blend, 0.0f), .strength = std::max(r->strength, 0.0f), .always = r->always});
    }

    out.post = {};
    out.farPictures = 0.0f;
    for (const EntityId id : all()) {
        const PostProcessing3D* p = get<PostProcessing3D>(id);
        if (!p || !p->enabled || !isActiveInHierarchy(id)) continue;
        out.post = {.exposure = clamp(p->exposure, -10.0f, 10.0f), .autoExposure = p->autoExposure, .autoRange = clamp(p->autoRange, 0.0f, 10.0f), .autoSpeed = std::max(p->autoSpeed, 0.0f),
                    .contrast = clamp(p->contrast, 0.0f, 2.0f), .saturation = clamp(p->saturation, 0.0f, 2.0f), .temperature = clamp(p->temperature, -1.0f, 1.0f),
                    .tint = clamp(p->tint, -1.0f, 1.0f), .filter = {srgbToLinear(p->filter.x), srgbToLinear(p->filter.y), srgbToLinear(p->filter.z)},
                    .occlusion = clamp(p->ambientOcclusion, 0.0f, 4.0f), .occlusionRadius = clamp(p->occlusionRadius, 0.01f, 20.0f), .reflections = clamp(p->screenReflections, 0.0f, 1.0f), .tracedReflections = clamp(p->tracedReflections, 0.0f, 1.0f), .temporal = p->temporalSmoothing,
                    .scale = clamp(p->renderScale, 0.5f, 1.0f), .sharpness = clamp(p->sharpness, 0.0f, 1.0f),
                    .frameRate = std::max(p->targetFps, 0.0f), .smallest = clamp(p->smallestSize, 0.5f, 1.0f),
                    .blur = clamp(p->depthOfField, 0.0f, 4.0f), .focusDistance = std::max(p->focusDistance, 0.0f), .focusRange = std::max(p->focusRange, 0.0f),
                    .motionBlur = accessibility().reduceMotion ? 0.0f : clamp(p->motionBlur, 0.0f, 2.0f),
                    .curve = p->toneCurve, .vignette = clamp(p->vignette, 0.0f, 1.0f), .vignetteSoftness = clamp(p->vignetteSoftness, 0.05f, 1.0f),
                    .vignetteColor = {srgbToLinear(p->vignetteColor.x), srgbToLinear(p->vignetteColor.y), srgbToLinear(p->vignetteColor.z)},
                    .grain = clamp(p->grain, 0.0f, 1.0f), .fringes = clamp(p->fringes, 0.0f, 2.0f)};
        out.farPictures = clamp(p->farPictures, 0.0f, 64.0f); // D-464
        // The look's strip: as many squares side by side as each is high (D-353). Another shape isn't one.
        const auto strip = [&](const std::string& path, float amount) -> render::PostProcess::FadingLook {
            const render::CachedTexture* t = textures && !path.empty() && amount > 0.0f ? textures->get(path) : nullptr;
            if (!t || t->failed || t->height < 2 || t->height > assets::kLargestLook || t->width != t->height * t->height) return {};
            return {t->texture, {t->region.x, t->region.y}, t->height, amount};
        };
        const float all = clamp(p->lookAmount, 0.0f, 1.0f);
        const auto& fades = p->looks.shown;
        const render::PostProcess::FadingLook look = !p->looks.began ? strip(p->look, all) : !fades.empty() ? strip(fades.back().look, fades.back().now * all) : render::PostProcess::FadingLook{};
        if (look.size > 0) {
            out.post.look = look.texture;
            out.post.lookAt = look.at;
            out.post.lookSize = look.size;
            out.post.lookAmount = look.amount;
        }
        if (p->looks.began)
            for (usize i = 0; i + 1 < fades.size() && i < out.post.fading.size(); ++i) out.post.fading[i] = strip(fades[i].look, fades[i].now * all);
        break;
    }

    // 2D global illumination (D-297): its settings, and the shadow casters as fans of triangles, which the renderer
    // fills by counting (odd: inside), so that any outline, however hollow, comes out right.
    out.globalLight2D = {};
    for (const EntityId id : all()) {
        const GlobalIllumination2D* g = get<GlobalIllumination2D>(id);
        if (!g || !g->enabled || !isActiveInHierarchy(id)) continue;
        out.globalLight2D = {.enabled = true, .intensity = std::max(g->intensity, 0.0f), .bounce = clamp(g->bounce, 0.0f, 1.0f)};
        break;
    }
    if (out.globalLight2D.enabled)
        for (const ShadowOutline& o : gatherShadowCasters(*this))
            for (usize i = 1; i + 1 < o.points.size(); ++i) out.occluders2D.insert(out.occluders2D.end(), {o.points[0], o.points[i], o.points[i + 1]});

    // 2D shadows (D-141): one row per light that has them, from every caster in the scene.
    if (std::any_of(out.lights2D.begin(), out.lights2D.end(), [](const auto& l) { return l.shadowRow >= 0; })) {
        const std::vector<ShadowOutline> casters = gatherShadowCasters(*this);
        i32 rows = 0;
        for (render::Light2DDraw& l : out.lights2D) {
            if (l.shadowRow < 0) continue;
            l.shadowRow = rows++;
            out.shadowMap2D.resize(static_cast<usize>(rows) * render::kShadowDirections);
            buildShadowRow(l.center, l.radius, casters,
                           std::span(out.shadowMap2D).subspan(static_cast<usize>(l.shadowRow) * render::kShadowDirections,
                                                              render::kShadowDirections));
        }
    }
}

namespace {
// The camera a timeline shows, or is on the way to; kNoEntity: the game's own.
EntityId shotCamera(const Scene& scene) {
    const Scene::CameraEffects::Shot& shot = scene.cameraEffects().shot;
    return shot.on && scene.exists(shot.to) && scene.has<CameraComponent>(shot.to) ? shot.to : kNoEntity;
}
} // namespace

EntityId Scene::mainCamera() const {
    if (const EntityId shown = shotCamera(*this); shown != kNoEntity) return shown;
    const auto usable = [this](EntityId id) {
        const CameraComponent* cam = exists(id) ? get<CameraComponent>(id) : nullptr;
        return cam && cam->enabled && cam->drawsInto.empty() && isActiveInHierarchy(id);
    };
    if (usable(m_cameraEffects.main)) return m_cameraEffects.main;
    for (const EntityId id : all())
        if (usable(id)) return id;
    return kNoEntity;
}

EntityId Scene::audioListener() const {
    for (const EntityId id : all())
        if (const AudioListener* l = get<AudioListener>(id); l && l->enabled && isActiveInHierarchy(id)) return id;
    return mainCamera();
}

namespace {
// The 2D or the 3D camera the game uses: the chosen one if it is of that kind, else the first enabled one.
EntityId mainCameraOf(const Scene& scene, bool flat, bool shots = true) {
    if (const EntityId shown = shots ? shotCamera(scene) : kNoEntity; shown != kNoEntity)
        return (scene.get<CameraComponent>(shown)->mode == CameraComponent::Mode::Orthographic2D) == flat ? shown : kNoEntity;
    const auto usable = [&](EntityId id) {
        const CameraComponent* cam = scene.exists(id) ? scene.get<CameraComponent>(id) : nullptr;
        return cam && cam->enabled && cam->drawsInto.empty() && (cam->mode == CameraComponent::Mode::Orthographic2D) == flat && scene.isActiveInHierarchy(id);
    };
    if (usable(scene.cameraEffects().main)) return scene.cameraEffects().main;
    for (const EntityId id : scene.all())
        if (usable(id)) return id;
    return kNoEntity;
}
} // namespace

namespace {
// The camera that a timeline's blend comes from, or kNoEntity when it's not between two.
EntityId blendsFrom(const Scene& scene, bool flat, EntityId to) {
    const Scene::CameraEffects::Shot& shot = scene.cameraEffects().shot;
    if (!shot.on || shot.part >= 1.0f) return kNoEntity;
    const CameraComponent* cam = scene.exists(shot.from) ? scene.get<CameraComponent>(shot.from) : nullptr;
    const EntityId from = cam ? shot.from : mainCameraOf(scene, flat, false);
    if (from == to || from == kNoEntity) return kNoEntity;
    return (scene.get<CameraComponent>(from)->mode == CameraComponent::Mode::Orthographic2D) == flat ? from : kNoEntity;
}
} // namespace

math::vec4 Scene::ScreenPart::pixels(math::vec2 screen) const {
    const float left = std::round(area.x * screen.x), top = std::round(area.y * screen.y);
    const vec4 all{left, top, std::max(1.0f, std::round((area.x + area.z) * screen.x) - left), std::max(1.0f, std::round((area.y + area.w) * screen.y) - top)};
    if (!(resolution.x >= 1.0f) || !(resolution.y >= 1.0f)) return all;
    float scale = std::min(all.z / resolution.x, all.w / resolution.y);
    if (wholeSteps && scale >= 1.0f) scale = std::floor(scale);
    const vec2 size{std::clamp(std::round(resolution.x * scale), 1.0f, all.z), std::clamp(std::round(resolution.y * scale), 1.0f, all.w)};
    return {all.x + std::floor((all.z - size.x) * 0.5f), all.y + std::floor((all.w - size.y) * 0.5f), size.x, size.y};
}

vec2 Scene::ScreenPart::drawnSize(math::vec2 screen) const {
    const vec4 px = pixels(screen);
    return drawSmall && resolution.x >= 1.0f && px.z >= resolution.x && px.w >= resolution.y ? resolution : vec2{px.z, px.w}; // never more than is shown
}

namespace {
bool fixedResolution(const CameraComponent& c) { return c.mode == CameraComponent::Mode::Orthographic2D && c.drawsInto.empty() && c.resolution.x >= 1.0f && c.resolution.y >= 1.0f; }
Scene::ScreenPart partFor(EntityId id, const CameraComponent& c, const vec4& area) {
    Scene::ScreenPart out{.camera = id, .area = area};
    if (fixedResolution(c)) out.resolution = {std::round(c.resolution.x), std::round(c.resolution.y)}, out.wholeSteps = c.pixelPerfect, out.drawSmall = c.drawSmall;
    return out;
}
} // namespace

std::vector<Scene::ScreenPart> Scene::screenParts() const {
    std::vector<ScreenPart> out;
    if (m_world.count<CameraComponent>() == 0) return out;
    constexpr vec4 kAll{0.0f, 0.0f, 1.0f, 1.0f};
    const EntityId main = mainCamera();
    const CameraComponent* first = main != kNoEntity ? get<CameraComponent>(main) : nullptr;
    if (shotCamera(*this) != kNoEntity) {
        if (first && fixedResolution(*first)) out.push_back(partFor(main, *first, kAll));
        return out;
    }
    for (const EntityId id : all()) {
        const CameraComponent* c = get<CameraComponent>(id);
        if (!c || !c->enabled || !c->drawsInto.empty() || (c->screenSize.x >= 1.0f && c->screenSize.y >= 1.0f) || !isActiveInHierarchy(id)) continue;
        const float x = std::clamp(c->screenPosition.x, 0.0f, 1.0f), y = std::clamp(c->screenPosition.y, 0.0f, 1.0f);
        const vec4 area{x, y, std::clamp(c->screenSize.x, 0.0f, 1.0f - x), std::clamp(c->screenSize.y, 0.0f, 1.0f - y)};
        if (area.z > 0.0f && area.w > 0.0f) out.push_back(partFor(id, *c, area));
    }
    if (out.empty() && !(first && fixedResolution(*first))) return out;
    // The game camera with all of the screen is behind the others: a map in the corner.
    if (first && first->screenSize.x >= 1.0f && first->screenSize.y >= 1.0f && std::ranges::find(out, main, &ScreenPart::camera) == out.end()) out.insert(out.begin(), partFor(main, *first, kAll));
    return out;
}

Scene::ScreenPart Scene::screenPartOf(EntityId camera) const {
    for (const ScreenPart& p : screenParts())
        if (p.camera == camera) return p;
    return {.camera = camera};
}

Scene::ScreenPart Scene::screenPartAt(math::vec2 point) const {
    const std::vector<ScreenPart> parts = screenParts();
    for (usize i = parts.size(); i-- > 0;)
        if (const vec4& a = parts[i].area; point.x >= a.x && point.y >= a.y && point.x < a.x + a.z && point.y < a.y + a.w) return parts[i];
    const EntityId main = mainCamera();
    for (const ScreenPart& p : parts)
        if (p.camera == main) return p; // in a gap between the parts
    return {.camera = main};
}

bool Scene::mainCamera2D(render::Camera2D& out, float viewportHeightPoints) const {
    const EntityId id = mainCameraOf(*this, true);
    if (id == kNoEntity || !camera2D(id, out, viewportHeightPoints)) return false;
    if (render::Camera2D from; camera2D(blendsFrom(*this, true, id), from, viewportHeightPoints)) {
        const float p = m_cameraEffects.shot.part;
        out.position = from.position + (out.position - from.position) * p;
        out.zoom = from.zoom * std::pow(out.zoom / from.zoom, p); // looks even
    }
    return true;
}

bool Scene::camera2D(EntityId id, render::Camera2D& out, float viewportHeightPoints) const {
    const CameraComponent* cam = exists(id) ? get<CameraComponent>(id) : nullptr;
    if (!cam || cam->mode != CameraComponent::Mode::Orthographic2D) return false;
    const mat4 w = worldMatrix(id);
    const bool screens = cam->drawsInto.empty(); // shakes and zooms are for what the player looks through (D-451)
    const vec2 offset = screens ? vec2{m_cameraEffects.offset.x, m_cameraEffects.offset.y} : vec2{};
    out.position = {w.cols[3].x + offset.x, w.cols[3].y + offset.y};
    out.pixelsPerUnit = cam->pixelsPerUnit;
    out.pixelPerfect = cam->pixelPerfect;
    const bool fixed = fixedResolution(*cam);
    out.mayShrink = fixed; // in a window smaller than its resolution
    const float viewHeight = fixed ? std::round(cam->resolution.y) / std::max(0.01f, cam->pixelsPerUnit) : std::max(0.5f, cam->viewHeight);
    // On the screen the art never is smaller than it was drawn; a picture, such as a map, may be.
    out.zoom = std::max(screens && !fixed ? 1.0f : 0.01f, viewportHeightPoints / viewHeight) * (screens ? std::max(0.01f, m_cameraEffects.zoom) : 1.0f);
    if (!screens && out.zoom < cam->pixelsPerUnit) out.pixelPerfect = false; // whole pixels would leave out what doesn't fit
    return true;
}

bool Scene::hasCamera2D() const {
    render::Camera2D unused;
    return mainCamera2D(unused, 100.0f);
}

bool Scene::applyMainCamera(render::Camera& camera) const {
    const EntityId id = mainCameraOf(*this, false);
    if (id == kNoEntity) return false;
    camera3D(id, camera);
    if (const EntityId before = blendsFrom(*this, false, id); before != kNoEntity) {
        render::Camera from = camera;
        camera3D(before, from);
        const float p = m_cameraEffects.shot.part;
        camera.position = from.position + (camera.position - from.position) * p;
        camera.rotation = slerp(from.rotation, camera.rotation, p);
        camera.fovY = from.fovY + (camera.fovY - from.fovY) * p;
        if (camera.orthoHeight > 0.0f && from.orthoHeight > 0.0f) camera.orthoHeight = from.orthoHeight + (camera.orthoHeight - from.orthoHeight) * p;
    }
    return true;
}

void Scene::camera3D(EntityId id, render::Camera& camera) const {
    const CameraComponent* cam = get<CameraComponent>(id);
    const mat4 w = worldMatrix(id);
    // The shake moves the camera along its own right and up; zoom narrows the view.
    const bool screens = cam->drawsInto.empty(); // not those of a camera that draws a picture
    camera.position = screens ? transformPoint(w, {m_cameraEffects.offset.x, m_cameraEffects.offset.y, 0}) : w.cols[3].xyz();
    // Its full turn, roll too. The axes are squared up: a parent's scale can skew them.
    const vec3 back = transformDir(w, {0, 0, 1}), up = transformDir(w, {0, 1, 0});
    if (const vec3 side = cross(up, back); length(back) > 1e-6f && length(side) > 1e-6f) {
        const vec3 z = normalize(back), x = normalize(side);
        camera.rotation = quat::fromBasis(x, cross(z, x), z);
    }
    const float zoom = screens ? std::max(0.01f, m_cameraEffects.zoom) : 1.0f;
    camera.fovY = radians(cam->fovYDegrees) / zoom;
    camera.orthoHeight = cam->mode == CameraComponent::Mode::Orthographic3D ? std::max(0.001f, cam->viewHeight) / zoom : 0.0f;
    camera.nearPlane = cam->nearPlane;
    camera.farPlane = cam->farPlane;
}

Scene Scene::makeDefault() {
    Scene s("Main");

    const EntityId cam = s.create("Main Camera");
    {
        s.set<CameraComponent>(cam);
        Transform& t = s.transform(cam);
        t.position = {3.2f, 2.4f, 4.2f};
        // Look at the cube (slightly above the origin).
        const vec3 d = normalize(vec3{0.0f, 0.5f, 0.0f} - t.position);
        const float pitch = std::asin(d.y);
        const float yaw = std::atan2(-d.x, -d.z);
        t.rotation = quat::fromEuler({pitch, yaw, 0.0f});
    }

    const EntityId sun = s.create("Directional Light");
    {
        s.set<Light>(sun);
        s.transform(sun).position = {0.0f, 5.0f, 0.0f};
        s.transform(sun).rotation = quat::fromEuler({radians(-48.0f), radians(35.0f), 0.0f});
    }

    const EntityId cube = s.create("Cube");
    {
        s.transform(cube).position = {0.0f, 0.75f, 0.0f};
        s.transform(cube).scale = {1.5f, 1.5f, 1.5f};
        MeshRenderer mr;
        mr.mesh = render::MeshId::Cube;
        mr.material.baseColor = {0.80f, 0.42f, 0.22f};
        mr.material.metallic = 0.0f;
        mr.material.roughness = 0.38f;
        s.set(cube, mr);
        s.set(cube, Rotator{.axis = {0.25f, 1.0f, 0.1f}, .degreesPerSecond = 35.0f});
    }
    // Imported glTF models (Assets/Models, generated by tools/gen_sample_models.py).
    auto model = [&](const char* name, const char* path, vec3 pos, float scale, float yawDeg) {
        const EntityId id = s.create(name);
        Transform& t = s.transform(id);
        t.position = pos;
        t.scale = {scale, scale, scale};
        t.rotation = quat::fromAxisAngle({0, 1, 0}, radians(yawDeg));
        MeshRenderer mr;
        mr.model = path;
        mr.material.baseColor = {1, 1, 1}; // no tint
        s.set(id, mr);
    };
    model("Tree", "Models/tree.gltf", {-2.2f, 0.0f, 0.6f}, 1.6f, 0.0f);
    model("Tree (1)", "Models/tree.gltf", {-3.0f, 0.0f, -0.9f}, 1.2f, 40.0f);
    model("Rock", "Models/rock.glb", {1.9f, 0.0f, 1.0f}, 1.0f, 25.0f);
    // A small 2D demo on the z = -4 plane (visible in both the 3D and 2D views).
    const EntityId demo = s.create("2D Demo");
    s.transform(demo).position = {0.0f, 0.0f, -4.0f};
    auto sprite = [&](const char* name, vec3 pos, SpriteRenderer sr) {
        const EntityId id = s.create(name, demo);
        s.transform(id).position = pos;
        s.set(id, std::move(sr));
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
        s.set(level, std::move(tm));
    }
    {
        SpriteRenderer p;
        p.texture = "Textures/player.png";
        p.columns = 6;
        p.firstFrame = 1;
        p.frameCount = 4;
        p.fps = 8.0f;
        const EntityId player = sprite("Player", {-3.5f, 0.5f, 0.0f}, p);
        s.set<RigidBody2D>(player);
        Collider2D col;
        col.shape = ColliderShape2D::Capsule;
        col.size = {0.5f, 0.9f};
        col.offset = {0.0f, -0.05f};
        col.friction = 0.0f;
        s.set(player, col);
        addScript(s, player, ScriptLanguage::Lua, "Scripts/player.lua");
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
        s.set(coin, trigger);
        addScript(s, coin, ScriptLanguage::Lua, "Scripts/coin.lua");
    }
    {
        SpriteRenderer sl;
        sl.texture = "Textures/slime.png";
        sl.columns = 2;
        sl.frameCount = 2;
        sl.fps = 3.0f;
        sl.flipX = true;
        const EntityId slime = sprite("Slime", {3.0f, 0.5f, 0.0f}, sl);
        s.set<RigidBody2D>(slime);
        Collider2D col;
        col.size = {0.8f, 0.55f};
        col.offset = {0.0f, -0.2f};
        s.set(slime, col);
        addScript(s, slime, ScriptLanguage::Lua, "Scripts/slime.lua");
    }
    {
        // Background music, started by Play.
        const EntityId music = s.create("Music", demo);
        AudioSource src;
        src.clip = "Audio/music.wav";
        src.volume = 0.35f;
        src.loop = true;
        s.set(music, src);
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
        s.set(crate, rb);
        s.set<Collider2D>(crate);
    }
    return s;
}

} // namespace ayana::scene
