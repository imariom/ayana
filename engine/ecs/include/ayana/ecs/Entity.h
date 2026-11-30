#pragma once

#include <ayana/core/Types.h>

#include <atomic>
#include <functional>

namespace ayana::ecs {

// A handle to an entity in a World: a slot index plus the slot's generation.
// When an entity is destroyed its slot's generation goes up, so old handles
// to it stop being alive() even after the slot is reused. Handles are only
// meaningful within one World (and its copies); use the entity's Guid to
// refer to it across saves.
struct Entity {
    static constexpr u32 kInvalidIndex = 0xFFFFFFFFu;

    u32 index = kInvalidIndex;
    u32 generation = 0;

    constexpr bool isNull() const { return index == kInvalidIndex; }
    constexpr explicit operator bool() const { return !isNull(); }
    constexpr u64 bits() const { return (static_cast<u64>(generation) << 32) | index; }
    static constexpr Entity fromBits(u64 bits) {
        return {static_cast<u32>(bits & 0xFFFFFFFFu), static_cast<u32>(bits >> 32)};
    }

    friend constexpr bool operator==(const Entity&, const Entity&) = default;
};

inline constexpr Entity kNullEntity{};

// A small integer per component type, assigned on first use. It is only an
// index into the World's pool table; nothing observable depends on its value.
using ComponentId = u32;

namespace detail {
inline ComponentId nextComponentId() {
    static std::atomic<ComponentId> next{0};
    return next.fetch_add(1, std::memory_order_relaxed);
}
} // namespace detail

template <class T>
ComponentId componentId() {
    static const ComponentId id = detail::nextComponentId();
    return id;
}

} // namespace ayana::ecs

template <>
struct std::hash<ayana::ecs::Entity> {
    std::size_t operator()(const ayana::ecs::Entity& e) const noexcept { return std::hash<ayana::u64>{}(e.bits()); }
};
