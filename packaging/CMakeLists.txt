# Turning a project into a standalone game (D-207): a library for the editor, and ayana-build for scripts and CI.
# Editor-side: neither is part of a game.
add_library(ayana_packaging STATIC src/Package.cpp src/Automate.cpp src/Icon.cpp src/Zip.cpp src/Unzip.cpp src/PackageSources.cpp)
add_library(ayana::packaging ALIAS ayana_packaging)
target_include_directories(ayana_packaging PUBLIC include)
target_link_libraries(ayana_packaging PUBLIC ayana::assets PRIVATE ayana::scripting ayana_platform_sdl3)
if(TARGET ayana_dotnet)
    target_link_libraries(ayana_packaging PRIVATE ayana::dotnet)
endif()
target_compile_definitions(ayana_packaging PRIVATE AYANA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
ayana_set_warnings(ayana_packaging)

add_executable(ayana-build src/main.cpp)
target_link_libraries(ayana-build PRIVATE ayana::packaging)
add_dependencies(ayana-build ayana-player) # what it copies
ayana_set_warnings(ayana-build)
