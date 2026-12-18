#include "ayana/scene/Recorder.h"

#include "ayana/scene/Components.h"

#include "ayana/reflect/Registry.h"

#include <algorithm>
#include <optional>
#include <unordered_set>

namespace ayana::scene {

namespace {
std::vector<EntityState> captureAll(const Scene& scene) {
    std::vector<EntityState> all;
    const std::vector<EntityId> order = scene.all();
    for (usize i = 0; i < order.size(); ++i) {
        all.push_back(captureEntity(scene, scene.guid(order[i])));
        all.back().order = i;
    }
    return all;
}
} // namespace

usize Recorder::sizeOf(const EntityState& s) {
    usize n = sizeof(EntityState);
    for (const ComponentValue& c : s.components) n += c.type().size + 16;
    return n;
}

void Recorder::start(const Scene& scene, Limits limits) {
    stop();
    m_limits = limits;
    for (EntityState& s : captureAll(scene)) {
        m_last.insert_or_assign(s.guid, s);
        m_base.insert_or_assign(s.guid, std::move(s));
    }
    m_recording = true;
}

void Recorder::stop() {
    m_recording = m_showing = false;
    m_base.clear();
    m_last.clear();
    m_frames.clear();
    m_present.clear();
    m_bytes = 0;
}

void Recorder::record(const Scene& scene, double time) {
    if (!m_recording || m_showing) return;
    Frame f;
    f.time = time;
    std::unordered_set<Guid> alive;
    const std::vector<EntityId> order = scene.all();
    for (usize i = 0; i < order.size(); ++i) {
        const Guid g = scene.guid(order[i]);
        alive.insert(g);
        const auto last = m_last.find(g);
        if (last != m_last.end() && entityMatches(scene, order[i], last->second)) continue;
        EntityState s = captureEntity(scene, g);
        s.order = i;
        f.bytes += sizeOf(s);
        m_last.insert_or_assign(g, s);
        f.states.push_back(std::move(s));
    }
    for (auto it = m_last.begin(); it != m_last.end();) { // gone since the last frame
        if (alive.contains(it->first)) {
            ++it;
            continue;
        }
        EntityState gone;
        gone.guid = it->first;
        f.states.push_back(std::move(gone));
        it = m_last.erase(it);
    }
    m_bytes += f.bytes;
    m_frames.push_back(std::move(f));
    trim();
}

void Recorder::trim() {
    // The oldest frames fold into the base, so it stays the scene as it was just before the first kept one.
    while (m_frames.size() > 1 && (m_bytes > m_limits.bytes || m_frames.back().time - m_frames.front().time > m_limits.seconds)) {
        Frame& f = m_frames.front();
        for (EntityState& s : f.states) {
            if (!s.exists) m_base.erase(s.guid);
            else m_base.insert_or_assign(s.guid, std::move(s));
        }
        m_bytes -= f.bytes;
        m_frames.pop_front();
    }
}

void Recorder::show(Scene& scene, usize frame) {
    if (m_frames.empty()) return;
    frame = std::min(frame, m_frames.size() - 1);
    if (!m_showing) m_present = captureAll(scene);
    std::unordered_map<Guid, const EntityState*> at;
    for (const auto& [g, s] : m_base) at[g] = &s;
    for (usize i = 0; i <= frame; ++i)
        for (const EntityState& s : m_frames[i].states) {
            if (s.exists) at[s.guid] = &s;
            else at.erase(s.guid);
        }
    // What exists now and didn't then goes; the rest is set as it was, in its order then.
    std::vector<EntityState> states;
    for (const EntityState& now : m_present)
        if (!at.contains(now.guid)) states.push_back({now.guid, false, {}, {}, 0, {}});
    std::vector<const EntityState*> then;
    for (const auto& [g, s] : at) then.push_back(s);
    std::ranges::sort(then, {}, &EntityState::order);
    for (const EntityState* s : then) states.push_back(*s);
    applyStates(scene, states);
    m_showing = true;
    m_shown = frame;
}

void Recorder::present(Scene& scene) {
    if (!m_showing) return;
    std::unordered_set<Guid> now;
    for (const EntityState& s : m_present) now.insert(s.guid);
    std::vector<EntityState> states;
    for (const EntityId id : scene.all()) // created by showing the past
        if (!now.contains(scene.guid(id))) states.push_back({scene.guid(id), false, {}, {}, 0, {}});
    states.insert(states.end(), m_present.begin(), m_present.end());
    applyStates(scene, states);
    m_present.clear();
    m_showing = false;
}

std::vector<math::vec3> Recorder::trail(const Guid& guid) const {
    std::vector<math::vec3> points;
    const auto positionIn = [](const EntityState& s) -> std::optional<math::vec3> {
        for (const ComponentValue& c : s.components)
            if (c.type().id == reflect::typeId<Transform>()) return static_cast<const Transform*>(c.data())->position;
        return std::nullopt;
    };
    std::optional<math::vec3> last;
    if (const auto it = m_base.find(guid); it != m_base.end()) last = positionIn(it->second);
    if (last) points.push_back(*last);
    for (const Frame& f : m_frames)
        for (const EntityState& s : f.states) {
            if (s.guid != guid) continue;
            if (const auto p = s.exists ? positionIn(s) : std::nullopt; p && (!last || *p != *last)) {
                points.push_back(*p);
                last = p;
            }
        }
    return points;
}

} // namespace ayana::scene
