#pragma once

#include "ayana/core/Types.h"

#include <memory>
#include <new>
#include <utility>

namespace ayana {

constexpr usize alignUp(usize value, usize alignment) { return (value + alignment - 1) & ~(alignment - 1); }
constexpr bool isPowerOfTwo(usize v) { return v != 0 && (v & (v - 1)) == 0; }

// Bump allocator over a fixed block. Allocation is a pointer bump; memory is
// released all at once with reset() or back to a marker with rewind().
// Objects created with create<T>() do not get their destructors run.
// Not thread-safe; use one arena per thread or per frame.
class LinearArena {
public:
    explicit LinearArena(usize capacityBytes);
    LinearArena(const LinearArena&) = delete;
    LinearArena& operator=(const LinearArena&) = delete;

    // Returns nullptr when the arena is full.
    void* allocate(usize size, usize alignment = alignof(std::max_align_t));

    template <typename T, typename... Args>
    T* create(Args&&... args) {
        void* p = allocate(sizeof(T), alignof(T));
        return p ? new (p) T(std::forward<Args>(args)...) : nullptr;
    }

    usize marker() const { return m_offset; }
    void rewind(usize marker) { m_offset = marker <= m_offset ? marker : m_offset; }
    void reset() { m_offset = 0; }

    usize used() const { return m_offset; }
    usize capacity() const { return m_capacity; }

private:
    std::unique_ptr<std::byte[]> m_memory;
    usize m_capacity;
    usize m_offset = 0;
};

} // namespace ayana
