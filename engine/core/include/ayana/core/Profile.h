#pragma once

// Profiling hooks: named scopes for the editor's Profiler panel (Profiler.h, always built in), and for Tracy when the
// build is configured with -DAYANA_ENABLE_TRACY=ON, which defines AYANA_PROFILING and links the Tracy client.
//   AYANA_PROFILE_SCOPE("Tilemaps");                 // counts as whatever it's inside
//   AYANA_PROFILE_SCOPE_IN(Physics, "Physics 2D");   // a ProfileGroup
// Names must be string literals (they're kept as pointers until the frame ends).

#include "ayana/core/Profiler.h"

#define AYANA_PROFILE_JOIN2(a, b) a##b
#define AYANA_PROFILE_JOIN(a, b) AYANA_PROFILE_JOIN2(a, b)
#define AYANA_PROFILE_LOCAL(...) const ::ayana::ProfileScope AYANA_PROFILE_JOIN(profileScope_, __LINE__)(__VA_ARGS__)

#if defined(AYANA_PROFILING) && AYANA_PROFILING
#include <tracy/Tracy.hpp>
#define AYANA_PROFILE_FRAME() FrameMark
#define AYANA_PROFILE_SCOPE(name) ZoneScopedN(name); AYANA_PROFILE_LOCAL(name)
#define AYANA_PROFILE_SCOPE_IN(group, name) ZoneScopedN(name); AYANA_PROFILE_LOCAL(name, ::ayana::ProfileGroup::group)
#define AYANA_PROFILE_FUNCTION() ZoneScoped
#define AYANA_PROFILE_THREAD_NAME(name) tracy::SetThreadName(name)
#else
#define AYANA_PROFILE_FRAME() ((void)0)
#define AYANA_PROFILE_SCOPE(name) AYANA_PROFILE_LOCAL(name)
#define AYANA_PROFILE_SCOPE_IN(group, name) AYANA_PROFILE_LOCAL(name, ::ayana::ProfileGroup::group)
#define AYANA_PROFILE_FUNCTION() ((void)0)
#define AYANA_PROFILE_THREAD_NAME(name) ((void)(name))
#endif
