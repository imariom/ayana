#pragma once

#include <ayana/core/Assert.h>
#include <ayana/ecs/Entity.h>

#include <concepts>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace ayana::ecs {

// Type-erased part of a component pool: a sparse set of entities.
//
//   sparse[entity.index] -> slot in dense (or kNoSlot)
//   dense[slot]          -> the entity stored in that slot
//
// Membership, insertion and removal are O(1). Removal swaps the last slot into
// the removed one, so slot order is deterministic (it depends only on the
// sequence of operations) but is not insertion order.
class PoolBase {
public:
    static constexpr u32 kNoSlot = 0xFFFFFFFFu;

    virtual ~PoolBase() = default;

    bool contains(Entity e) const {
        const u32 slot = slotOf(e.index);
        return slot != kNoSlot && m_dense[slot] == e;
    }
    usize size() const { return m_dense.size(); }
    bool empty() const { return m_dense.empty(); }
    std::span<const Entity> entities() const { return m_dense; }

    // Removes e's component if it has one. Returns whether it did.
    virtual bool remove(Entity e) = 0;
    virtual void clear() = 0;
    virtual std::unique_ptr<PoolBase> clone() const = 0;

protected:
    PoolBase() = default;
    PoolBase(const PoolBase&) = default;
    PoolBase& operator=(const PoolBase&) = default;

    u32 slotOf(u32 index) const { return index < m_sparse.size() ? m_sparse[index] : kNoSlot; }

    u32 pushEntity(Entity e) {
        if (e.index >= m_sparse.size()) m_sparse.resize(static_cast<usize>(e.index) + 1, kNoSlot);
        const u32 slot = static_cast<u32>(m_dense.size());
        m_sparse[e.index] = slot;
        m_dense.push_back(e);
        return slot;
    }

    // Swap-removes the entity in `slot`; the caller moves its data the same way.
    void popEntity(u32 slot) {
        const u32 last = static_cast<u32>(m_dense.size() - 1);
        m_sparse[m_dense[slot].index] = kNoSlot;
        if (slot != last) {
            m_dense[slot] = m_dense[last];
            m_sparse[m_dense[slot].index] = slot;
        }
        m_dense.pop_back();
    }

    void clearEntities() {
        m_sparse.clear();
        m_dense.clear();
    }

    std::vector<u32> m_sparse;
    std::vector<Entity> m_dense;
};

// Components must be copyable (World copies are how Play mode and undo
// snapshot a scene) and movable (pools swap-remove).
template <class T>
concept Component = std::is_object_v<T> && !std::is_const_v<T> && std::copy_constructible<T> &&
                    std::is_move_assignable_v<T>;

template <Component T>
class Pool final : public PoolBase {
public:
    Pool() = default;

    template <class... Args>
    T& emplace(Entity e, Args&&... args) {
        AYANA_ASSERT(!contains(e), "entity already has this component");
        if constexpr (std::is_aggregate_v<T>) {
            m_data.push_back(T{std::forward<Args>(args)...});
        } else {
            m_data.emplace_back(std::forward<Args>(args)...);
        }
        pushEntity(e);
        return m_data.back();
    }

    T* find(Entity e) {
        const u32 slot = slotOf(e.index);
        return slot != kNoSlot && m_dense[slot] == e ? &m_data[slot] : nullptr;
    }
    const T* find(Entity e) const { return const_cast<Pool*>(this)->find(e); }

    bool remove(Entity e) override {
        const u32 slot = slotOf(e.index);
        if (slot == kNoSlot || m_dense[slot] != e) return false;
        const usize last = m_data.size() - 1;
        if (slot != last) m_data[slot] = std::move(m_data[last]);
        m_data.pop_back();
        popEntity(slot);
        return true;
    }

    void clear() override {
        m_data.clear();
        clearEntities();
    }

    std::unique_ptr<PoolBase> clone() const override { return std::unique_ptr<PoolBase>(new Pool(*this)); }

    // Components in slot order, parallel to entities().
    std::span<T> data() { return m_data; }
    std::span<const T> data() const { return m_data; }

private:
    Pool(const Pool&) = default;

    std::vector<T> m_data;
};

} // namespace ayana::ecs
