#pragma once

#include "ayana/core/Assert.h"
#include "ayana/rhi/Types.h"

#include <vector>

namespace ayana::rhi {

// Generational slot pool used by backends to map handles to objects.
template <typename H, typename T>
class HandlePool {
public:
    HandlePool() { m_slots.emplace_back(); } // slot 0 = null handle

    H add(T&& value) {
        u32 index;
        if (!m_free.empty()) {
            index = m_free.back();
            m_free.pop_back();
        } else {
            index = static_cast<u32>(m_slots.size());
            m_slots.emplace_back();
        }
        Slot& s = m_slots[index];
        s.value = std::move(value);
        s.alive = true;
        return H{index, s.generation};
    }

    T* get(H h) {
        if (h.index == 0 || h.index >= m_slots.size()) return nullptr;
        Slot& s = m_slots[h.index];
        return (s.alive && s.generation == h.generation) ? &s.value : nullptr;
    }
    const T* get(H h) const { return const_cast<HandlePool*>(this)->get(h); }

    // Removes the object and returns it (so the caller can release it).
    T take(H h) {
        T* p = get(h);
        AYANA_VERIFY(p != nullptr, "invalid or stale RHI handle");
        Slot& s = m_slots[h.index];
        T out = std::move(s.value);
        s.value = T{};
        s.alive = false;
        ++s.generation;
        m_free.push_back(h.index);
        return out;
    }

    template <typename F>
    void forEach(F&& fn) {
        for (Slot& s : m_slots)
            if (s.alive) fn(s.value);
    }

private:
    struct Slot {
        T value{};
        u32 generation = 1;
        bool alive = false;
    };
    std::vector<Slot> m_slots;
    std::vector<u32> m_free;
};

} // namespace ayana::rhi
