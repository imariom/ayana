#include "ayana/scene/Navigation.h"

#include "ayana/core/Files.h"
#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"
#include "ayana/scene/Physics3D.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace ayana::scene {

using math::vec3;

std::vector<vec3> levelTriangles(const Scene& scene, const assets::AssetDatabase* assets) {
    const std::unique_ptr<Physics3D> physics = createPhysics3D();
    if (!physics) return {};
    Scene copy = scene; // a world of its own: the game's, if there's one, isn't touched
    PhysicsSettings3D settings;
    settings.assets = assets;
    physics->start(copy, settings);
    return physics->standingTriangles(copy);
}

NavigationSystem::Walker* NavigationSystem::walkerOf(EntityId e) {
    const auto it = m_places.find(e);
    return it == m_places.end() ? nullptr : &m_walkers[it->second];
}

void NavigationSystem::leave(EntityId e) {
    const auto it = m_places.find(e);
    if (it == m_places.end()) return;
    const usize at = it->second;
    if (const auto m = m_maps.find(m_walkers[at].map); m != m_maps.end() && m->second) m->second->removeWalker(m_walkers[at].id);
    m_places.erase(it);
    if (at + 1 < m_walkers.size()) {
        m_walkers[at] = m_walkers.back();
        m_places[m_walkers[at].entity] = at;
    }
    m_walkers.pop_back();
}

void NavigationSystem::reset() {
    m_walkers.clear();
    m_places.clear();
    m_maps.clear();
}

NavMap* NavigationSystem::mapOf(const Scene& scene, EntityId e, std::string& error) {
    if (!isMap(scene, e)) return error = std::format("'{}' has no Navigation Mesh", scene.exists(e) ? scene.name(e) : std::string("(nothing)")), nullptr;
    if (const auto it = m_maps.find(e); it != m_maps.end()) {
        if (!it->second) error = std::format("the Navigation Mesh of '{}' can't be used", scene.name(e));
        return it->second.get();
    }
    std::unique_ptr<NavMap>& out = m_maps[e];
    const NavigationMesh& nav = *scene.get<NavigationMesh>(e);
    std::string why;
    std::vector<u8> file;
    if (!nav.file.empty()) {
        const assets::AssetInfo* a = m_assets ? m_assets->find(nav.file) : nullptr;
        if (a) file = readFile(m_assets->absolutePath(a->path)).value_or(std::vector<u8>());
        if (file.empty()) why = std::format("{} can't be read", nav.file);
    } else { // not built in the editor: now, from the level as it stands
        AYANA_PROFILE_SCOPE_IN(Game, "Build a navigation mesh");
        file = buildNavMesh(levelTriangles(scene, m_assets), nav, scene.worldMatrix(e).cols[3].xyz(), &why);
    }
    if (!file.empty()) out = openNavMesh(file, &why);
    if (!out) error = std::format("the Navigation Mesh of '{}': {}", scene.name(e), why);
    return out.get();
}

std::vector<vec3> NavigationSystem::path(const Scene& scene, EntityId map, vec3 from, vec3 to, std::string& error) {
    const NavMap* m = mapOf(scene, map, error);
    return m ? m->path(from, to) : std::vector<vec3>{};
}

bool NavigationSystem::walk(Scene& scene, EntityId e, EntityId map, vec3 to, float speed, std::string& error) {
    NavMap* m = mapOf(scene, map, error);
    if (!m) return false;
    const vec3 at = scene.worldMatrix(e).cols[3].xyz();
    const NavigationAgent* own = scene.get<NavigationAgent>(e);
    NavigationAgent agent = own ? *own : NavigationAgent{.radius = scene.get<NavigationMesh>(map)->agentRadius, .height = scene.get<NavigationMesh>(map)->agentHeight};
    Walker* w = walkerOf(e);
    if (w && w->map != map) {
        leave(e);
        w = nullptr;
    }
    if (!w) {
        const i32 id = m->addWalker(at, agent, speed);
        if (id < 0) return false; // it isn't on the mesh: there's no way from here
        m_places[e] = m_walkers.size();
        w = &m_walkers.emplace_back(Walker{.entity = e, .map = map, .id = id});
    } else {
        m->setWalker(w->id, agent, speed);
        m->place(w->id, at);
    }
    w->lift = at.y - m->nearest(at).value_or(at).y;
    if (!m->send(w->id, to)) return false;
    w->to = m->nearest(to).value_or(to);
    w->speed = speed;
    w->going = true;
    w->slow = 0.0f;
    return true;
}

