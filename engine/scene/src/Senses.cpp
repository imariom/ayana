#include "ayana/scene/Senses.h"

#include "ayana/scene/Physics3D.h"
#include "ayana/scene/PhysicsSystem2D.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <unordered_set>

namespace ayana::scene {

using math::vec3;

Gaze gazeOf(const Scene& scene, EntityId e, const SensesComponent& s) {
    const math::mat4 w = scene.worldMatrix(e);
    const math::quat turned = scene.worldRotation(e);
    Gaze g;
    g.eyes = math::transformPoint(w, s.eyes);
    const float a = s.facing * math::kPi / 180.0f;
    if (s.flat) {
        const SpriteRenderer* sprite = scene.get<SpriteRenderer>(e);
        const float side = sprite && sprite->flipX ? -1.0f : 1.0f;
        g.ahead = math::rotate(turned, vec3{std::cos(a) * side, std::sin(a), 0.0f});
        g.up = math::rotate(turned, vec3{0.0f, 0.0f, 1.0f}); // the one it turns about
    } else {
        g.ahead = math::rotate(turned, vec3{-std::sin(a), 0.0f, -std::cos(a)});
        g.up = math::rotate(turned, vec3{0.0f, 1.0f, 0.0f});
    }
    return g;
}

vec3 middleOf(const Scene& scene, EntityId e) {
    const math::mat4 w = scene.worldMatrix(e);
    if (const Noticeable* n = scene.get<Noticeable>(e); n && n->enabled) return math::transformPoint(w, n->middle);
    if (const Collider3D* c = scene.get<Collider3D>(e)) return math::transformPoint(w, c->offset);
    if (const Collider2D* c = scene.get<Collider2D>(e)) return math::transformPoint(w, {c->offset.x, c->offset.y, 0.0f});
    return w.cols[3].xyz();
}

bool SenseSystem::blocked(const Scene& scene, bool flat, vec3 from, vec3 to, EntityId self, EntityId who) const {
    // Its own parts and the other's don't count: a sword, a hat.
    const auto theirs = [&](EntityId e) {
        for (; e != kNoEntity && scene.exists(e); e = scene.parent(e))
            if (e == who || e == self) return true;
        return false;
    };
    for (int parts = 0; parts < 4; ++parts) {
        if (math::length(to - from) < 1e-3f) return false;
        EntityId hit = kNoEntity;
        vec3 at{};
        if (flat && m_flat) {
            if (const auto h = m_flat->raycast({from.x, from.y}, {to.x, to.y}, 0xFFFF, false, self)) hit = h->entity, at = {h->point.x, h->point.y, from.z};
        } else if (!flat && m_solid) {
            Physics3D::Filter filter;
            filter.ignore = self;
            if (const auto h = m_solid->raycast(from, to, filter)) hit = h->entity, at = h->point;
        }
        if (hit == kNoEntity) return false;
        if (!theirs(hit)) return true;
        if (hit == who) return false;
        from = at + math::normalize(to - from) * 0.05f;
    }
    return false;
}

SenseSystem::Known& SenseSystem::meet(EntityId e, EntityId who) {
    std::vector<Known>& known = m_minds[e].known;
    if (const auto it = std::ranges::find(known, who, &Known::who); it != known.end()) return *it;
    known.push_back({.who = who});
    return known.back();
}

std::vector<SenseSystem::Event> SenseSystem::update(const Scene& scene, float dt) {
    std::vector<Event> events;
    if (dt <= 0.0f) return events;
    std::erase_if(m_minds, [&](const auto& m) { return !scene.exists(m.first) || !scene.has<SensesComponent>(m.first); });
    auto& world = const_cast<ecs::World&>(scene.world()); // views aren't const
    if (world.count<SensesComponent>() == 0) return events;
    // Those looked for, by tag: found once for all who look.
    std::unordered_map<std::string, std::vector<EntityId>> tagged;
    world.view<SensesComponent>().each([&](EntityId, const SensesComponent& s) {
        if (s.enabled && !s.looksFor.empty()) tagged.try_emplace(s.looksFor);
    });
    if (!tagged.empty())
        for (const EntityId e : scene.all())
            if (const auto it = tagged.find(scene.info(e).tag); it != tagged.end() && scene.isActiveInHierarchy(e)) it->second.push_back(e);

    std::vector<std::pair<EntityId, SensesComponent>> all;
    world.view<SensesComponent>().each([&](EntityId e, const SensesComponent& s) { all.emplace_back(e, s); });
    for (const auto& [e, s] : all) {
        if (!s.enabled || !scene.isActiveInHierarchy(e)) {
            m_minds.erase(e);
            continue;
        }
        Mind& mind = m_minds[e];
        for (Known& k : mind.known) k.seen = false, k.since += dt;
        std::unordered_set<EntityId> now;
        if (const auto them = tagged.find(s.looksFor); them != tagged.end() && s.sight > 0.0f) {
            const Gaze gaze = gazeOf(scene, e, s);
            const float wide = std::cos(std::clamp(s.angle, 0.0f, 360.0f) * 0.5f * math::kPi / 180.0f);
            for (const EntityId who : them->second) {
                if (who == e) continue;
                const Noticeable* n = scene.get<Noticeable>(who);
                const float shown = n && n->enabled ? std::clamp(n->visibility, 0.0f, 1.0f) : 1.0f;
                vec3 to = middleOf(scene, who) - gaze.eyes;
                if (s.flat) to.z = 0.0f;
                const float far = math::length(to), sight = s.sight * shown;
                if (shown <= 0.0f || far > sight) continue;
                const bool beside = far <= s.nearby;
                if (!beside && math::dot(to, gaze.ahead) < wide * far) continue;
                if (blocked(scene, s.flat, gaze.eyes, gaze.eyes + to, e, who)) continue;
                Known& k = meet(e, who);
                k.seen = true;
                k.how = Sense::Seen;
                k.since = 0.0f;
                k.place = scene.worldMatrix(who).cols[3].xyz();
                // The nearer, the sooner: at the edge of its sight it takes Notice After, right in front a third of that.
                const float speed = beside ? 3.0f : 3.0f - 2.0f * far / std::max(sight, 1e-3f);
                k.sure = s.noticeAfter <= 0.0f ? 1.0f : std::min(1.0f, k.sure + dt * speed * std::max(shown, 0.2f) / s.noticeAfter);
                if (k.sure >= 1.0f) k.noticed = true;
            }
        }
        for (Known& k : mind.known)
            if (!k.seen && !k.noticed) k.sure = std::max(0.0f, k.sure - dt * 0.5f / std::max(s.noticeAfter, 0.1f));
        std::erase_if(mind.known, [&](const Known& k) { return k.since > s.memory || (k.who != kNoEntity && !scene.exists(k.who)); });
        const bool any = std::ranges::any_of(mind.known, &Known::noticed);
        if (any != mind.told) events.push_back({e, any});
        mind.told = any;
    }
    return events;
}

void SenseSystem::noise(const Scene& scene, vec3 at, float radius, EntityId who) {
    std::vector<std::pair<EntityId, SensesComponent>> all;
    const_cast<ecs::World&>(scene.world()).view<SensesComponent>().each([&](EntityId e, const SensesComponent& s) { all.emplace_back(e, s); });
    for (const auto& [e, s] : all) {
        if (!s.enabled || e == who || s.hearing <= 0.0f || !scene.isActiveInHierarchy(e)) continue;
        // Its own kind's footsteps are nothing new.
        if (who != kNoEntity && scene.exists(who) && !scene.info(who).tag.empty() && scene.info(who).tag == scene.info(e).tag) continue;
        const vec3 ears = gazeOf(scene, e, s).eyes;
        vec3 to = ears - at;
        if (s.flat) to.z = 0.0f;
        const float far = math::length(to), reach = radius * s.hearing;
        if (far > reach || (far > reach * 0.5f && blocked(scene, s.flat, ears, ears - to, e, who))) continue; // a wall lets half of it through
        Known& k = meet(e, who);
        if (k.seen) continue; // it knows better
        k.how = Sense::Heard;
        k.place = at;
        k.since = 0.0f;
        k.sure = std::max(k.sure, 0.5f);
    }
}

void SenseSystem::hurt(const Scene& scene, EntityId victim, EntityId by, std::optional<vec3> from) {
    const SensesComponent* s = scene.get<SensesComponent>(victim);
    if (!s || !s->enabled) return;
    Known& k = meet(victim, by);
    if (k.seen) return;
    k.how = Sense::Hurt;
    k.place = from ? *from : scene.worldMatrix(by != kNoEntity && scene.exists(by) ? by : victim).cols[3].xyz();
    k.since = 0.0f;
    k.sure = 1.0f;
    k.noticed = by != kNoEntity;
}

const SenseSystem::Known* SenseSystem::of(EntityId e, EntityId who) const {
    const auto m = m_minds.find(e);
    if (m == m_minds.end()) return nullptr;
    const auto it = std::ranges::find(m->second.known, who, &Known::who);
    return it != m->second.known.end() ? &*it : nullptr;
}

const SenseSystem::Known* SenseSystem::first(EntityId e, bool noticed) const {
    const auto m = m_minds.find(e);
    if (m == m_minds.end()) return nullptr;
    const Known* best = nullptr;
    for (const Known& k : m->second.known) {
        if (k.who == kNoEntity || (noticed && !k.noticed)) continue;
        const auto rank = [](const Known& a) { return std::tuple(a.noticed, a.seen, -a.since, a.sure); };
        if (!best || rank(k) > rank(*best)) best = &k;
    }
    return best;
}

const SenseSystem::Known* SenseSystem::clue(EntityId e) const {
    const auto m = m_minds.find(e);
    if (m == m_minds.end() || m->second.known.empty()) return nullptr;
    return &*std::ranges::max_element(m->second.known, {}, [](const Known& k) { return std::tuple(-k.since, k.seen, k.how); });
}

} // namespace ayana::scene
