#pragma once

// Profiling hooks. They compile to nothing unless the build is configured
// with -DAYANA_ENABLE_TRACY=ON, which defines AYANA_PROFILING and links the
// Tracy client.

#if defined(AYANA_PROFILING) && AYANA_PROFILING
#include <tracy/Tracy.hpp>
#define AYANA_PROFILE_FRAME() FrameMark
#define AYANA_PROFILE_SCOPE(name) ZoneScopedN(name)
#define AYANA_PROFILE_FUNCTION() ZoneScoped
#define AYANA_PROFILE_THREAD_NAME(name) tracy::SetThreadName(name)
#else
#define AYANA_PROFILE_FRAME() ((void)0)
#define AYANA_PROFILE_SCOPE(name) ((void)0)
#define AYANA_PROFILE_FUNCTION() ((void)0)
#define AYANA_PROFILE_THREAD_NAME(name) ((void)(name))
#endif
