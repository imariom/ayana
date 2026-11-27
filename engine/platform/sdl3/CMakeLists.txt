add_library(ayana_platform_sdl3 STATIC SdlPlatform.cpp)
if(APPLE)
    target_sources(ayana_platform_sdl3 PRIVATE SdlCocoa.mm)
    set_source_files_properties(SdlCocoa.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(ayana_platform_sdl3 PRIVATE "-framework AppKit")
endif()
target_link_libraries(ayana_platform_sdl3
    PUBLIC ayana::platform
    PRIVATE SDL3::SDL3-static)
ayana_set_warnings(ayana_platform_sdl3)
ayana_register_platform(ayana_platform_sdl3)
