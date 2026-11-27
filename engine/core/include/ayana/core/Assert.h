#pragma once

#include <source_location>

// Assertion macros.
//   AYANA_ASSERT(cond, msg)  checked in debug builds only (compiled out with NDEBUG)
//   AYANA_VERIFY(cond, msg)  always evaluated and checked
//   AYANA_UNREACHABLE()      marks code that must never run
// A failed check logs an error and calls the active assert handler. The
// default handler breaks into the debugger and aborts; tests install their
// own handler to observe failures.

namespace ayana {

using AssertHandler = void (*)(const char* expr, const char* message, const std::source_location& where);

// Installs a handler and returns the previous one. Pass nullptr to restore the default.
AssertHandler setAssertHandler(AssertHandler handler);

[[noreturn]] void defaultAssertHandler(const char* expr, const char* message, const std::source_location& where);

namespace detail {
void assertFailed(const char* expr, const char* message,
                  const std::source_location& where = std::source_location::current());
}

} // namespace ayana

#define AYANA_VERIFY(cond, msg)                                                                              \
    do {                                                                                                     \
        if (!(cond)) [[unlikely]]                                                                            \
            ::ayana::detail::assertFailed(#cond, msg);                                                       \
    } while (false)

#ifdef NDEBUG
#define AYANA_ASSERT(cond, msg) ((void)0)
#else
#define AYANA_ASSERT(cond, msg) AYANA_VERIFY(cond, msg)
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#define AYANA_DETAIL_UNREACHABLE() __assume(0)
#else
#define AYANA_DETAIL_UNREACHABLE() __builtin_unreachable()
#endif

#define AYANA_UNREACHABLE()                                                                                  \
    do {                                                                                                     \
        ::ayana::detail::assertFailed("unreachable", "reached code marked unreachable");                    \
        AYANA_DETAIL_UNREACHABLE();                                                                          \
    } while (false)
