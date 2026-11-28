#pragma once

#include <ayana/core/Guid.h>
#include <ayana/ecs/Entity.h>
#include <ayana/ecs/Pool.h>

#include <memory>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace ayana::ecs {

template <class... Ts>
class View;

// A set of entities and their components (D-028: our own small sparse-set ECS).
//
// * Entities are index + generation handles. Each one also has a persistent
//   Guid that survives saving, loading and copying.
// * Each component type lives in its own Pool (a sparse set), so adding,
//   removing and looking up a component is O(1) and iterating one type is a
//   walk over a packed array.
// * Iteration order is deterministic: it depends only on the sequence of
//   operations performed, never on addresses, hashing or timing.
// * A World is copyable (a deep copy: same handles, same Guids). Play mode and
//   undo snapshots rely on that.
//
// Pointer stability: references returned by add/get stay valid until the next
// add or remove of the same component type (pools are vectors).
//
// Not thread-safe: one thread mutates a World at a time.
class World {
public:
    World() = default;
    ~World() = default;
    World(const World& other);
    World& operator=(const World& other);
    World(World&&) noexcept = default;
    World& operator=(World&&) noexcept = default;

    // ---- Entities ----

    Entity create();
    // Creates an entity with a known Guid (loading, undo). Returns kNullEntity
    // if the Guid is null or already used in this World.
    Entity create(const Guid& guid);
    // Destroys the entity and all its components. Stale or null handles are ignored.
    void destroy(Entity e);
    bool alive(Entity e) const {
        return e.index < m_slots.size() && m_slots[e.index].alive && m_slots[e.index].generation == e.generation;
    }
    // The entity's Guid, or a null Guid if it isn't alive.
    Guid guid(Entity e) const { return alive(e) ? m_slots[e.index].guid : Guid{}; }
    Entity find(const Guid& guid) const;
    // Number of live entities.
    usize size() const { return m_alive; }
    // Destroys every entity. Handles issued before stay dead.
    void clear();

    // Calls f(Entity) for each live entity in index order.
    template <class F>
    void eachEntity(F&& f) const {
        for (u32 i = 0; i < m_slots.size(); ++i) {
            if (m_slots[i].alive) f(Entity{i, m_slots[i].generation});
        }
    }

    // ---- Components ----

    // Adds a component (the entity must be alive and not have one already).
    template <Component T, class... Args>
    T& add(Entity e, Args&&... args) {
        AYANA_VERIFY(alive(e), "add() on a dead entity");
        return pool<T>().emplace(e, std::forward<Args>(args)...);
    }

    // Returns the existing component, or adds one built from args.
    template <Component T, class... Args>
    T& getOrAdd(Entity e, Args&&... args) {
        if (T* existing = tryGet<T>(e)) return *existing;
        return add<T>(e, std::forward<Args>(args)...);
    }

    template <Component T>
    T* tryGet(Entity e) {
        Pool<T>* p = findPool<T>();
        return p ? p->find(e) : nullptr;
    }
    template <Component T>
    const T* tryGet(Entity e) const {
        const Pool<T>* p = findPool<T>();
        return p ? p->find(e) : nullptr;
    }

    template <Component T>
    T& get(Entity e) {
        T* c = tryGet<T>(e);
        AYANA_VERIFY(c != nullptr, "get(): entity doesn't have this component");
        return *c;
    }
    template <Component T>
    const T& get(Entity e) const {
        const T* c = tryGet<T>(e);
        AYANA_VERIFY(c != nullptr, "get(): entity doesn't have this component");
        return *c;
    }

    template <Component T>
    bool has(Entity e) const {
        const Pool<T>* p = findPool<T>();
        return p && p->contains(e);
    }

    // Removes the component if present. Returns whether it was.
    template <Component T>
    bool remove(Entity e) {
        Pool<T>* p = findPool<T>();
        return p && p->remove(e);
    }

    // Number of entities that have T.
    template <Component T>
    usize count() const {
        const Pool<T>* p = findPool<T>();
        return p ? p->size() : 0;
    }

    // Entities that have all of Ts. See View for iteration rules.
    template <Component... Ts>
        requires(sizeof...(Ts) > 0)
    View<Ts...> view() {
        return View<Ts...>(*this);
    }

    // The pool for T, or null if no entity has ever had a T in this World.
    template <Component T>
    Pool<T>* findPool() {
        const ComponentId id = componentId<T>();
        return id < m_pools.size() ? static_cast<Pool<T>*>(m_pools[id].get()) : nullptr;
    }
    template <Component T>
    const Pool<T>* findPool() const {
        const ComponentId id = componentId<T>();
        return id < m_pools.size() ? static_cast<const Pool<T>*>(m_pools[id].get()) : nullptr;
    }

private:
    struct Slot {
        Guid guid;
        u32 generation = 1;
        bool alive = false;
    };

    template <Component T>
    Pool<T>& pool() {
        const ComponentId id = componentId<T>();
        if (id >= m_pools.size()) m_pools.resize(static_cast<usize>(id) + 1);
        if (!m_pools[id]) m_pools[id] = std::make_unique<Pool<T>>();
        return static_cast<Pool<T>&>(*m_pools[id]);
    }

    Entity createSlot(const Guid& guid);

    std::vector<Slot> m_slots;
    std::vector<u32> m_free; // dead slot indices, reused last-in first-out
    std::unordered_map<Guid, u32> m_byGuid;
    std::vector<std::unique_ptr<PoolBase>> m_pools; // indexed by ComponentId
    usize m_alive = 0;
};

// Iterates the entities that have every component in Ts.
//
// It walks the smallest of the pools, from its last slot to its first, and
// skips entities missing any of the other components. Walking backwards makes
// two common changes safe during each():
//   * removing a component from, or destroying, the *current* entity;
//   * adding components or creating entities (new slots are never visited).
// Destroying or removing components of *other* entities while iterating is not
// safe; collect them and do it afterwards.
template <class... Ts>
class View {
public:
    explicit View(World& world) : m_world(world) {}

    // f(Entity, Ts&...) or f(Ts&...)
    template <class F>
    void each(F&& f) {
        // Look the pools up once; if any is missing, nothing can match.
        const std::tuple<Pool<Ts>*...> pools{m_world.findPool<Ts>()...};
        if (!std::apply([](auto*... p) { return (p && ...); }, pools)) return;
        const PoolBase* driver = nullptr;
        std::apply([&](auto*... p) { ((driver = !driver || p->size() < driver->size() ? p : driver), ...); }, pools);

        for (usize i = driver->size(); i-- > 0;) {
            if (i >= driver->size()) continue; // the callback removed more than one entry
            const Entity e = driver->entities()[i];
            const std::tuple<Ts*...> comps{std::get<Pool<Ts>*>(pools)->find(e)...};
            if (!std::apply([](auto*... c) { return (c && ...); }, comps)) continue;
            if constexpr (std::is_invocable_v<F, Entity, Ts&...>) {
                f(e, *std::get<Ts*>(comps)...);
            } else {
                f(*std::get<Ts*>(comps)...);
            }
        }
    }

    // Number of matching entities (walks the smallest pool).
    usize count() {
        usize n = 0;
        each([&](Entity, Ts&...) { ++n; });
        return n;
    }

private:
    World& m_world;
};

} // namespace ayana::ecs