bool NavigationSystem::walking(EntityId e) const {
    const auto it = m_places.find(e);
    return it != m_places.end() && m_walkers[it->second].going;
}

void NavigationSystem::stop(Scene& scene, EntityId e) {
    Walker* w = walkerOf(e);
    if (!w || !w->going) return;
    w->going = false;
    if (const auto m = m_maps.find(w->map); m != m_maps.end() && m->second) m->second->halt(w->id);
    if (scene.exists(e)) move(scene, *w, {}, 0.0f);
}

// By its character controller or its body, else by its place.
void NavigationSystem::move(Scene& scene, const Walker& w, vec3 velocity, float step) const {
    if (CharacterController3D* c = scene.get<CharacterController3D>(w.entity)) {
        c->velocity.x = velocity.x;
        c->velocity.z = velocity.z;
    } else if (const RigidBody3D* body = scene.get<RigidBody3D>(w.entity); m_physics && body && body->type == physics::BodyType::Dynamic) {
        m_physics->setVelocity(scene, w.entity, {velocity.x, m_physics->velocity(scene, w.entity).y, velocity.z});
    } else if (step > 0.0f) {
        const auto m = m_maps.find(w.map);
        vec3 to = scene.worldMatrix(w.entity).cols[3].xyz() + vec3{velocity.x, 0, velocity.z} * step;
        to.y = m->second->position(w.id).y + w.lift;
        scene.transform(w.entity).position = math::transformPoint(math::inverse(scene.worldMatrix(scene.parent(w.entity))), to);
    }
    const NavigationAgent* agent = scene.get<NavigationAgent>(w.entity);
    if (step > 0.0f && (!agent || agent->turns) && std::hypot(velocity.x, velocity.z) > 0.15f * w.speed) {
        const math::quat want = math::quat::fromAxisAngle({0, 1, 0}, std::atan2(-velocity.x, -velocity.z)); // objects look along -Z
        scene.setWorldRotation(w.entity, math::slerp(scene.worldRotation(w.entity), want, 1.0f - std::exp(-step * 10.0f)));
    }
}

void NavigationSystem::update(Scene& scene, float step) {
    if (m_walkers.empty() || step <= 0.0f) return;
    step = std::min(step, 0.1f); // after a long frame: no leaps
    AYANA_PROFILE_SCOPE_IN(Game, "Navigation");
    for (usize i = m_walkers.size(); i-- > 0;) { // from the end: the last one takes the place of one that leaves
        const Walker& w = m_walkers[i];
        if (!scene.exists(w.map) || !scene.exists(w.entity) || !scene.isActiveInHierarchy(w.entity)) leave(w.entity);
    }
    std::erase_if(m_maps, [&](const auto& m) { return !scene.exists(m.first); });
    for (const Walker& w : m_walkers) m_maps.at(w.map)->place(w.id, scene.worldMatrix(w.entity).cols[3].xyz());
    for (const auto& [e, map] : m_maps)
        if (map) map->step(step);
    for (Walker& w : m_walkers) {
        if (!w.going) continue;
        NavMap& map = *m_maps.at(w.map);
        const vec3 at = scene.worldMatrix(w.entity).cols[3].xyz(), velocity = map.velocity(w.id);
        const NavigationAgent* agent = scene.get<NavigationAgent>(w.entity);
        const float near = std::max(agent ? agent->stopDistance : 0.15f, w.speed * step), left = std::hypot(w.to.x - at.x, w.to.z - at.z);
        // Someone may stand right where it's going, or a whole row before it: close by and not getting on is there too, and the longer it's held up,
        // the further off it settles for.
        w.slow = std::hypot(velocity.x, velocity.z) < w.speed * 0.1f ? w.slow + step : 0.0f;
        const bool crowded = w.slow > 0.4f && left < (4.0f + 2.0f * std::min(w.slow, 3.0f)) * (agent ? agent->radius : 0.4f);
        if (left <= near || crowded) {
            w.going = false;
            map.halt(w.id);
            move(scene, w, {}, 0.0f);
            continue;
        }
        move(scene, w, velocity, step);
    }
}

} // namespace ayana::scene
