#pragma once

#include <ayana/core/Types.h>

#include <compare>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace ayana {

// A 128-bit globally unique id (random, RFC 4122 version 4 layout). Used for
// things that must keep their identity across saves, copies and renames:
// entities, and (from M2 step 8) assets.
//
// Text form: 32 lowercase hex digits, no dashes ("3f2a...e1"). It's compact,
// diff-friendly and safe in any file format. parse() also accepts the dashed
// 8-4-4-4-12 form.
struct Guid {
    u64 hi = 0;
    u64 lo = 0;

    // A new random id. Thread-safe.
    static Guid generate();
    static std::optional<Guid> parse(std::string_view text);

    std::string toString() const;
    constexpr bool isNull() const { return hi == 0 && lo == 0; }
    constexpr explicit operator bool() const { return !isNull(); }

    friend constexpr auto operator<=>(const Guid&, const Guid&) = default;
};

} // namespace ayana

template <>
struct std::hash<ayana::Guid> {
    std::size_t operator()(const ayana::Guid& g) const noexcept {
        // The bits are already random; fold the halves.
        return static_cast<std::size_t>(g.hi ^ (g.lo * 0x9E3779B97F4A7C15ull));
    }
};
