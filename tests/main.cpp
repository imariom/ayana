#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

// ThreadSanitizer (the *-tsan presets): GameNetworkingSockets 1.6 looks at a count without its lock to turn a full queue away early, and again
// with it before it adds anything. That one place only: everything else in it is watched.
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define AYANA_TSAN 1
#endif
#endif
#if defined(AYANA_TSAN) || defined(__SANITIZE_THREAD__)
extern "C" const char* __tsan_default_suppressions();
extern "C" const char* __tsan_default_suppressions() { return "race_top:CSteamNetworkConnectionBase::AllocateNewRecvMessage\n"; }
#endif
