#include "ayana/scene/Sound.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ayana::scene {

using math::vec3;

float zoneWeight(const Scene& scene, EntityId id, vec3 at) {
    const AudioZone* z = scene.get<AudioZone>(id);
    if (!z) return 0.0f;
    const math::mat4 w = scene.worldMatrix(id);
    const vec3 to = at - w.cols[3].xyz(), size{std::abs(z->size.x), std::abs(z->size.y), std::abs(z->size.z)};
    float along[3], half[3];
    for (usize i = 0; i < 3; ++i) { // in the world's units, along the zone's own sides
        const vec3 side = w.cols[i].xyz();
        const float scale = math::length(side);
        along[i] = scale > 1e-6f ? std::abs(math::dot(to, side)) / scale : 0.0f;
        half[i] = (i == 0 ? size.x : i == 1 ? size.y : size.z) * 0.5f * scale;
    }
    float outside = 0.0f;
    if (z->shape == AudioZoneShape::Ball) {
        outside = math::length(to) - std::abs(z->radius) * std::max({math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz()), math::length(w.cols[2].xyz())});
    } else {
        vec3 over{std::max(along[0] - half[0], 0.0f), std::max(along[1] - half[1], 0.0f), std::max(along[2] - half[2], 0.0f)};
        if (z->shape == AudioZoneShape::Rectangle2D) over.z = 0.0f; // a 2D game's camera is in front of it
        outside = math::length(over);
    }
    if (!(outside > 0.0f)) return outside <= 0.0f ? 1.0f : 0.0f;
    if (!(z->fade > 0.0f) || outside >= z->fade) return 0.0f;
    const float t = 1.0f - outside / z->fade;
    return t * t * (3.0f - 2.0f * t);
}

Surroundings surroundingsAt(const Scene& scene, vec3 at) {
    struct Near {
        const AudioZone* zone;
        float weight;
        Guid order;
    };
    std::vector<Near> zones;
    const_cast<ecs::World&>(scene.world()).view<AudioZone>().each([&](EntityId id, const AudioZone& z) {
        if (!z.enabled || !scene.isActiveInHierarchy(id)) return;
        if (const float w = zoneWeight(scene, id, at); w > 0.0f) zones.push_back({&z, w, scene.guid(id)});
    });
    // The same whatever order the objects were made in.
    std::sort(zones.begin(), zones.end(), [](const Near& a, const Near& b) { return a.zone->priority != b.zone->priority ? a.zone->priority < b.zone->priority : a.order < b.order; });
    Surroundings out;
    for (const auto& [z, w, order] : zones) {
        const float echo = std::clamp(z->echo, 0.0f, 1.0f), before = out.echo * (1.0f - w), now = echo * w;
        // The kind of echo follows whoever is heard: a silent zone doesn't change how the other one sounds.
        const float part = before + now > 0.0f ? now / (before + now) : 0.0f;
        out.echoSeconds += (std::clamp(z->echoSeconds, 0.1f, 20.0f) - out.echoSeconds) * part;
        out.brightness += (std::clamp(z->brightness, 0.0f, 1.0f) - out.brightness) * part;
        out.echo = before + now;
        out.muffle += (std::clamp(z->muffle, 0.0f, 1.0f) - out.muffle) * w;
    }
    return out;
}

namespace {
bool above(const Scene& s, EntityId parent, EntityId child) {
    for (EntityId e = child; e != kNoEntity; e = s.parent(e))
        if (e == parent) return true;
    return false;
}
bool counts(const Scene& s, EntityId hit, EntityId sound, EntityId listener) {
    if (hit == kNoEntity) return true;
    for (const EntityId own : {sound, listener})
        if (above(s, hit, own) || above(s, own, hit)) return false;
    return !s.has<CharacterController3D>(hit) && !s.has<CharacterController2D>(hit);
}
constexpr int kThrough = 4; // how many things that don't count a ray goes on through
} // namespace

bool wallBetween(const Scene& scene, const Physics3D* physics, EntityId sound, EntityId listener) {
    if (!physics) return false;
    vec3 from = scene.worldMatrix(sound).cols[3].xyz();
    const vec3 to = scene.worldMatrix(listener).cols[3].xyz();
    QueryFilter3D filter{.ignore = sound};
    for (int i = 0; i < kThrough; ++i) {
        const auto hit = physics->raycast(from, to, filter);
        if (!hit) return false;
        if (counts(scene, hit->entity, sound, listener)) return true;
        from = hit->point;
        filter.ignore = hit->entity;
    }
    return false;
}

bool wallBetween2D(const Scene& scene, const PhysicsSystem2D* physics, EntityId sound, EntityId listener) {
    if (!physics || !physics->world()) return false;
    const vec3 a = scene.worldMatrix(sound).cols[3].xyz(), b = scene.worldMatrix(listener).cols[3].xyz();
    math::vec2 from{a.x, a.y};
    const math::vec2 to{b.x, b.y};
    EntityId ignore = sound;
    for (int i = 0; i < kThrough; ++i) {
        const auto hit = physics->raycast(from, to, 0xFFFF, false, ignore);
        if (!hit) return false;
        if (counts(scene, hit->entity, sound, listener)) return true;
        from = hit->point;
        ignore = hit->entity;
    }
    return false;
}

} // namespace ayana::scene
