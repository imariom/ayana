#include "Roofs2D.h"

#include "ayana/scene/Shape2D.h"
#include "ayana/scene/TileGrid.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ayana::scene {

using math::vec2;
using math::vec4;

namespace {
bool shows(const Scene& scene, EntityId id) { // a wall that keeps the player in, and isn't seen, keeps no rain off
    if (const SpriteRenderer* s = scene.get<SpriteRenderer>(id); s && s->enabled) return true;
    if (const Shape2D* s = scene.get<Shape2D>(id); s && s->enabled) return true;
    return std::ranges::any_of(scene.children(id), [&](EntityId c) { return shows(scene, c); });
}
} // namespace

void Roofs2D::update(const Scene& scene, float dt) {
    m_roofs.clear();
    m_tilesIn -= std::max(dt, 0.0f);
    const bool tiles = m_tilesIn <= 0.0f;
    if (tiles) {
        m_tiles.clear();
        m_tilesIn = 0.25f;
    }
    for (const EntityId id : scene.all()) {
        const Collider2D* collider = scene.get<Collider2D>(id);
        const ShadowCaster2D* caster = scene.get<ShadowCaster2D>(id);
        const Tilemap* map = tiles ? scene.get<Tilemap>(id) : nullptr;
        if ((!collider && !caster && !map) || !scene.isActiveInHierarchy(id)) continue;
        const RigidBody2D* body = scene.get<RigidBody2D>(id);
        Roof roof{.still = (!body || !body->enabled || body->type != physics::BodyType::Dynamic) && !scene.has<CharacterController2D>(id)};
        std::vector<ShadowOutline> parts; // several when a hole cuts it in two (D-461)
        if (collider && collider->enabled && !collider->sensor && shows(scene, id)) {
            const Collider2D made = colliderAsMade(scene, id, *collider);
            roof.open = made.shape == ColliderShape2D::Outline;
            parts = shadowOutlines(ShadowCaster2D{}, &made, scene.worldMatrix(id));
        } else if (caster && caster->enabled) {
            parts = shadowOutlines(scene, id);
        }
        for (ShadowOutline& part : parts)
            if (part.points.size() >= 2) m_roofs.push_back({.outline = std::move(part), .open = roof.open, .still = roof.still});
        if (!map || !map->enabled) continue;
        const math::mat4 w = scene.worldMatrix(id);
        const vec2 origin{w.cols[3].x, w.cols[3].y}, scale{math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz())};
        for (const TileLayer& layer : map->layers) {
            if (!layer.collision || !layer.visible) continue;
            for (const std::vector<vec2>& shape : cellShapes(layer, map->cells())) {
                Roof& t = m_tiles.emplace_back();
                t.outline.min = vec2(std::numeric_limits<float>::max());
                t.outline.max = vec2(std::numeric_limits<float>::lowest());
                for (const vec2 p : shape) {
                    const vec2 at{origin.x + p.x * scale.x, origin.y + p.y * scale.y};
                    t.outline.points.push_back(at);
                    t.outline.min = {std::min(t.outline.min.x, at.x), std::min(t.outline.min.y, at.y)};
                    t.outline.max = {std::max(t.outline.max.x, at.x), std::max(t.outline.max.y, at.y)};
                }
            }
        }
    }
}

void Roofs2D::draw(render::Weather2DDraw& out, vec4 seen) const {
    out.heights.assign(kColumns, {-1e9f, -1e9f, -1e9f, 0.0f});
    const float leans[] = {out.rainLean, out.snowLean, 0.0f};
    for (usize line = 0; line < 3; ++line) {
        const float lean = leans[line], a = lean * seen.y, b = lean * seen.w;
        // A little further than the view: snow is lower towards the end of a ledge that's just outside it.
        const float from = seen.x + std::min(a, b) - 1.0f, to = seen.z + std::max(a, b) + 1.0f;
        const float perUnit = static_cast<float>(kColumns) / std::max(to - from, 0.01f);
        out.from[static_cast<int>(line)] = from;
        out.columnsPerUnit[static_cast<int>(line)] = perUnit;
        const auto raise = [&](const Roof& r) {
            const std::vector<vec2>& p = r.outline.points;
            if (r.outline.max.y < seen.y || (line == 2 && (!r.still || r.outline.max.x < from || r.outline.min.x > to))) return;
            for (usize i = 0; i < p.size(); ++i) {
                if (r.open && i + 1 == p.size()) break;
                vec2 s = p[i], e = p[(i + 1) % p.size()];
                s.x = (s.x + lean * s.y - from) * perUnit; // in columns
                e.x = (e.x + lean * e.y - from) * perUnit;
                if (s.x > e.x) std::swap(s, e);
                if (e.x < 0.0f || s.x > static_cast<float>(kColumns)) continue;
                const int first = std::max(static_cast<int>(std::floor(s.x + 0.5f)), 0), last = std::min(static_cast<int>(std::floor(e.x - 0.5f)), static_cast<int>(kColumns) - 1);
                const float rise = e.x > s.x ? (e.y - s.y) / (e.x - s.x) : 0.0f;
                for (int c = first; c <= last; ++c) { // those whose middle is on it
                    float& height = out.heights[static_cast<usize>(c)][static_cast<int>(line)];
                    height = std::max(height, s.y + rise * (static_cast<float>(c) + 0.5f - s.x));
                }
            }
        };
        for (const Roof& r : m_roofs) raise(r);
        for (const Roof& r : m_tiles) raise(r);
    }
}

} // namespace ayana::scene
