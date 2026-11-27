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
