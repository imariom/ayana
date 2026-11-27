#include "ayana/core/Assert.h"

#include "ayana/core/Log.h"

#include <atomic>
#include <cstdlib>

namespace ayana {

namespace {
std::atomic<AssertHandler> g_handler{nullptr};

#ifndef NDEBUG
void breakIntoDebugger() {
#if defined(_MSC_VER)
    __debugbreak();
#elif defined(__clang__) || defined(__GNUC__)
    __builtin_debugtrap();
#endif
}
#endif
} // namespace

AssertHandler setAssertHandler(AssertHandler handler) { return g_handler.exchange(handler); }

void defaultAssertHandler(const char*, const char*, const std::source_location&) {
#ifndef NDEBUG
    breakIntoDebugger();
#endif
    std::abort();
}

namespace detail {
void assertFailed(const char* expr, const char* message, const std::source_location& where) {
    log::error("Assertion failed: ({}) {} [{}:{}]", expr, message, where.file_name(), where.line());
    AssertHandler handler = g_handler.load();
    if (handler) {
        handler(expr, message, where);
    } else {
        defaultAssertHandler(expr, message, where);
    }
}
} // namespace detail

} // namespace ayana
