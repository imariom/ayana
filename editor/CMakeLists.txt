# --- Dear ImGui (docking) as a static library --------------------------------
add_library(ayana_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp)
target_include_directories(ayana_imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_definitions(ayana_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_link_libraries(ayana_imgui PUBLIC SDL3::SDL3-static)
if(APPLE)
    target_sources(ayana_imgui PRIVATE ${imgui_SOURCE_DIR}/backends/imgui_impl_metal.mm)
    target_compile_definitions(ayana_imgui PUBLIC IMGUI_IMPL_METAL_CPP)
    target_link_libraries(ayana_imgui PUBLIC metal_cpp::metal_cpp "-framework QuartzCore")
endif()
ayana_disable_warnings(ayana_imgui)

# --- Editor executable ------------------------------------------------------------
add_executable(ayana-editor
    app/main.cpp
    app/AssetOps.cpp
    app/DockChrome.cpp
    app/DockConstraints.cpp
    app/EditorApp.cpp
    app/EditorCommands.cpp
    app/EditorMenus.cpp
    app/Fonts.cpp
    app/Layouts.cpp
    app/SceneFiles.cpp
    app/TopBar.cpp
    app/SystemInfo.cpp
    app/Theme.cpp
    app/Widgets.cpp
    panels/AssetsPanel.cpp
    panels/ConsolePanel.cpp
    panels/GamePanel.cpp
    panels/HierarchyPanel.cpp
    panels/InspectorPanel.cpp
    panels/Panel.cpp
    panels/SceneViewPanel.cpp
    panels/SceneViewTools.cpp
    panels/TilePalettePanel.cpp)
if(APPLE)
    target_sources(ayana-editor PRIVATE app/ImGuiBackendMetal.cpp)
endif()
target_link_libraries(ayana-editor PRIVATE ayana::scene ayana::scripting ayana::audio ayana::assets ayana_imgui SDL3::SDL3-static)
# The editor opens this project when no --project is given.
target_compile_definitions(ayana-editor PRIVATE AYANA_DEFAULT_PROJECT="${PROJECT_SOURCE_DIR}/samples/Sandbox"
                                               AYANA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
ayana_link_backends(ayana-editor)
ayana_set_warnings(ayana-editor)

ayana_embed_files(ayana-editor
    NAMESPACE ayana::editor::embedded
    FILES
        assets/fonts/Inter-Regular.ttf
        assets/fonts/Inter-Medium.ttf
        assets/fonts/Inter-SemiBold.ttf
        assets/fonts/JetBrainsMono-Regular.ttf
        assets/fonts/JetBrainsMono-Medium.ttf
        assets/fonts/SpaceGrotesk-Bold.ttf
        assets/fonts/lucide.ttf)

ayana_embed_info_plist(ayana-editor NAME "Ayana" ID "dev.ayana.editor" TEMPLATE ${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist.in)
