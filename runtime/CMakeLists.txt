add_executable(ayana-player main.cpp Headless.cpp)
target_link_libraries(ayana-player PRIVATE ayana::scene ayana::physics3d ayana::navigation ayana::scripting ayana::audio ayana::assets)
if(TARGET ayana_dotnet)
    target_link_libraries(ayana-player PRIVATE ayana::dotnet) # C# scripts (D-057)
endif()
target_compile_definitions(ayana-player PRIVATE AYANA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
ayana_link_backends(ayana-player)
ayana_set_warnings(ayana-player)
# Every packaged game holds this program. Without the names that nothing outside it can use, it's 3 MB smaller; crash reports show exported ones only (D-204).
target_link_options(ayana-player PRIVATE $<$<AND:$<CONFIG:Release>,$<NOT:$<PLATFORM_ID:Windows>>>:LINKER:-x>)
# And without code that nothing calls: 5 MB more came with multiplayer (D-401), of which a game reaches a part.
target_link_options(ayana-player PRIVATE $<$<AND:$<CONFIG:Release>,$<PLATFORM_ID:Darwin>>:LINKER:-dead_strip> $<$<AND:$<CONFIG:Release>,$<PLATFORM_ID:Linux>>:LINKER:--gc-sections>)
ayana_embed_info_plist(ayana-player NAME "Ayana Player" ID "dev.ayana.player" TEMPLATE ${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist.in)

# The default sample (D-087): builds Emberwood's C# game code and plays a second of it headless, so
# `cmake --build <dir> --target ayana-sample-emberwood` leaves it ready to run:
#   ayana-player --project samples/emberwood
if(TARGET ayana_dotnet)
    add_custom_target(ayana-sample-emberwood
        COMMAND ayana-player --headless --project ${PROJECT_SOURCE_DIR}/samples/emberwood --build-scripts --max-seconds 1
        DEPENDS ayana-player
        COMMENT "Building the Emberwood sample"
        VERBATIM)
endif()
