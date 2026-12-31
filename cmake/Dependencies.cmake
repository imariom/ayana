# Third-party dependencies, all pinned to an exact tag, commit or hashed archive.
# See THIRD_PARTY_NOTICES.md for licenses and docs/DECISIONS.md for why CPM.

if(NOT DEFINED CPM_SOURCE_CACHE AND DEFINED ENV{CPM_SOURCE_CACHE})
    set(CPM_SOURCE_CACHE $ENV{CPM_SOURCE_CACHE})
endif()
include(${CMAKE_CURRENT_LIST_DIR}/CPM.cmake)

# --- doctest (MIT) ----------------------------------------------------------
if(AYANA_BUILD_TESTS)
    CPMAddPackage(
        NAME doctest
        GITHUB_REPOSITORY doctest/doctest
        GIT_TAG v2.5.3
        DOWNLOAD_ONLY YES)
    if(doctest_ADDED)
        add_library(ayana_doctest INTERFACE)
        target_include_directories(ayana_doctest SYSTEM INTERFACE ${doctest_SOURCE_DIR})
        add_library(doctest::doctest ALIAS ayana_doctest)
    endif()
endif()

# --- Tracy (BSD-3-Clause), only when profiling is enabled -------------------
if(AYANA_ENABLE_TRACY)
    CPMAddPackage(
        NAME tracy
        GITHUB_REPOSITORY wolfpld/tracy
        GIT_TAG v0.15.0
        OPTIONS "TRACY_ENABLE ON" "TRACY_ON_DEMAND ON")
    if(TARGET TracyClient)
        set_target_properties(TracyClient PROPERTIES SYSTEM ON)
        ayana_disable_warnings(TracyClient)
    endif()
endif()

# --- SDL3 (zlib) -------------------------------------------------------------
if(AYANA_BUILD_PLATFORM)
    CPMAddPackage(
        NAME SDL3
        GITHUB_REPOSITORY libsdl-org/SDL
        GIT_TAG release-3.4.20
        OPTIONS
            "SDL_SHARED OFF"
            "SDL_STATIC ON"
            "SDL_TEST_LIBRARY OFF"
            "SDL_TESTS OFF"
            "SDL_EXAMPLES OFF"
            "SDL_INSTALL OFF"
            "SDL_WERROR OFF")
endif()

# --- Slang shader compiler (Apache-2.0 WITH LLVM-exception) --
# Prebuilt release archive per host, pinned by SHA256. `slangc` and its runtime
# libraries compile the engine's shaders at build time, and ship with the editor
# for the projects' own (D-354). A game has nothing from Slang.
set(AYANA_SLANG_VERSION 2026.23)
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        set(_slang_pkg macos-aarch64)
        set(_slang_sha 74cf600026e89e714540d07e200d59c9496be773b95fc39fe2495e8684216d88)
    else()
        set(_slang_pkg macos-x86_64)
        set(_slang_sha 117c88cdaf397fe1971a9d34c7358fa5defb054de1e42017ad6f179d8a134291)
    endif()
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        set(_slang_pkg linux-aarch64)
        set(_slang_sha a1c0e8acaf3fe41eb3d4decec4148b7ed9192ee321e75b4bf505ac3af0233aea)
    else()
        set(_slang_pkg linux-x86_64)
        set(_slang_sha 04b9bb43ec35431dac1d2edf3579885cdc2275be10b5d4e5f9581274f9243331)
    endif()
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(_slang_pkg windows-x86_64)
    set(_slang_sha 27c4cd0f28f93e08e83aa6d454a6fa31feaf4a68bc01fa975373baa295d9331b)
endif()

if(AYANA_BUILD_RENDERER AND DEFINED _slang_pkg)
    CPMAddPackage(
        NAME slang_bin
        URL https://github.com/shader-slang/slang/releases/download/v${AYANA_SLANG_VERSION}/slang-${AYANA_SLANG_VERSION}-${_slang_pkg}.tar.gz
        URL_HASH SHA256=${_slang_sha}
        DOWNLOAD_ONLY YES)
    find_program(AYANA_SLANGC slangc PATHS ${slang_bin_SOURCE_DIR}/bin NO_DEFAULT_PATH REQUIRED)
    message(STATUS "Ayana: slangc = ${AYANA_SLANGC}")
