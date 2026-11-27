add_library(ayana_platform_sdl3 STATIC SdlPlatform.cpp)
target_link_libraries(ayana_platform_sdl3
    PUBLIC ayana::platform
    PRIVATE SDL3::SDL3-static)
ayana_set_warnings(ayana_platform_sdl3)
ayana_register_platform(ayana_platform_sdl3)
