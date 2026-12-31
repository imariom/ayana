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
ayana_disable_warnings(ayana_imgui)

# --- Local sockets for Ayana MCP (D-164): the editor's server and the ayana-mcp relay ----
add_library(ayana_net STATIC assist/Socket.cpp)
target_include_directories(ayana_net PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(WIN32)
    target_link_libraries(ayana_net PUBLIC ws2_32)
endif()
ayana_set_warnings(ayana_net)

# --- AI assist core (M3-B0, D-163): Proposals and tools, without ImGui -------------
# Editor-only (D-043): linked by ayana-editor and the unit tests, never by ayana-player or the engine libraries.
add_library(ayana_assist STATIC
    assist/ValueJson.cpp
    assist/Proposal.cpp
    assist/Tools.cpp
    assist/Mcp.cpp
    assist/Sse.cpp
    assist/McpServer.cpp
    assist/AgentHost.cpp
    assist/AssistSession.cpp
    assist/MockProvider.cpp
    assist/ScriptHelp.cpp
    assist/GraphHelp.cpp
    assist/Keys.cpp
    assist/OpenAI.cpp
    assist/Anthropic.cpp)
target_include_directories(ayana_assist PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# API keys in the OS's store (D-197): Keychain Services, the Credential Manager, or the Secret Service over D-Bus with
# libdbus loaded at run time (only its headers at build time; without them, keys come from the environment only).
if(APPLE)
    target_sources(ayana_assist PRIVATE assist/KeysApple.cpp)
    target_link_libraries(ayana_assist PRIVATE "-framework Security" "-framework CoreFoundation")
elseif(WIN32)
    target_sources(ayana_assist PRIVATE assist/KeysWin.cpp)
    target_link_libraries(ayana_assist PRIVATE advapi32)
else()
    target_sources(ayana_assist PRIVATE assist/KeysLinux.cpp)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(AYANA_DBUS QUIET dbus-1)
    endif()
    if(AYANA_DBUS_FOUND)
        target_include_directories(ayana_assist SYSTEM PRIVATE ${AYANA_DBUS_INCLUDE_DIRS})
        target_compile_definitions(ayana_assist PRIVATE AYANA_HAS_DBUS_HEADERS=1)
        target_link_libraries(ayana_assist PRIVATE ${CMAKE_DL_LIBS})
    else()
        message(STATUS "libdbus headers not found: Assist's keys come from the environment only")
        target_compile_definitions(ayana_assist PRIVATE AYANA_HAS_DBUS_HEADERS=0)
    endif()
endif()
target_link_libraries(ayana_assist PUBLIC ayana_code ayana_flow ayana::scene ayana_net ayana_http nlohmann::json)
ayana_set_warnings(ayana_assist)

# --- ayana-mcp (M3-B0, D-164): the stdio relay AI agents start; it talks to the running editor --------------
# Editor-only (D-043): small, no engine libraries; installed and shipped with the editor, never with a game.
add_executable(ayana-mcp mcp/main.cpp)
target_link_libraries(ayana-mcp PRIVATE ayana_net nlohmann::json)
ayana_set_warnings(ayana-mcp)

# --- The Code panel's text and its help (TODO 8.1 and 8.2, D-418, D-420), without ImGui: also for the unit tests -----
# Editor-only: Luau.Analysis is in the editor and in ayana-luau-check, never in a game.
add_library(ayana_code STATIC
    code/CodeBuffer.cpp
    code/CodeSyntax.cpp
    code/CodeSyntaxText.cpp
    code/CodeSearch.cpp
    code/CodeHelp.cpp
    code/FontFiles.cpp
    code/LuaHelp.cpp
    code/ChildProcess.cpp
    code/ServerHelp.cpp)
target_include_directories(ayana_code PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code)
find_package(Threads REQUIRED)
target_link_libraries(ayana_code PUBLIC ayana::core PRIVATE Luau.Analysis Luau.Ast Luau.Config Luau.Common nlohmann::json Threads::Threads)
ayana_set_warnings(ayana_code)
if(MSVC)
    set_source_files_properties(code/LuaHelp.cpp PROPERTIES COMPILE_OPTIONS /wd4702) # unreachable code, in Luau's DenseHash.h
endif()

# --- Flow (TODO 8.5, D-426): graphs, and the Lua, C# or C++ they write. Editor-only, without ImGui: also for ayana-flow and the unit tests ----------
add_library(ayana_flow STATIC flow/FlowEdit.cpp flow/FlowGraph.cpp flow/FlowNodes.cpp flow/FlowOwn.cpp flow/FlowScript.cpp)
target_include_directories(ayana_flow PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/flow)
target_link_libraries(ayana_flow PUBLIC ayana::core ayana::math PRIVATE nlohmann::json)
ayana_set_warnings(ayana_flow)

# --- Editor executable ------------------------------------------------------------
add_executable(ayana-editor
    app/main.cpp
    app/AssetOps.cpp
    app/BuildGame.cpp
    app/Agents.cpp
    app/Assist.cpp
    app/DockChrome.cpp
    app/DockConstraints.cpp
    app/EditorApp.cpp
    app/EditorCommands.cpp
    app/NavigationMeshes.cpp
    app/UiKinds.cpp
    app/ObjectKinds.cpp
    app/References.cpp
    app/ScriptMethods.cpp
    app/EditorMenus.cpp
    app/CodeTheme.cpp
    app/Fonts.cpp
    app/FontPicker.cpp
    app/ImGuiBackend.cpp
    app/ImGuiRenderer.cpp
    app/CommandPalette.cpp
    app/CSharpScripts.cpp
    app/CppModules.cpp
    app/Debugging.cpp
    app/checks/Checks.cpp
    app/checks/Edit2DChecks.cpp
    app/checks/LayoutChecks.cpp
    app/About.cpp
    app/FirstSteps.cpp
    app/Shortcuts.cpp
    app/BuiltinAssets.cpp
    app/FileOps.cpp
    app/FlowFiles.cpp
    app/FlowWatching.cpp
    app/checks/PanelChecks.cpp
    app/checks/WorkflowChecks.cpp
    app/checks/LongSessionChecks.cpp app/checks/ProceduralChecks.cpp app/checks/SkinChecks.cpp
    app/checks/SceneEditChecks.cpp
    app/ProjectManifest.cpp
    app/ScriptTemplates.cpp
    app/Layouts.cpp
    app/ProjectHub.cpp
    app/Preferences.cpp
    app/ProjectSettings.cpp
    app/SceneFiles.cpp
    app/TopBar.cpp
    app/OpenScripts.cpp
    app/Prepare.cpp
    app/PackageOps.cpp
    app/Extensions.cpp
    app/Packages.cpp
    app/SourceControl.cpp
    app/Startup.cpp
    app/SystemInfo.cpp
    app/Theme.cpp
    app/Timeline.cpp
    app/Widgets.cpp
    panels/AddElementPanel.cpp
    panels/AssetsPanel.cpp
    panels/AssistPanel.cpp
    app/AssistApply.cpp
    app/Recovery.cpp
    app/NodeCanvas.cpp
    app/ShaderGraph.cpp
    app/ShaderReload.cpp
    app/RecoveryUi.cpp
    panels/FileSystemPanel.cpp
    panels/ConsolePanel.cpp
    panels/GamePanel.cpp
    panels/HierarchyPanel.cpp
    panels/HistoryPanel.cpp
    panels/SourceControlPanel.cpp
    panels/ProfilerPanel.cpp
    panels/NetworkPanel.cpp
    panels/ExtensionPanel.cpp
    panels/PackagesPanel.cpp
    app/OtherPlayers.cpp
    panels/TimelinePanel.cpp
    app/TimelinePreview.cpp
    panels/SlicerPanel.cpp
    panels/InspectorAsset.cpp
    panels/InspectorAssetInfo.cpp
    panels/InspectorFields.cpp
    panels/InspectorPanel.cpp
    panels/InspectorScripts.cpp
    panels/InspectorUi.cpp
    panels/UiDesignerPanel.cpp
    panels/Panel.cpp
    panels/SceneViewPanel.cpp
    panels/SceneGeometry.cpp
    panels/SceneViewOutlines.cpp
    panels/SceneViewTools.cpp
    panels/SceneViewColliders.cpp
    panels/SceneViewPaths.cpp
    panels/SceneViewRulers.cpp
    panels/ColliderOverlay.cpp
    panels/ColliderEdit.cpp
    panels/BehaviorPanel.cpp
    panels/FlowPanel.cpp
    panels/CodePanel.cpp
    panels/CodePanelBar.cpp
    panels/CodePanelHelp.cpp
    panels/CodePanelMap.cpp
    panels/CodePanelAssist.cpp
    panels/CodePanelSearch.cpp
    panels/MaterialGraphPanel.cpp
    panels/ShaderSettings.cpp
    panels/SpriteSkinEdit.cpp
    panels/TerrainEdit.cpp
    panels/TilePalettePanel.cpp
    panels/AnimatorGraph.cpp panels/AnimatorPanel.cpp)
ayana_add_shaders(ayana-editor SOURCES ${PROJECT_SOURCE_DIR}/shaders/imgui.slang ${PROJECT_SOURCE_DIR}/shaders/ui_blur.slang INCLUDE_DIRS ${PROJECT_SOURCE_DIR}/shaders)
target_link_libraries(ayana-editor PRIVATE ayana::scene ayana::physics3d ayana::navigation ayana::scripting ayana::audio ayana::assets ayana::packaging ayana_assist ayana_code ayana_flow ayana_imgui Luau.VM SDL3::SDL3-static)
if(TARGET ayana_dotnet)
    target_link_libraries(ayana-editor PRIVATE ayana::dotnet) # C# scripts (D-057)
endif()
# Where a development build finds samples/, docs/ and templates; an installed copy uses its own (core/Paths.h, D-203).
target_compile_definitions(ayana-editor PRIVATE AYANA_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
                                               AYANA_ENGINE_MANIFEST="${AYANA_MANIFEST}"
                                               AYANA_LUA_DEFINITIONS="${AYANA_BINDINGS_DIR}/luau/ayana.d.luau"
                                               AYANA_SLANGC="${AYANA_SLANGC}") # live shader reload (TODO 4.4)
# The app's icon (D-233): in the .exe on Windows, else set when the window opens.
if(WIN32)
    target_sources(ayana-editor PRIVATE windows/editor.rc)
    set_source_files_properties(windows/editor.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/branding/app-icon.ico)
endif()
ayana_link_backends(ayana-editor)
ayana_set_warnings(ayana-editor)
if(MSVC) # so many small functions in one file are over what an ordinary object file holds (C1128)
    set_source_files_properties(app/checks/WorkflowChecks.cpp PROPERTIES COMPILE_OPTIONS /bigobj)
endif()

set(_window_icon)
if(APPLE)
    set(_window_icon assets/branding/window-icon-macos.png)
elseif(NOT WIN32)
    set(_window_icon assets/branding/window-icon.png)
endif()
ayana_embed_files(ayana-editor
    NAMESPACE ayana::editor::embedded
    FILES
        assets/fonts/Inter-Regular.ttf
        assets/fonts/Inter-Medium.ttf
        assets/fonts/Inter-SemiBold.ttf
        assets/fonts/Inter-OFL.txt
        assets/fonts/JetBrainsMono-Regular.ttf
        assets/fonts/JetBrainsMono-Medium.ttf
        assets/fonts/SpaceGrotesk-Bold.ttf
        assets/fonts/lucide.ttf
        assets/branding/logo-mark.png
        assets/branding/logo-wordmark.png
        assets/branding/logo-wordmark-light.png
        assets/branding/splash-background.jpg
        ${_window_icon})

ayana_embed_info_plist(ayana-editor NAME "Ayana" ID "dev.ayana.editor" TEMPLATE ${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist.in)