endif()

# --- DirectX Shader Compiler (NCSA; Microsoft's terms come with it) --
# Makes Direct3D 12's shaders (DXIL) out of what Slang gives it: the engine's at build time, and in the editor for
# the projects' own, so it ships with the editor on Windows (D-387). A game has nothing from it. AYANA_DXC is the
# folder of dxcompiler.dll and dxil.dll, for the same processor as slangc's.
if(AYANA_BUILD_RENDERER AND AYANA_RHI_D3D12)
    CPMAddPackage(
        NAME dxc_bin
        URL https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.10.2611/dxc_2026_11_26.zip
        URL_HASH SHA256=c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113
        DOWNLOAD_ONLY YES)
    set(AYANA_DXC ${dxc_bin_SOURCE_DIR}/bin/x64)
    if(NOT EXISTS ${AYANA_DXC}/dxcompiler.dll OR NOT EXISTS ${AYANA_DXC}/dxil.dll)
        message(FATAL_ERROR "Ayana: no dxcompiler.dll and dxil.dll in ${AYANA_DXC}")
    endif()
    message(STATUS "Ayana: DXC = ${AYANA_DXC}")
endif()

# --- metal-cpp (Apache-2.0) --------------------------------------------------
if(APPLE AND AYANA_BUILD_RENDERER)
    CPMAddPackage(
        NAME metal_cpp
        URL https://developer.apple.com/metal/cpp/files/metal-cpp_26.zip
        URL_HASH SHA256=4df3c078b9aadcb516212e9cb03004cbc5ce9a3e9c068fa3144d021db585a3a4
        DOWNLOAD_ONLY YES)
    add_library(ayana_metal_cpp INTERFACE)
    target_include_directories(ayana_metal_cpp SYSTEM INTERFACE ${metal_cpp_SOURCE_DIR})
    target_link_libraries(ayana_metal_cpp INTERFACE
        "-framework Foundation" "-framework Metal" "-framework QuartzCore")
    add_library(metal_cpp::metal_cpp ALIAS ayana_metal_cpp)
endif()

# --- stb (MIT / public domain): stb_image (asset import), stb_image_write -------
# stb has no release tags; pinned to an exact commit.
if(TRUE)
    CPMAddPackage(
        NAME stb
        GITHUB_REPOSITORY nothings/stb
        GIT_TAG 6b5799bae8a1fe3792691ef4b72ae26434c3e799
        DOWNLOAD_ONLY YES)
    add_library(ayana_stb INTERFACE)
    target_include_directories(ayana_stb SYSTEM INTERFACE ${stb_SOURCE_DIR})
    add_library(stb::stb ALIAS ayana_stb)
endif()

# --- Dear ImGui, docking branch release tag (MIT) ----------------------------
if(AYANA_BUILD_EDITOR)
    # One small local patch (docs/DECISIONS.md D-016): a callback that lets the
    # editor give dock splitters per-panel limits, so dragging stops smoothly.
    CPMAddPackage(
        NAME imgui
        GITHUB_REPOSITORY ocornut/imgui
        GIT_TAG v1.93.1-docking
        DOWNLOAD_ONLY YES
        PATCHES ${CMAKE_CURRENT_LIST_DIR}/patches/imgui-dock-splitter-limits.patch)
endif()

# --- nlohmann/json 3.12.0 (MIT): JSON for the editor's MCP server and ayana-mcp (D-166) ---
# Editor-only (D-043): the player and the engine libraries never link it. Header-only; the release archive is
# pinned by SHA256.
if(AYANA_BUILD_EDITOR)
    CPMAddPackage(
        NAME nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
        URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
        DOWNLOAD_ONLY YES)
    add_library(ayana_json INTERFACE)
    target_include_directories(ayana_json SYSTEM INTERFACE ${nlohmann_json_SOURCE_DIR}/single_include)
    add_library(nlohmann::json ALIAS ayana_json)
