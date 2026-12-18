add_library(ayana_core STATIC
    src/Assert.cpp
    src/CrashReport.cpp
    src/Debugger.cpp
    src/Diagnostic.cpp
    src/Files.cpp
    src/FrameStats.cpp
    src/Guid.cpp
    src/JobSystem.cpp
    src/Log.cpp
    src/Memory.cpp
    src/Paths.cpp
    src/Profiler.cpp
    src/ShaderCode.cpp
    src/Time.cpp
    src/Version.cpp)
add_library(ayana::core ALIAS ayana_core)
target_include_directories(ayana_core PUBLIC include)
target_compile_features(ayana_core PUBLIC cxx_std_20)
target_compile_definitions(ayana_core PUBLIC
    AYANA_VERSION_STRING="${PROJECT_VERSION}")
find_package(Threads REQUIRED)
target_link_libraries(ayana_core PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(ayana_core PRIVATE dbghelp) # minidumps (CrashReport.cpp)
endif()
if(AYANA_ENABLE_TRACY)
    target_compile_definitions(ayana_core PUBLIC AYANA_PROFILING=1)
    target_link_libraries(ayana_core PUBLIC Tracy::TracyClient)
endif()
ayana_set_warnings(ayana_core)
