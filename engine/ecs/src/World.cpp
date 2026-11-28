#include <ayana/ecs/World.h>

namespace ayana::ecs {

World::World(const World& other)
    : m_slots(other.m_slots), m_free(other.m_free), m_byGuid(other.m_byGuid), m_alive(other.m_alive) {
    m_pools.reserve(other.m_pools.size());
    for (const auto& p : other.m_pools) m_pools.push_back(p ? p->clone() : nullptr);
}

World& World::operator=(const World& other) {
    if (this != &other) {
        World copy(other);
        *this = std::move(copy);
    }
    return *this;
}

Entity World::createSlot(const Guid& guid) {
    u32 index;
    if (!m_free.empty()) {
        index = m_free.back();
        m_free.pop_back();
    } else {
        AYANA_VERIFY(m_slots.size() < Entity::kInvalidIndex, "too many entities");
        index = static_cast<u32>(m_slots.size());
        m_slots.emplace_back();
    }
    Slot& slot = m_slots[index];
    slot.alive = true;
    slot.guid = guid;
    m_byGuid.emplace(guid, index);
    ++m_alive;
    return Entity{index, slot.generation};
}

Entity World::create() {
    // A random 128-bit collision is practically impossible, but a World is
    // cheap to check and the guarantee is worth it.
    Guid guid = Guid::generate();
    while (m_byGuid.contains(guid)) guid = Guid::generate();
    return createSlot(guid);
}

Entity World::create(const Guid& guid) {
    if (guid.isNull() || m_byGuid.contains(guid)) return kNullEntity;
    return createSlot(guid);
}

void World::destroy(Entity e) {
    if (!alive(e)) return;
    for (auto& p : m_pools) {
        if (p) p->remove(e);
    }
    Slot& slot = m_slots[e.index];
    m_byGuid.erase(slot.guid);
    slot.alive = false;
    slot.guid = {};
    // Skip generation 0 on wrap-around so a zero-initialized handle never matches.
    if (++slot.generation == 0) slot.generation = 1;
    m_free.push_back(e.index);
    --m_alive;
}

Entity World::find(const Guid& guid) const {
    const auto it = m_byGuid.find(guid);
    if (it == m_byGuid.end()) return kNullEntity;
    return Entity{it->second, m_slots[it->second].generation};
}

void World::clear() {
    for (u32 i = 0; i < m_slots.size(); ++i) {
        if (m_slots[i].alive) destroy(Entity{i, m_slots[i].generation});
    }
}

} // namespace ayana::ecs