endif()

# --- Box2D v3 (MIT): 2D physics ---------------------------------------------------
CPMAddPackage(
    NAME box2d
    GITHUB_REPOSITORY erincatto/box2d
    GIT_TAG v3.2.0
    OPTIONS
        "BOX2D_SAMPLES OFF"
        "BOX2D_BENCHMARKS OFF"
        "BOX2D_DOCS OFF"
        "BOX2D_UNIT_TESTS OFF"
        "BOX2D_PROFILE OFF"
        "BOX2D_VALIDATE OFF")
if(TARGET box2d)
    set_target_properties(box2d PROPERTIES SYSTEM ON)
    ayana_disable_warnings(box2d)
endif()

# --- bc7enc_rdo (MIT): makes BC7 and BC5 textures at import ------------------------------
# It has no releases: the latest commit of 2026-07-30. Only its encoders, and a decoder for the tests, are built, always optimized: a debug build of ours would
# otherwise take minutes for what takes seconds.
CPMAddPackage(
    NAME bc7enc
    GITHUB_REPOSITORY richgel999/bc7enc_rdo
    GIT_TAG b9438627eef73a1157e84201b6fa6eb2ffd6d9f0
    DOWNLOAD_ONLY YES)
add_library(bc7enc STATIC ${bc7enc_SOURCE_DIR}/bc7enc.cpp ${bc7enc_SOURCE_DIR}/bc7decomp.cpp ${bc7enc_SOURCE_DIR}/rgbcx.cpp)
target_include_directories(bc7enc SYSTEM PUBLIC ${bc7enc_SOURCE_DIR})
ayana_disable_warnings(bc7enc)
if(NOT MSVC)
    target_compile_options(bc7enc PRIVATE -O2)
endif()

# --- meshoptimizer (MIT): simpler versions of models, at import --------------------------
CPMAddPackage(
    NAME meshoptimizer
    GITHUB_REPOSITORY zeux/meshoptimizer
    GIT_TAG v1.3
    EXCLUDE_FROM_ALL YES
    SYSTEM YES)
ayana_disable_warnings(meshoptimizer)
if(NOT MSVC)
    target_compile_options(meshoptimizer PRIVATE -O2) # in debug builds too, as bc7enc
endif()

# --- Jolt Physics (MIT): 3D physics, only with AYANA_PHYSICS_3D ---------------------
# Without its debug drawing, profiler, object streams and compute shaders, and for any x64 processor of the last 15 years. The
# same results on every platform, so a test or a replay can rely on them.
if(AYANA_PHYSICS_3D AND AYANA_BUILD_RENDERER)
    CPMAddPackage(
        NAME JoltPhysics
        GITHUB_REPOSITORY jrouwe/JoltPhysics
        GIT_TAG v5.7.0
        SOURCE_SUBDIR Build
        EXCLUDE_FROM_ALL YES
        OPTIONS
            "CROSS_PLATFORM_DETERMINISTIC ON"
            "CPP_RTTI_ENABLED ON"
            "CPP_EXCEPTIONS_ENABLED ON"
            "INTERPROCEDURAL_OPTIMIZATION OFF"
            "ENABLE_ALL_WARNINGS OFF"
            "ENABLE_OBJECT_STREAM OFF"
            "ENABLE_INSTALL OFF"
            "OVERRIDE_CXX_FLAGS OFF"
            "GENERATE_DEBUG_SYMBOLS OFF"
            "DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF"
            "PROFILER_IN_DEBUG_AND_RELEASE OFF"
            "FLOATING_POINT_EXCEPTIONS_ENABLED OFF"
            "USE_AVX OFF"
            "USE_AVX2 OFF"
            "USE_LZCNT OFF"
            "USE_TZCNT OFF"
            "USE_F16C OFF"
            "USE_FMADD OFF"
            "JPH_USE_DX12 OFF"
            "JPH_USE_VK OFF"
            "JPH_USE_MTL OFF"
            "JPH_USE_CPU_COMPUTE OFF"
            "USE_STATIC_MSVC_RUNTIME_LIBRARY OFF")
    if(TARGET Jolt)
        set_target_properties(Jolt PROPERTIES SYSTEM ON)
        ayana_disable_warnings(Jolt)
    endif()
