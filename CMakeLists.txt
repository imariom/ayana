cmake_minimum_required(VERSION 3.28)

project(Ayana
    VERSION 0.1.0
    DESCRIPTION "Ayana 2D/3D game engine and editor"
    LANGUAGES C CXX)

if(APPLE)
    enable_language(OBJC OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# No C++20 modules here: skip CMake's module dependency scanning. On clang 18 / Linux the scan ran before generated
# headers (ayana_api.h, made by a custom command in another directory) existed and failed the build.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(AYANA_PHYSICS_3D "Build 3D physics (Jolt); off for a 2D-only engine (D-252)" ON)
option(AYANA_NAVIGATION "Build 3D navigation (Recast and Detour); needs 3D physics for the level (D-264)" ON)
option(AYANA_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(AYANA_BUILD_TESTS "Build unit tests" ON)
option(AYANA_ENABLE_TRACY "Enable Tracy profiler instrumentation" OFF)

# AddressSanitizer and UndefinedBehaviorSanitizer over everything, dependencies included (polish 6.2, D-151): the
# macos-asan / linux-asan presets, and CI's sanitizer job. Clang and GCC only.
option(AYANA_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
# ThreadSanitizer, for data races (D-206): the macos-tsan / linux-tsan presets. It can't be combined with the others.
option(AYANA_SANITIZE_THREADS "Build with ThreadSanitizer" OFF)
option(AYANA_PERF_TESTS "Register the speed and memory budgets as ctest tests (label perf; for Release, D-157)" OFF)
if(AYANA_SANITIZE)
    if(MSVC)
        message(FATAL_ERROR "AYANA_SANITIZE needs Clang or GCC")
    endif()
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
    add_link_options(-fsanitize=address,undefined)
endif()
if(AYANA_SANITIZE_THREADS)
    if(MSVC OR AYANA_SANITIZE)
        message(FATAL_ERROR "AYANA_SANITIZE_THREADS needs Clang or GCC, without AYANA_SANITIZE")
    endif()
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
    add_link_options(-fsanitize=thread)
endif()

# Platform/RHI availability: Metal on Apple, Vulkan everywhere (loaded at runtime,
# so building needs no Vulkan SDK). Without Vulkan, only Apple has a backend.
option(AYANA_RHI_VULKAN "Build the Vulkan RHI backend (loads Vulkan at runtime via volk)" ON)
# Direct3D 12 on Windows. Its shaders are compiled with the Windows SDK's compiler (cmake/FindDxc.cmake).
if(WIN32)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/FindDxc.cmake)
endif()
if(WIN32 AND AYANA_DXC)
    set(_ayana_d3d12 ON)
else()
    set(_ayana_d3d12 OFF)
    if(WIN32)
        message(STATUS "Ayana: no dxcompiler.dll in a Windows SDK, so the Direct3D 12 backend isn't built")
    endif()
endif()
option(AYANA_RHI_D3D12 "Build the Direct3D 12 RHI backend (Windows)" ${_ayana_d3d12})
if(APPLE OR AYANA_RHI_VULKAN OR AYANA_RHI_D3D12)
    set(_ayana_has_backend ON)
else()
    set(_ayana_has_backend OFF)
endif()
option(AYANA_BUILD_PLATFORM "Build the SDL3 platform layer" ${_ayana_has_backend})
option(AYANA_BUILD_RENDERER "Build render/scene modules (needs an RHI backend)" ${_ayana_has_backend})
option(AYANA_BUILD_EDITOR "Build the editor executable" ${_ayana_has_backend})
option(AYANA_BUILD_PLAYER "Build the standalone player executable" ${_ayana_has_backend})

# Out-of-tree modules (e.g. private console backends). A list of directories.
set(AYANA_EXTERNAL_MODULES "" CACHE STRING "Semicolon-separated list of external module directories")

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(Warnings)
include(Modules)
include(Dependencies)
include(Shaders)
include(Reflection)
include(DotNet)
include(Bindings)
include(Install)

if(AYANA_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(engine)

foreach(_mod_dir IN LISTS AYANA_EXTERNAL_MODULES)
    get_filename_component(_mod_name ${_mod_dir} NAME)
    add_subdirectory(${_mod_dir} ${CMAKE_BINARY_DIR}/external/${_mod_name})
endforeach()

if(AYANA_BUILD_RENDERER AND AYANA_BUILD_PLAYER)
    add_subdirectory(runtime)
    add_subdirectory(packaging)
endif()
if(AYANA_BUILD_RENDERER AND AYANA_BUILD_EDITOR)
    add_subdirectory(editor)
endif()

if(AYANA_BUILD_TESTS)
    add_subdirectory(tests)
endif()

# The reflection manifest (ayana-manifest.json in the build folder): every module's reflected types, enums and
# script API functions in one JSON file (D-053).
ayana_write_manifest()
# Bindings generated from it: the C ABI, Lua, Luau type definitions, C#, C++ module headers (D-054).
ayana_generate_bindings()
if(TARGET Luau.Analysis)
    add_subdirectory(tools/luau-check)
endif()
# Every program on Windows takes file names as UTF-8, whatever language the system is in (D-384).
if(WIN32)
    foreach(_program ayana-player ayana-build ayana-editor ayana-mcp ayana-luau-check ayana_tests ayana_gpu_tests ayana_editor_tests ayana_http_tests
                     ayana_dotnet_tests ayana_module_tests)
        if(TARGET ${_program})
            target_sources(${_program} PRIVATE ${PROJECT_SOURCE_DIR}/cmake/windows/utf8.manifest)
        endif()
    endforeach()
endif()
ayana_install()
