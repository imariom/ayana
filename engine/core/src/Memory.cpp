#include "ayana/core/Memory.h"

#include "ayana/core/Assert.h"

namespace ayana {

LinearArena::LinearArena(usize capacityBytes)
    : m_memory(std::make_unique<std::byte[]>(capacityBytes)), m_capacity(capacityBytes) {}

void* LinearArena::allocate(usize size, usize alignment) {
    AYANA_ASSERT(isPowerOfTwo(alignment), "alignment must be a power of two");
    const auto base = reinterpret_cast<std::uintptr_t>(m_memory.get());
    const usize aligned = alignUp(base + m_offset, alignment) - base;
    if (aligned + size > m_capacity) return nullptr;
    m_offset = aligned + size;
    return m_memory.get() + aligned;
}

} // namespace ayana
