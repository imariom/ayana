# Platform interface (no OS dependencies) + backends.
add_library(ayana_platform STATIC
    src/InputActions.cpp
    src/InputNames.cpp
    src/InputState.cpp
    src/Platform.cpp)
add_library(ayana::platform ALIAS ayana_platform)
target_include_directories(ayana_platform PUBLIC include)
target_link_libraries(ayana_platform PUBLIC ayana::core ayana::math)
ayana_set_warnings(ayana_platform)

if(AYANA_BUILD_PLATFORM)
    add_subdirectory(sdl3)
endif()