endif()

# --- Recast and Detour (zlib): navigation meshes, only with AYANA_NAVIGATION --------------
# The last release, of 2023: its own build asks for an older CMake than we have, so its few sources are built here.
if(AYANA_NAVIGATION AND AYANA_BUILD_RENDERER)
    CPMAddPackage(
        NAME recastnavigation
        GITHUB_REPOSITORY recastnavigation/recastnavigation
        GIT_TAG v1.6.0
        DOWNLOAD_ONLY YES)
    file(GLOB _recast CONFIGURE_DEPENDS ${recastnavigation_SOURCE_DIR}/Recast/Source/*.cpp ${recastnavigation_SOURCE_DIR}/Detour/Source/*.cpp
         ${recastnavigation_SOURCE_DIR}/DetourCrowd/Source/*.cpp)
    add_library(recastnavigation STATIC ${_recast})
    target_include_directories(recastnavigation SYSTEM PUBLIC ${recastnavigation_SOURCE_DIR}/Recast/Include ${recastnavigation_SOURCE_DIR}/Detour/Include
                               ${recastnavigation_SOURCE_DIR}/DetourCrowd/Include)
    ayana_disable_warnings(recastnavigation)
endif()

# --- Multiplayer's connection (D-398), only with AYANA_NETWORK: cmake/Network.cmake builds the few parts of these that are used ---
if(AYANA_NETWORK AND AYANA_BUILD_RENDERER)
    # Archives, not repositories: GameNetworkingSockets' would bring all of WebRTC along.
    # GameNetworkingSockets (BSD-3-Clause). The patch lets it use protobuf's small runtime.
    CPMAddPackage(
        NAME gamenetworkingsockets
        URL https://github.com/ValveSoftware/GameNetworkingSockets/archive/refs/tags/v1.6.1.tar.gz
        URL_HASH SHA256=4091ddcb5285134d5d0e97385ae4792b828e5b103c8ae2c79652dc7d177366d9
        PATCHES ${CMAKE_CURRENT_LIST_DIR}/patches/gns-protobuf-lite.patch
        DOWNLOAD_ONLY YES)
    # Protocol Buffers (BSD-3-Clause) and Abseil (Apache-2.0), which it needs.
    CPMAddPackage(
        NAME abseil
        URL https://github.com/abseil/abseil-cpp/archive/refs/tags/20260817.0.tar.gz
        URL_HASH SHA256=f7e05179df39c45434cad433f5783840bb3788ef322976f9138bc6b72b3a107d
        EXCLUDE_FROM_ALL YES
        SYSTEM YES
        OPTIONS "ABSL_PROPAGATE_CXX_STD ON" "ABSL_ENABLE_INSTALL OFF" "ABSL_BUILD_TESTING OFF")
    CPMAddPackage(
        NAME protobuf
        URL https://github.com/protocolbuffers/protobuf/archive/refs/tags/v37.1.tar.gz
        URL_HASH SHA256=8925a1372fbf57fdacf5968eb957f8f0812b25bbe4a683021cee06ce1073fad7
        DOWNLOAD_ONLY YES)
    # Its compiler, prebuilt and of the same version: it writes the code of GameNetworkingSockets' messages. Not shipped.
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
        set(_protoc_pkg osx-universal_binary)
        set(_protoc_sha 0dbf9dd5ff09718aff74085866efacea8b9ae96f529f6be077c5b34d339529f1)
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
        set(_protoc_pkg win64)
        set(_protoc_sha 45c8ba4bd45cee831504da9a1bd410e5c50e3a48bf658553de5586071e7640c0)
    elseif(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        set(_protoc_pkg linux-aarch_64)
        set(_protoc_sha 9a7af4dd2e1fbfd72d84cf8c98733198d0aae28966871e57dca5e90236cc7462)
    else()
        set(_protoc_pkg linux-x86_64)
        set(_protoc_sha 46f17ec11a31c78aee697c1e588924b8a3c85d72ffbd10690f6b617a331e4bd8)
    endif()
    CPMAddPackage(
        NAME protoc_bin
        URL https://github.com/protocolbuffers/protobuf/releases/download/v37.1/protoc-37.1-${_protoc_pkg}.zip
        URL_HASH SHA256=${_protoc_sha}
        DOWNLOAD_ONLY YES)
    # OpenSSL (Apache-2.0), its libcrypto alone, for the encryption. Windows' own does it there.
    if(NOT WIN32)
        CPMAddPackage(
            NAME openssl
            URL https://github.com/openssl/openssl/releases/download/openssl-4.1.1/openssl-4.1.1.tar.gz
            URL_HASH SHA256=cb6a1080edd2f71fd0cf785d57df479fe67998aa166151f407cb50e50db8fc62
            DOWNLOAD_ONLY YES)
    endif()
    include(${CMAKE_CURRENT_LIST_DIR}/Network.cmake)
endif()

# --- Luau 0.748 (MIT): scripting (VM + compiler; Analysis for ayana-luau-check, D-054) --
if(AYANA_BUILD_RENDERER)
    CPMAddPackage(
        NAME luau
        GITHUB_REPOSITORY luau-lang/luau
        GIT_TAG 0.748
        EXCLUDE_FROM_ALL YES
        OPTIONS
            "LUAU_BUILD_CLI OFF"
            "LUAU_BUILD_TESTS OFF"
            "LUAU_BUILD_WEB OFF")
    foreach(_t Luau.VM Luau.Compiler Luau.Ast Luau.Common Luau.Bytecode Luau.Config Luau.Analysis Luau.Require)
        if(TARGET ${_t})
            set_target_properties(${_t} PROPERTIES SYSTEM ON)
            ayana_disable_warnings(${_t})
        endif()
    endforeach()
endif()

# --- miniaudio 0.11.26 (MIT-0 or public domain): audio playback ------------------
CPMAddPackage(
    NAME miniaudio
    GITHUB_REPOSITORY mackron/miniaudio
    GIT_TAG 0.11.26
    DOWNLOAD_ONLY YES)

# --- cgltf v1.15 (MIT): glTF 2.0 model import ------------------------------------
CPMAddPackage(
    NAME cgltf
    GITHUB_REPOSITORY jkuhlmann/cgltf
    GIT_TAG v1.15
    DOWNLOAD_ONLY YES)

# --- HarfBuzz (MIT-style, "Old MIT"): which glyphs text becomes, in every script (D-441) ---
# From the release archive, as one source file. Without what the engine doesn't use: other shapers, files, environment variables.
CPMAddPackage(
    NAME harfbuzz
    URL https://github.com/harfbuzz/harfbuzz/releases/download/15.2.0/harfbuzz-15.2.0.tar.xz
    URL_HASH SHA256=e2ec49090744383cdbe7df808c1cedaafba06a97be8dc4211fe546ba585f12cb
    DOWNLOAD_ONLY YES)
# Its raster files paint emoji that are shapes with colors (D-442).
add_library(ayana_harfbuzz STATIC ${harfbuzz_SOURCE_DIR}/src/harfbuzz.cc ${harfbuzz_SOURCE_DIR}/src/hb-raster-draw.cc ${harfbuzz_SOURCE_DIR}/src/hb-raster-image.cc
    ${harfbuzz_SOURCE_DIR}/src/hb-raster-paint.cc)
target_include_directories(ayana_harfbuzz SYSTEM PUBLIC ${harfbuzz_SOURCE_DIR}/src)
target_compile_definitions(ayana_harfbuzz PRIVATE HB_DISABLE_DEPRECATED HB_NO_ATEXIT HB_NO_BUFFER_MESSAGE HB_NO_BUFFER_SERIALIZE HB_NO_BUFFER_VERIFY HB_NO_ERRNO
    HB_NO_GETENV HB_NO_MATH HB_NO_META HB_NO_MMAP HB_NO_NAME HB_NO_OPEN HB_NO_SETLOCALE HB_NO_STYLE HB_NO_VERTICAL HB_NO_VAR HB_NO_AAT HB_NO_LEGACY)
ayana_disable_warnings(ayana_harfbuzz)
if(MSVC)
    target_compile_options(ayana_harfbuzz PRIVATE /bigobj)
else()
    target_compile_options(ayana_harfbuzz PRIVATE -O2) # in debug builds too, as bc7enc
endif()

# --- SheenBidi (Apache-2.0): which way each part of a text runs (D-441) ---
CPMAddPackage(
    NAME sheenbidi
    URL https://github.com/Tehreer/SheenBidi/archive/refs/tags/v3.1.0.tar.gz
    URL_HASH SHA256=623545ee563622f60e87a8bdb9c4ae708d979416dcaad10d497ac06c5cd5dac1
    DOWNLOAD_ONLY YES)
add_library(ayana_sheenbidi STATIC ${sheenbidi_SOURCE_DIR}/Source/SheenBidi.c)
target_include_directories(ayana_sheenbidi SYSTEM PUBLIC ${sheenbidi_SOURCE_DIR}/Headers PRIVATE ${sheenbidi_SOURCE_DIR}/Source)
target_compile_definitions(ayana_sheenbidi PRIVATE SB_CONFIG_UNITY)
ayana_disable_warnings(ayana_sheenbidi)

# --- MikkTSpace (zlib): tangents for models that have none, the way the tools that bake normal maps make them (D-237) ---
# No release tags; pinned to an exact commit.
CPMAddPackage(
    NAME mikktspace
    GITHUB_REPOSITORY mmikk/MikkTSpace
    GIT_TAG 3e895b49d05ea07e4c2133156cfa94369e19e409
    DOWNLOAD_ONLY YES)

# --- Direct3D 12 backend (D-381): D3D12 Memory Allocator (MIT), VMA's sibling ---
if(AYANA_BUILD_RENDERER AND AYANA_RHI_D3D12)
    CPMAddPackage(
        NAME D3D12MemoryAllocator
        URL https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator/archive/refs/tags/v3.3.1.tar.gz
        URL_HASH SHA256=64cdadb72f45b2ab61423d86d1617beb9285f9225e907bed8e4dca460d751a6c
        DOWNLOAD_ONLY YES)
endif()

# --- Vulkan backend (M2): Vulkan-Headers (Apache-2.0 / MIT), volk (MIT), VMA (MIT) ---
# volk loads the Vulkan loader at runtime, so nothing links against libvulkan and
# builds work without a Vulkan SDK; the backend reports "no Vulkan" where there's none.
if(AYANA_BUILD_RENDERER AND AYANA_RHI_VULKAN)
    # Release archives pinned by SHA256 (smaller and sturdier than cloning Vulkan-Headers).
    CPMAddPackage(
        NAME VulkanHeaders
        URL https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/vulkan-sdk-1.4.363.0.tar.gz
        URL_HASH SHA256=4a078be12bef21cfebc09d878b77a63cff9d68f899254a0b00d0e37ef73e7f7e
        DOWNLOAD_ONLY YES)
    CPMAddPackage(
        NAME volk
        URL https://github.com/zeux/volk/archive/refs/tags/vulkan-sdk-1.4.363.0.tar.gz
        URL_HASH SHA256=1547d8d74395d4048fb3f4a6313da56db626e89b55db238d0d7e8944c8a645f3
        DOWNLOAD_ONLY YES)
    CPMAddPackage(
        NAME VulkanMemoryAllocator
        URL https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/archive/refs/tags/v3.5.0.tar.gz
        URL_HASH SHA256=c5f3db848fca9cb9726b41f256cc3007773321fa92a86d1e0902e66474e8a9e3
        DOWNLOAD_ONLY YES)
endif()
