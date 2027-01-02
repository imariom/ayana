# Unit tests. One executable, many doctest test cases.
add_executable(ayana_tests
    main.cpp
    test_core.cpp
    test_math.cpp
    test_log.cpp
    test_events.cpp
    test_memory.cpp
    test_files.cpp
    test_import.cpp
    test_slicing.cpp
    test_jobs.cpp
    test_paths.cpp
    test_profiler.cpp
    test_assets.cpp
    test_character.cpp
    test_physics.cpp
    test_audio.cpp
    test_model.cpp
    test_ecs.cpp
    test_reflect.cpp)
# DOCTEST_CONFIG_USE_STD_HEADERS: MSVC needs <ostream> to stringify std::string_view in CHECKs.
target_compile_definitions(ayana_tests PRIVATE AYANA_SOURCE_DIR="${PROJECT_SOURCE_DIR}" DOCTEST_CONFIG_USE_STD_HEADERS)
target_link_libraries(ayana_tests PRIVATE ayana::core ayana::ecs ayana::reflect ayana::math ayana::assets ayana::audio ayana::physics doctest::doctest)
ayana_set_warnings(ayana_tests)
ayana_reflect(ayana_tests NAME test_types HEADERS reflect/TestTypes.h NO_MANIFEST)

# Register each test file as its own ctest entry (by doctest source-file filter)
# so failures are easy to locate in CTest output.
foreach(_suite core math log events memory files import slicing jobs paths profiler assets audio model physics character ecs reflect)
    add_test(NAME ${_suite} COMMAND ayana_tests --source-file=*test_${_suite}.cpp)
endforeach()

# The reflection generator's own tests (parser edge cases and error messages).
add_test(NAME reflect_generator
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/reflect/test_ayana_reflect.py)
# The manifest merger, and the engine's built ayana-manifest.json (D-053).
add_test(NAME manifest
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/reflect/test_ayana_manifest.py --manifest ${AYANA_MANIFEST})

# Renderer CPU-side tests (only where the renderer is built).
if(TARGET ayana_render)
    target_sources(ayana_tests PRIVATE test_render2d.cpp test_pass_list.cpp test_light_grid.cpp test_animation3d.cpp test_morphs.cpp test_local_shadows.cpp test_sky.cpp test_view_camera.cpp test_materials.cpp test_simulation.cpp test_tilemap.cpp test_tile_grid.cpp test_map_import.cpp test_spine.cpp test_shape2d.cpp test_level_plan.cpp test_dxil.cpp test_accessibility.cpp test_scene.cpp test_scripting.cpp test_capi.cpp test_particles.cpp test_script_safety.cpp test_lifecycle.cpp test_script_list.cpp test_script_finding.cpp test_text.cpp test_ui.cpp $<$<AND:$<BOOL:${AYANA_PHYSICS_3D}>,$<BOOL:${AYANA_NAVIGATION}>>:test_navigation.cpp> test_physics_scene.cpp $<$<BOOL:${AYANA_PHYSICS_3D}>:test_timeline.cpp test_physics3d.cpp test_senses.cpp test_behavior.cpp> $<$<BOOL:${AYANA_PHYSICS_3D}>:test_cloth.cpp> $<$<BOOL:${AYANA_PHYSICS_3D}>:test_destruction.cpp> test_shadows2d.cpp test_sprites.cpp test_camera_follow.cpp test_split_screen.cpp test_parallax.cpp test_terrain.cpp test_damaged_files.cpp test_aseprite.cpp test_looks.cpp test_paint_areas.cpp test_recorder.cpp test_virtual_mesh.cpp test_motion_matching.cpp test_water.cpp test_procedural.cpp test_pixel_world.cpp test_sprite_skin.cpp test_light_gameplay.cpp test_net.cpp test_shared_scene.cpp test_net_scripts.cpp test_net_movement.cpp)
    target_include_directories(ayana_tests PRIVATE ${AYANA_BINDINGS_DIR}/cpp/include)
    target_link_libraries(ayana_tests PRIVATE ayana::multiplayer ayana::render ayana::scene ayana::physics3d ayana::navigation ayana::scripting ayana_dxil)
    add_test(NAME render2d COMMAND ayana_tests --source-file=*test_render2d.cpp)
    add_test(NAME dxil COMMAND ayana_tests --source-file=*test_dxil.cpp)
    add_test(NAME pass_list COMMAND ayana_tests --source-file=*test_pass_list.cpp)
    add_test(NAME view_camera COMMAND ayana_tests --source-file=*test_view_camera.cpp)
    add_test(NAME sky COMMAND ayana_tests --source-file=*test_sky.cpp)
    add_test(NAME local_shadows COMMAND ayana_tests --source-file=*test_local_shadows.cpp)
    add_test(NAME animation3d COMMAND ayana_tests --source-file=*test_animation3d.cpp)
    add_test(NAME light_grid COMMAND ayana_tests --source-file=*test_light_grid.cpp)
    add_test(NAME aseprite COMMAND ayana_tests --source-file=*test_aseprite.cpp) # TODO 4.3, D-282
    add_test(NAME looks COMMAND ayana_tests --source-file=*test_looks.cpp) # TODO 9.5, D-449
    add_test(NAME paint_areas COMMAND ayana_tests --source-file=*test_paint_areas.cpp) # TODO 4.6, D-283
    add_test(NAME recorder COMMAND ayana_tests --source-file=*test_recorder.cpp) # TODO 4.2, D-284
    add_test(NAME virtual_mesh COMMAND ayana_tests --source-file=*test_virtual_mesh.cpp) # TODO 4.14, D-289
    add_test(NAME motion_matching COMMAND ayana_tests --source-file=*test_motion_matching.cpp) # TODO 4.16, D-291
    add_test(NAME water COMMAND ayana_tests --source-file=*test_water.cpp) # TODO 4.19, D-294
    add_test(NAME pixel_world COMMAND ayana_tests --source-file=*test_pixel_world.cpp) # TODO 4.23, D-298
    add_test(NAME light_gameplay COMMAND ayana_tests --source-file=*test_light_gameplay.cpp) # TODO 5.1, D-351
    add_test(NAME sprite_skin COMMAND ayana_tests --source-file=*test_sprite_skin.cpp) # TODO 4.24, D-299
    add_test(NAME procedural COMMAND ayana_tests --source-file=*test_procedural.cpp) # TODO 4.21, D-296
    if(AYANA_PHYSICS_3D)
        add_test(NAME cloth COMMAND ayana_tests --source-file=*test_cloth.cpp) # TODO 4.17, D-292
        add_test(NAME destruction COMMAND ayana_tests --source-file=*test_destruction.cpp) # TODO 4.18, D-293
    endif()
    target_sources(ayana_tests PRIVATE test_weather.cpp)
    add_test(NAME weather COMMAND ayana_tests --source-file=*test_weather.cpp) # TODO 5.18, D-369
    if(AYANA_PHYSICS_3D)
        target_sources(ayana_tests PRIVATE test_terrain3d.cpp)
        add_test(NAME terrain3d COMMAND ayana_tests --source-file=*test_terrain3d.cpp) # TODO 5.16, D-367
        add_test(NAME physics3d COMMAND ayana_tests --source-file=*test_physics3d.cpp)
        add_test(NAME senses COMMAND ayana_tests --source-file=*test_senses.cpp) # TODO 7.3, D-410
        add_test(NAME behavior COMMAND ayana_tests --source-file=*test_behavior.cpp) # D-411
    endif()
    if(AYANA_PHYSICS_3D AND AYANA_NAVIGATION)
        add_test(NAME navigation COMMAND ayana_tests --source-file=*test_navigation.cpp)
    endif()
    add_test(NAME net COMMAND ayana_tests --source-file=*test_net.cpp) # TODO 7.1, D-398
    add_test(NAME shared_scene COMMAND ayana_tests --source-file=*test_shared_scene.cpp) # TODO 7.1, D-399
    add_test(NAME net_scripts COMMAND ayana_tests --source-file=*test_net_scripts.cpp) # TODO 7.1, D-401
    if(AYANA_PHYSICS_3D)
        add_test(NAME net_movement COMMAND ayana_tests --source-file=*test_net_movement.cpp) # TODO 7.1, D-400
    endif()
    add_test(NAME materials COMMAND ayana_tests --source-file=*test_materials.cpp)
    add_test(NAME simulation COMMAND ayana_tests --source-file=*test_simulation.cpp)
    add_test(NAME tilemap COMMAND ayana_tests --source-file=*test_tilemap.cpp)
    add_test(NAME scene COMMAND ayana_tests --source-file=*test_scene.cpp)
    add_test(NAME scripting COMMAND ayana_tests --source-file=*test_scripting.cpp)
    add_test(NAME script_safety COMMAND ayana_tests --source-file=*test_script_safety.cpp)
    set_tests_properties(script_safety PROPERTIES TIMEOUT 60)
    add_test(NAME lifecycle COMMAND ayana_tests --source-file=*test_lifecycle.cpp)
    add_test(NAME script_list COMMAND ayana_tests --source-file=*test_script_list.cpp)
    add_test(NAME script_finding COMMAND ayana_tests --source-file=*test_script_finding.cpp)
    set_tests_properties(script_finding PROPERTIES TIMEOUT 60)
    add_test(NAME text COMMAND ayana_tests --source-file=*test_text.cpp)
    add_test(NAME ui COMMAND ayana_tests --source-file=*test_ui.cpp)
    add_test(NAME physics_scene COMMAND ayana_tests --source-file=*test_physics_scene.cpp)
    add_test(NAME particles COMMAND ayana_tests --source-file=*test_particles.cpp)
    add_test(NAME shadows2d COMMAND ayana_tests --source-file=*test_shadows2d.cpp)
    add_test(NAME camera_follow COMMAND ayana_tests --source-file=*test_camera_follow.cpp)
    add_test(NAME terrain COMMAND ayana_tests --source-file=*test_terrain.cpp)
    add_test(NAME parallax COMMAND ayana_tests --source-file=*test_parallax.cpp)
    add_test(NAME sprites COMMAND ayana_tests --source-file=*test_sprites.cpp)
    add_test(NAME damaged_files COMMAND ayana_tests --source-file=*test_damaged_files.cpp)
    add_test(NAME capi COMMAND ayana_tests --source-file=*test_capi.cpp)
endif()

# GPU smoke tests: launch the real executables for a few frames and save a
# screenshot. They need a GPU and a window server, so CI skips the "gpu" label
# (ctest -LE gpu).
if(TARGET ayana-player)
    # Headless playtests (D-055): no GPU, so CI runs them everywhere.
    add_test(NAME playtest
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/playtest/test_playtest.py
                $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR}/samples/Sandbox)
    set_tests_properties(playtest PROPERTIES TIMEOUT 300)
    # docs/api/csharp.md is generated from the manifest (M3 step 16): fails with the command to run when it's stale.
    if(DEFINED AYANA_MANIFEST)
        add_test(NAME csharp_api_docs
            COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/bindgen/ayana_apidocs.py
                    --manifest ${AYANA_MANIFEST} --behaviour ${PROJECT_SOURCE_DIR}/managed/Ayana.Engine/Behaviour.cs
                    --check ${PROJECT_SOURCE_DIR}/docs/api/csharp.md)
    endif()
    # Every library is in THIRD_PARTY_NOTICES.md, in the version that's used (D-373).
    add_test(NAME third_party_notices
        COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/licenses/make_notices.py --check)
    # Run > Wait for Debugger's player side (D-064): the timeout, and detection under lldb / gdb where installed.
    add_test(NAME debugger_wait
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/playtest/test_debugger_wait.py
                $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR}/samples/Sandbox)
    set_tests_properties(debugger_wait PROPERTIES TIMEOUT 240)
    add_test(NAME smoke_player
        COMMAND ayana-player --frames 30 --screenshot ${CMAKE_BINARY_DIR}/smoke-player.png)
    set_tests_properties(smoke_player PROPERTIES LABELS gpu TIMEOUT 60)
    # Game UI in headless runs: clicks and layout (D-107). No GPU.
    add_test(NAME ui_headless
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/ui/test_ui_headless.py
                $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(ui_headless PROPERTIES TIMEOUT 180)
    # The player's picture follows the 3D game camera (D-245).
    add_test(NAME player_camera
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/ui/test_player_camera.py $<TARGET_FILE:ayana-player>)
    set_tests_properties(player_camera PROPERTIES LABELS gpu TIMEOUT 320)
    # Game UI drawn over the game (D-102): pixels of a screenshot.
    add_test(NAME ui_render
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/ui/test_ui_render.py
                $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(ui_render PROPERTIES LABELS gpu TIMEOUT 120)
    # The HD-2D sample (TODO 4.1, D-280): as its generator writes it, drawn without an error.
    add_test(NAME sample_glade
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_glade.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_glade PROPERTIES LABELS "gpu;sample" TIMEOUT 180)
    # The world-streaming sample (TODO 4.13, D-288): as its generator writes it, streaming when played. No GPU.
    add_test(NAME sample_expanse
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_expanse.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_expanse PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_boulders
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_boulders.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_boulders PROPERTIES LABELS sample TIMEOUT 240)
    # The lantern-and-shadow game (TODO 5.6, D-357): played to its end with keys.
    add_test(NAME sample_lamplight
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_lamplight.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_lamplight PROPERTIES LABELS sample TIMEOUT 600)
    add_test(NAME sample_atrium
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_atrium.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_atrium PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_surfaces
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_surfaces.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_surfaces PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_contraption
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_contraption.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_contraption PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_threshold
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_threshold.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_threshold PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_hollow
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_hollow.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_hollow PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_highland
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_highland.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_highland PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_lookout
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_lookout.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_lookout PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_breeze
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_breeze.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_breeze PROPERTIES LABELS sample TIMEOUT 240)
    if(TARGET ayana-editor) # its tests, further down, write the graphs' code
        add_test(NAME sample_curios
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_curios.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR} $<TARGET_FILE:ayana_editor_tests>)
        set_tests_properties(sample_curios PROPERTIES LABELS sample TIMEOUT 240)
    endif()
    add_test(NAME sample_sketchbook
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_sketchbook.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_sketchbook PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_twomaps
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_twomaps.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_twomaps PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_hexfield
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_hexfield.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_hexfield PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_inkwood
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_inkwood.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_inkwood PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_galleryofmirrors
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_galleryofmirrors.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_galleryofmirrors PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_marketday
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_marketday.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_marketday PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_countryside
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_countryside.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_countryside PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_cave
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_cave.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_cave PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_sandfall
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_sandfall.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_sandfall PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_reef
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_reef.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_reef PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_stroll
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_stroll.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_stroll PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_windswept
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_windswept.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_windswept PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_rubble
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_rubble.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_rubble PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_waterside
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_waterside.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_waterside PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_workbench
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_workbench.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_workbench PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_nightwatch
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_nightwatch.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_nightwatch PROPERTIES LABELS sample TIMEOUT 240)
    add_test(NAME sample_caravan
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_caravan.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
    set_tests_properties(sample_caravan PROPERTIES LABELS sample TIMEOUT 240)
    # The gameplay packages of packages/, each by itself (TODO 7.4).
    foreach(_package stats items quests dialogue)
        add_test(NAME gameplay_package_${_package}
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/packages/test_package.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR} ${_package})
        set_tests_properties(gameplay_package_${_package} PROPERTIES LABELS sample TIMEOUT 120)
    endforeach()
    if(AYANA_NETWORK)
        add_test(NAME sample_dustrelay
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_dustrelay.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
        set_tests_properties(sample_dustrelay PROPERTIES LABELS sample TIMEOUT 240)
    endif()
endif()
if(TARGET ayana-editor)
    add_test(NAME smoke_editor
        COMMAND ayana-editor --frames 30 --size 1280x800 --screenshot ${CMAKE_BINARY_DIR}/smoke-editor.png)
    set_tests_properties(smoke_editor PROPERTIES LABELS gpu TIMEOUT 60)
    # The recovery copy (D-093): the editor dies with unsaved work, and the next run restores it.
    add_test(NAME editor_recovery
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/editor/test_recovery.py
                $<TARGET_FILE:ayana-editor> ${PROJECT_SOURCE_DIR})
    set_tests_properties(editor_recovery PROPERTIES LABELS gpu TIMEOUT 400)
    # Quitting in Fullscreen Panel or Focus Mode keeps the whole layout (D-156): three starts per mode.
    add_test(NAME editor_quit_layout
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/editor/test_quit_layout.py
                $<TARGET_FILE:ayana-editor> ${PROJECT_SOURCE_DIR})
    set_tests_properties(editor_quit_layout PROPERTIES LABELS "gpu;editor" TIMEOUT 400)
    # Ayana MCP through the ayana-mcp relay (M3-B0, D-164): a stand-in agent before, with and after the editor.
    add_test(NAME mcp_relay
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/mcp/test_mcp_relay.py
                $<TARGET_FILE:ayana-mcp> $<TARGET_FILE:ayana-editor> ${PROJECT_SOURCE_DIR})
    set_tests_properties(mcp_relay PROPERTIES LABELS "gpu;editor" TIMEOUT 240)
    # Speed and memory budgets (D-157): only when asked for, as they mean something only in Release on the
    # reference machine. ctest -L perf.
    if(AYANA_PERF_TESTS AND TARGET ayana-player)
        add_test(NAME perf_budgets
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/perf/test_perf.py
                    $<TARGET_FILE:ayana-player> $<TARGET_FILE:ayana-editor> ${PROJECT_SOURCE_DIR})
        set_tests_properties(perf_budgets PROPERTIES LABELS "gpu;perf" TIMEOUT 1200 RUN_SERIAL TRUE)
        # A packaged game's download size and startup time against their limits (TODO 4.9, D-276).
        if(TARGET ayana-build)
            add_test(NAME package_limits
                COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/perf/measure_package.py
                        ${CMAKE_BINARY_DIR} ${PROJECT_SOURCE_DIR})
            set_tests_properties(package_limits PROPERTIES LABELS "gpu;perf" TIMEOUT 1200 RUN_SERIAL TRUE)
        endif()
    endif()
endif()

# Scripted editor checks (D-153): `ayana-editor --debug-<name>` on a copy of a project. A check fails when one of its
# observations doesn't hold or anything logs an error. GPU: CI runs them on Linux under Xvfb (lavapipe).
#   ayana_editor_check(<check> <project | -> [TEST <test name>] [FIXTURES <fixture>...] [ARGS <run_check.py args>...])
# TEST names a second run of the same check (default: the check's name); FIXTURES are the generated test projects it
# copies; ARGS are run_check.py's setup options (--add, --append) and the editor's arguments.
function(ayana_editor_check name project)
    if(NOT TARGET ayana-editor)
        return()
    endif()
    cmake_parse_arguments(PARSE_ARGV 2 _check "" "TEST" "FIXTURES;ARGS")
    if(NOT _check_TEST)
        set(_check_TEST ${name})
    endif()
    add_test(NAME editor_check_${_check_TEST}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/editor/run_check.py
                $<TARGET_FILE:ayana-editor> ${project} ${name} ${_check_ARGS} ${_check_UNPARSED_ARGUMENTS})
    set_tests_properties(editor_check_${_check_TEST} PROPERTIES LABELS "gpu;editor" TIMEOUT 300)
    if(_check_FIXTURES)
        set_tests_properties(editor_check_${_check_TEST} PROPERTIES FIXTURES_REQUIRED "${_check_FIXTURES}")
    endif()
endfunction()
ayana_editor_check(layouts ${PROJECT_SOURCE_DIR}/samples/Sandbox)
ayana_editor_check(windows ${PROJECT_SOURCE_DIR}/samples/Sandbox)
# The 2D editing checks (painting, lights, effects, colliders, shadow shapes, water) and the scene editing checks
# (picking, gizmos, the clipboard and history, prefabs, saving, file changes that undo). The mouse-driven ones place
# their drags in the window, so they all run at one size.
foreach(_check paint terrain time-travel lighting effects colliders shadows water edit prefab scene-io file-undo import material lights view3d placing build sorting rulers)
    ayana_editor_check(${_check} ${PROJECT_SOURCE_DIR}/samples/Sandbox --size 1440x900)
endforeach()
# The panel checks: the command palette, the top bar, dock tabs and splitters, Inspector fields, context menus, the FileSystem and
# Assets panels.
foreach(_check palette topbar tabs inspector context sliders preferences menus filesystem assets animator animator3d navigation timeline profiler slicer)
    ayana_editor_check(${_check} ${PROJECT_SOURCE_DIR}/samples/Sandbox --size 1440x900)
endforeach()
# What people do in the panels, with the mouse (checks/WorkflowChecks.cpp, D-326).
foreach(_check scene-editing view-navigation selection first-steps browse engine-assets about asset-info move-assets edit-files create-all shortcuts console-search shading git packages extensions graph assist-type project-settings scroll-tabs cutscene ground material-graph behavior flow-files flow flow-watch flow-own flow-assist scroll-files code-look code code-search code-assist maps tile-grids spine shapes)
    ayana_editor_check(${_check} ${PROJECT_SOURCE_DIR}/samples/Sandbox --size 1440x900)
endforeach()
# The package of the Workbench sample: its panel and its Inspector section (D-409).
ayana_editor_check(workbench ${PROJECT_SOURCE_DIR}/samples/Workbench --size 1440x900)
# A cape that's a part of its character's model (D-462).
ayana_editor_check(cloth ${PROJECT_SOURCE_DIR}/samples/Windswept --size 1440x900)
# The panels of the gameplay packages, in the Caravan sample (D-414 to D-416).
ayana_editor_check(gameplay ${PROJECT_SOURCE_DIR}/samples/Caravan --size 1440x900)
# Play with two players, the second a window of ayana-player (D-402).
ayana_editor_check(network ${PROJECT_SOURCE_DIR}/samples/Sandbox
    ARGS --add ${CMAKE_CURRENT_SOURCE_DIR}/editor/net/together.lua Assets/Scripts/together.lua
         --add ${CMAKE_CURRENT_SOURCE_DIR}/editor/net/TogetherHero.prefab Assets/Prefabs/TogetherHero.prefab --size 1440x900)
# Play mode, the Lua platformer, the Console's links, Lua hot reload, script cards, Assist with the mock provider (the Crate request, Accept, one undo), an agent's
# Proposal cards (Ayana MCP), the font picker, and the dock's size limits.
foreach(_check play platformer console reload script-cards assist mcp fonts drag-splitter dock-sizes long-session)
    ayana_editor_check(${_check} ${PROJECT_SOURCE_DIR}/samples/Sandbox --size 1440x900)
endforeach()
# Scatters and Roads (D-296): placed on opening, again when their rules change, in one undo step.
ayana_editor_check(procedural ${PROJECT_SOURCE_DIR}/samples/Countryside --size 1440x900)
ayana_editor_check(skin ${PROJECT_SOURCE_DIR}/samples/Reef --size 1440x900)
# The UI Designer and the UI Inspector's anchor presets, on the Sandbox with the UI overlay's canvas.
ayana_editor_check(ui-designer ${PROJECT_SOURCE_DIR}/samples/Sandbox
    ARGS --append ${CMAKE_CURRENT_SOURCE_DIR}/ui/ui_overlay.scene.part Assets/Scenes/Main.scene --size 1440x900)
ayana_editor_check(ui-inspector ${PROJECT_SOURCE_DIR}/samples/Sandbox
    ARGS --append ${CMAKE_CURRENT_SOURCE_DIR}/ui/ui_overlay.scene.part Assets/Scenes/Main.scene anchors --size 1440x900)
# The window from below its minimum up to 4K, at UI scale 1 and 2 (D-158).
ayana_editor_check(resize ${PROJECT_SOURCE_DIR}/samples/Sandbox)
ayana_editor_check(resize ${PROJECT_SOURCE_DIR}/samples/Sandbox TEST resize_ui2 ARGS --pref ui_scale=2)
# What's done before the first frame, with the splash for it and without (D-434).
ayana_editor_check(startup ${PROJECT_SOURCE_DIR}/samples/Sandbox)
ayana_editor_check(startup ${PROJECT_SOURCE_DIR}/samples/Sandbox TEST startup_splash ARGS --splash)
# A project that opens in a running editor, from its menu and from the Hub (D-436).
ayana_editor_check(opening ${PROJECT_SOURCE_DIR}/samples/Sandbox ARGS --splash)
# One whose first frame makes pipelines of its own, with the splash still there.
ayana_editor_check(startup ${PROJECT_SOURCE_DIR}/samples/NightWatch TEST startup_splash_3d ARGS --splash)
# New Project from the Hub's templates, into a scratch folder.
ayana_editor_check(hub - ARGS {tmp} --size 1440x900)
# A click posted through the OS event queue (macOS only). It moves the real pointer, so it runs alone.
if(APPLE AND TARGET ayana-editor)
    ayana_editor_check(click-search ${PROJECT_SOURCE_DIR}/samples/Sandbox --size 1440x900)
    set_tests_properties(editor_check_click-search PROPERTIES RUN_SERIAL TRUE)
endif()

# GPU integration tests (real device, pixel checks). Label "gpu": CI skips them.
if(TARGET ayana_render)
    add_executable(ayana_gpu_tests gpu/main.cpp gpu/test_render2d_gpu.cpp gpu/test_large_views_gpu.cpp gpu/test_water2d_gpu.cpp gpu/test_preload_gpu.cpp gpu/test_timings_gpu.cpp gpu/test_render3d_gpu.cpp gpu/test_textures_gpu.cpp gpu/test_shadow_map_gpu.cpp gpu/test_vertex_streams_gpu.cpp gpu/test_materials_gpu.cpp gpu/test_compute_gpu.cpp gpu/test_rays_gpu.cpp gpu/test_traced_gpu.cpp gpu/test_occlusion_gpu.cpp gpu/test_screen_gpu.cpp gpu/test_shader_reload_gpu.cpp gpu/test_lit_sprites_gpu.cpp gpu/test_particles3d_gpu.cpp gpu/test_virtual_geometry_gpu.cpp gpu/test_global_illumination_gpu.cpp gpu/test_hair_gpu.cpp gpu/test_gi2d_gpu.cpp gpu/test_pixel_world_gpu.cpp gpu/test_cloth_gpu.cpp gpu/test_fluid_gpu.cpp gpu/test_sprite_mesh_gpu.cpp gpu/test_shapes_gpu.cpp gpu/test_custom_shaders_gpu.cpp gpu/test_atmosphere2d_gpu.cpp gpu/test_reflections_gpu.cpp gpu/test_mist_gpu.cpp gpu/test_decals_gpu.cpp gpu/test_surfaces_gpu.cpp gpu/test_virtual_models_gpu.cpp gpu/test_terrain_gpu.cpp gpu/test_weather_gpu.cpp gpu/test_pipeline_cache_gpu.cpp gpu/test_camera_pictures_gpu.cpp gpu/test_morphs_gpu.cpp gpu/test_air_light_gpu.cpp gpu/test_far_gpu.cpp gpu/test_selection_outline_gpu.cpp
        ${PROJECT_SOURCE_DIR}/editor/app/ShaderGraph.cpp)
    target_include_directories(ayana_gpu_tests PRIVATE ${PROJECT_SOURCE_DIR}/editor/app)
    ayana_add_shaders(ayana_gpu_tests SOURCES gpu/shaders/texture_kinds.slang gpu/shaders/shadow_map.slang gpu/shaders/vertex_streams.slang gpu/shaders/compute.slang gpu/shaders/compute_textures.slang gpu/shaders/compute_draws.slang RAYS gpu/shaders/rays.slang)
    target_link_libraries(ayana_gpu_tests PRIVATE ayana::render ayana::scene ayana::scripting ayana::assets doctest::doctest)
    target_compile_definitions(ayana_gpu_tests PRIVATE AYANA_SOURCE_DIR="${PROJECT_SOURCE_DIR}" AYANA_SLANGC="${AYANA_SLANGC}")
    ayana_link_backends(ayana_gpu_tests)
    ayana_set_warnings(ayana_gpu_tests)
    # In groups that run side by side: under the sanitizers all of them in one take longer than a test may. Files in no group are in render2d_gpu.
    set(_gpu_groups render3d shaders virtual effects air)
    set(_gpu_render3d "*test_render3d_gpu*,*test_materials_gpu*,*test_occlusion_gpu*,*test_lit_sprites_gpu*,*test_surfaces_gpu*")
    set(_gpu_shaders "*test_custom_shaders_gpu*,*test_shader_reload_gpu*,*test_reflections_gpu*,*test_traced_gpu*,*test_mist_gpu*,*test_terrain_gpu*")
    set(_gpu_virtual "*test_virtual_*")
    set(_gpu_effects "*test_fluid_gpu*,*test_screen_gpu*,*test_morphs_gpu*,*test_particles3d_gpu*,*test_hair_gpu*,*test_cloth_gpu*")
    set(_gpu_air "*test_camera_pictures_gpu*,*test_air_light_gpu*,*test_global_illumination_gpu*,*test_weather_gpu*,*test_atmosphere2d_gpu*,*test_decals_gpu*")
    function(ayana_gpu_group suffix)
        add_test(NAME render2d_gpu${suffix} COMMAND ayana_gpu_tests "-sfe=${_gpu_render3d},${_gpu_shaders},${_gpu_virtual},${_gpu_effects},${_gpu_air}")
        set(_names render2d_gpu${suffix})
        foreach(_group ${_gpu_groups})
            add_test(NAME ${_group}_gpu${suffix} COMMAND ayana_gpu_tests "-sf=${_gpu_${_group}}")
            list(APPEND _names ${_group}_gpu${suffix})
        endforeach()
        set_tests_properties(${_names} PROPERTIES LABELS gpu TIMEOUT 300 ${ARGN})
        set(_gpu${suffix}_names ${_names} PARENT_SCOPE)
    endfunction()
    ayana_gpu_group("")
    # The same pixel tests on the Vulkan backend where a Vulkan loader exists
    # (MoltenVK on macOS for development; lavapipe in Linux CI).
    if(TARGET ayana_rhi_vulkan)
        find_library(AYANA_VULKAN_LOADER NAMES vulkan vulkan-1 PATHS /opt/homebrew/lib /usr/local/lib)
        if(AYANA_VULKAN_LOADER)
            ayana_gpu_group("_vulkan" ENVIRONMENT "AYANA_RHI=vulkan")
        endif()
    endif()
    # And on Direct3D 12 (D-381), with the GPU that's there or Windows' software adapter. Label "d3d12": CI runs them, on the
    # software adapter, which takes some minutes.
    if(TARGET ayana_rhi_d3d12)
        ayana_gpu_group("_d3d12")
        set_tests_properties(${_gpu_d3d12_names} PROPERTIES LABELS "gpu;d3d12" TIMEOUT 1500 ENVIRONMENT "AYANA_RHI=d3d12;AYANA_REQUIRE_GPU=1")
    endif()
endif()

# Editor logic without a window or GPU (EditorCommands: steps, file undo; D-052).
if(TARGET ayana-editor)
    add_executable(ayana_editor_tests
        editor/main.cpp
        editor/test_editor_commands.cpp
        editor/test_proposals.cpp
        editor/test_flow.cpp
        editor/test_tools.cpp
        editor/test_mcp.cpp
        editor/test_mcp_server.cpp
    editor/test_agent_host.cpp
    editor/test_assist_session.cpp
        editor/test_sse.cpp
        editor/test_keys.cpp
        editor/test_openai.cpp
        editor/test_anthropic.cpp
        editor/test_recovery.cpp
        editor/test_ui_designer_view.cpp
        editor/test_collider_edit.cpp
        editor/test_particle_presets.cpp
        editor/test_damaged_settings.cpp
        editor/test_game_mouse.cpp
        editor/test_code_buffer.cpp
        editor/test_code_help.cpp
        editor/test_code_look.cpp
        editor/test_code_search.cpp
        editor/test_shader_graph.cpp
        editor/test_shader_reload.cpp
        ${PROJECT_SOURCE_DIR}/editor/app/Recovery.cpp
        ${PROJECT_SOURCE_DIR}/editor/app/Layouts.cpp
        ${PROJECT_SOURCE_DIR}/editor/app/Theme.cpp
        ${PROJECT_SOURCE_DIR}/editor/app/CodeTheme.cpp
        ${PROJECT_SOURCE_DIR}/editor/app/UiKinds.cpp
        ${PROJECT_SOURCE_DIR}/editor/app/AssistApply.cpp
        ${PROJECT_SOURCE_DIR}/editor/app/BuiltinAssets.cpp
        ${PROJECT_SOURCE_DIR}/editor/app/EditorCommands.cpp
        ${PROJECT_SOURCE_DIR}/editor/panels/ColliderEdit.cpp
        ${PROJECT_SOURCE_DIR}/editor/app/ShaderGraph.cpp
        ${PROJECT_SOURCE_DIR}/editor/app/ShaderReload.cpp)
    target_include_directories(ayana_editor_tests PRIVATE ${PROJECT_SOURCE_DIR}/editor/app)
    target_compile_definitions(ayana_editor_tests PRIVATE AYANA_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/assist/fixtures" AYANA_SAMPLES="${PROJECT_SOURCE_DIR}/samples" AYANA_SLANGC="${AYANA_SLANGC}"
        AYANA_LUA_DEFINITIONS="${AYANA_BINDINGS_DIR}/luau/ayana.d.luau" AYANA_MODULE_SDK_DIR="${CMAKE_BINARY_DIR}/sdk"
        AYANA_TEST_FLOW="${CMAKE_CURRENT_SOURCE_DIR}/flow" AYANA_TEST_MANIFEST="${AYANA_MANIFEST}")
    if(TARGET ayana_dotnet)
        target_compile_definitions(ayana_editor_tests PRIVATE AYANA_TEST_MANAGED="${AYANA_MANAGED_DIR}" AYANA_TEST_DOTNET="${AYANA_DOTNET_EXECUTABLE}")
        add_dependencies(ayana_editor_tests ayana_managed)
    endif()
    target_link_libraries(ayana_editor_tests PRIVATE ayana::scene ayana::scripting ayana::assets ayana_assist ayana_code ayana_flow ayana_imgui doctest::doctest)
    ayana_set_warnings(ayana_editor_tests)
    add_test(NAME editor_commands COMMAND ayana_editor_tests)

    # Assist's HTTP client (M3-B1, D-197) against a local server on 127.0.0.1 that answers like the providers' APIs:
    # streaming, headers, error statuses, cancel, time-outs. No test reaches the internet.
    add_executable(ayana_http_tests main.cpp assist/test_http.cpp assist/test_analytics.cpp)
    target_compile_definitions(ayana_http_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)
    target_link_libraries(ayana_http_tests PRIVATE ayana_assist ayana::scripting ayana::http nlohmann::json doctest::doctest)
    ayana_set_warnings(ayana_http_tests)
    add_test(NAME assist_http
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/assist/test_http.py $<TARGET_FILE:ayana_http_tests>)
    set_tests_properties(assist_http PROPERTIES TIMEOUT 120)
endif()


# .NET hosting (D-056), when the SDK is there: start the runtime, connect C# to the C ABI, call it and back.
if(TARGET ayana_dotnet)
    add_executable(ayana_dotnet_tests main.cpp dotnet/test_dotnet.cpp dotnet/test_csharp_scripts.cpp)
    target_compile_definitions(ayana_dotnet_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS
                                                          AYANA_TEST_PROJECTS="${CMAKE_BINARY_DIR}/test-projects")
    target_link_libraries(ayana_dotnet_tests PRIVATE ayana::dotnet ayana::scripting doctest::doctest)
    ayana_set_warnings(ayana_dotnet_tests)
    add_test(NAME dotnet_host COMMAND ayana_dotnet_tests --source-file=*test_dotnet.cpp)
    set_tests_properties(dotnet_host PROPERTIES TIMEOUT 120)
    # Builds a project with dotnet (needs the SDK); leaves it for playtest_csharp.
    add_test(NAME csharp_scripts COMMAND ayana_dotnet_tests --source-file=*test_csharp_scripts.cpp)
    set_tests_properties(csharp_scripts PROPERTIES TIMEOUT 300 FIXTURES_SETUP csharp_project)
    # The editor's C# checks: the Sandbox with the test project's Spinner.cs, and the test project itself.
    foreach(_check csharp hotreload)
        ayana_editor_check(${_check} ${PROJECT_SOURCE_DIR}/samples/Sandbox FIXTURES csharp_project
            ARGS --add ${CMAKE_BINARY_DIR}/test-projects/CSharpBasics/Assets/Scripts/Spinner.cs Assets/Scripts/Spinner.cs
                 --size 1440x900)
    endforeach()
    ayana_editor_check(debugger ${CMAKE_BINARY_DIR}/test-projects/CSharpBasics FIXTURES csharp_project ARGS --size 1440x900)
    # What's made ready while the Hub shows, for the project that was open last (D-437).
    ayana_editor_check(prepare ${CMAKE_BINARY_DIR}/test-projects/CSharpBasics FIXTURES csharp_project ARGS --hub)
    # The first run on a clean account copies Emberwood and opens it (D-087, D-158). Its template is C#.
    add_test(NAME editor_first_run
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/editor/test_first_run.py $<TARGET_FILE:ayana-editor>)
    set_tests_properties(editor_first_run PROPERTIES LABELS "gpu;editor" TIMEOUT 400)
    # Create > Script > C# Script and C++ Behaviour: both builds (needs .NET and the C++ module SDK).
    ayana_editor_check(scripts-ui ${PROJECT_SOURCE_DIR}/samples/Sandbox ARGS --size 1440x900)
    if(TARGET ayana-player)
        add_test(NAME playtest_csharp
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/playtest/test_playtest_csharp.py
                    $<TARGET_FILE:ayana-player> ${CMAKE_BINARY_DIR}/test-projects/CSharpBasics)
        # Both playtests build CSharpBasics in its own Library/Native: one at a time, or one's restore rewrites
        # project.assets.json under the other's NativeAOT publish (NETSDK1047, seen under ctest -j4).
        set_tests_properties(playtest_csharp PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED csharp_project
                             RESOURCE_LOCK csharp_basics_build)
        # NativeAOT (D-059): verified on macOS and Linux (Windows: with packaging, M5). The first run downloads the
        # ILCompiler package from NuGet.
        # The C# platformer template plays exactly like the Lua Sandbox (D-063); NativeAOT too where it's tested.
        set(_aot_flag "")
        if(NOT WIN32)
            set(_aot_flag "--aot")
        endif()
        # The Emberwood sample (D-087): combat, the quest, and (with Pillow) the asset generator.
        add_test(NAME emberwood
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/playtest/test_emberwood.py
                    $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
        set_tests_properties(emberwood PROPERTIES TIMEOUT 900)
        # The Lost Gate sample (D-256): the keys, and the whole game, played by a pilot script.
        if(AYANA_PHYSICS_3D)
            add_test(NAME lost_gate
                COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/playtest/test_lostgate.py
                        $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR})
            set_tests_properties(lost_gate PROPERTIES TIMEOUT 900)
        endif()
        add_test(NAME platformer_cs
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/playtest/test_platformer_cs.py
                    $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR} ${_aot_flag})
        set_tests_properties(platformer_cs PROPERTIES TIMEOUT 900)
        if(NOT WIN32)
            add_test(NAME playtest_csharp_aot
                COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/playtest/test_playtest_csharp.py
                        $<TARGET_FILE:ayana-player> ${CMAKE_BINARY_DIR}/test-projects/CSharpBasics --aot)
            set_tests_properties(playtest_csharp_aot PROPERTIES TIMEOUT 900 FIXTURES_REQUIRED csharp_project
                                 RESOURCE_LOCK csharp_basics_build)
        endif()
    endif()
endif()

# Crash reports (D-204). Sanitizer builds report crashes themselves.
if(TARGET ayana-player AND NOT AYANA_SANITIZE)
    add_test(NAME crash_reports
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/install/test_crash_reports.py
                $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR}/samples/Sandbox)
    if(TARGET ayana-editor)
        add_test(NAME crash_reports_editor
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/install/test_crash_reports.py
                    $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR}/samples/Sandbox --editor $<TARGET_FILE:ayana-editor>)
        set_tests_properties(crash_reports_editor PROPERTIES LABELS "gpu;editor" TIMEOUT 300)
    endif()
endif()

# An installed copy runs without the source and build folders (D-203).
if(TARGET ayana-player AND TARGET ayana-editor)
    set(_installed_flags --cpp)
    if(TARGET ayana_dotnet)
        list(APPEND _installed_flags --dotnet)
    endif()
    if(AYANA_DXC)
        list(APPEND _installed_flags --dxc)
    endif()
    add_test(NAME installed_copy
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/install/test_installed_copy.py
                ${CMAKE_COMMAND} ${CMAKE_BINARY_DIR} ${PROJECT_SOURCE_DIR} ${_installed_flags})
    set_tests_properties(installed_copy PROPERTIES TIMEOUT 900)
    if(APPLE)
        add_test(NAME mac_app
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/install/test_installed_copy.py
                    ${CMAKE_COMMAND} ${CMAKE_BINARY_DIR} ${PROJECT_SOURCE_DIR} ${_installed_flags} --app)
        set_tests_properties(mac_app PROPERTIES TIMEOUT 900 LABELS "gpu;editor")
    endif()
endif()

# Packaged games (D-207): Meadow Dash in each language, played without Ayana or the project.
if(TARGET ayana-build)
    set(_languages lua,cpp)
    if(TARGET ayana_dotnet)
        set(_languages lua,csharp,cpp)
    endif()
    add_test(NAME packaged_game
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/install/test_packaged_game.py
                $<TARGET_FILE:ayana-build> ${PROJECT_SOURCE_DIR} ${CMAKE_BINARY_DIR} ${_languages} $<$<BOOL:${APPLE}>:--window>)
    set_tests_properties(packaged_game PROPERTIES TIMEOUT 900)
    # What a build machine asks for: a version, a .zip, the game played once, a report and a workflow (D-384).
    add_test(NAME build_automation
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/install/test_build_automation.py $<TARGET_FILE:ayana-build>)
    set_tests_properties(build_automation PROPERTIES TIMEOUT 600)
    # A game with a package in it, and packaged (TODO 7.2).
    add_test(NAME package_in_game
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/install/test_packages.py $<TARGET_FILE:ayana-build> $<TARGET_FILE:ayana-player> $<$<TARGET_EXISTS:ayana_dotnet>:csharp>)
    set_tests_properties(package_in_game PROPERTIES LABELS package TIMEOUT 400)
    # Players' mods, in the project and in the packaged game (D-408).
    add_test(NAME mods_in_game COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/install/test_mods.py $<TARGET_FILE:ayana-build> $<TARGET_FILE:ayana-player>)
    set_tests_properties(mods_in_game PROPERTIES LABELS package TIMEOUT 400)
    # Where packages come from: folders, .zip files (broken ones too) and Git, and the lock file (D-405).
    add_executable(ayana_packaging_tests main.cpp test_package_sources.cpp)
    target_compile_definitions(ayana_packaging_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)
    target_link_libraries(ayana_packaging_tests PRIVATE ayana::packaging ayana_platform_sdl3 doctest::doctest)
    ayana_set_warnings(ayana_packaging_tests)
    add_test(NAME package_sources COMMAND ayana_packaging_tests)
endif()

# C++ gameplay modules (D-060): builds a project's Source/ with CMake against the staged SDK; leaves it for playtest_cpp.
if(TARGET ayana_scripting)
    add_executable(ayana_module_tests main.cpp modules/test_native_modules.cpp)
    target_compile_definitions(ayana_module_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS
                                                          AYANA_TEST_PROJECTS="${CMAKE_BINARY_DIR}/test-projects")
    target_link_libraries(ayana_module_tests PRIVATE ayana::scripting doctest::doctest)
    ayana_set_warnings(ayana_module_tests)
    add_dependencies(ayana_module_tests ayana_module_sdk)
    add_test(NAME cpp_modules COMMAND ayana_module_tests)
    set_tests_properties(cpp_modules PROPERTIES TIMEOUT 600 FIXTURES_SETUP cpp_project)
    # The editor's C++ checks, on a copy of the project cpp_modules leaves.
    foreach(_check cpp cpp-hotreload)
        ayana_editor_check(${_check} ${CMAKE_BINARY_DIR}/test-projects/CppBasics FIXTURES cpp_project ARGS --size 1440x900)
    endforeach()
    # Both languages compile in the background as a project opens (D-435).
    if(TARGET ayana_dotnet_tests)
        ayana_editor_check(open-scripts ${CMAKE_BINARY_DIR}/test-projects/CppBasics FIXTURES cpp_project csharp_project
            ARGS --add ${CMAKE_BINARY_DIR}/test-projects/CSharpBasics/Assets/Scripts/Spinner.cs Assets/Scripts/Spinner.cs
                 --background-scripts --size 1440x900)
    else()
        ayana_editor_check(open-scripts ${CMAKE_BINARY_DIR}/test-projects/CppBasics FIXTURES cpp_project ARGS --background-scripts --size 1440x900)
    endif()
endif()
if(TARGET ayana_scripting AND TARGET ayana-player)
    add_test(NAME playtest_cpp
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/playtest/test_playtest_cpp.py
                $<TARGET_FILE:ayana-player> ${CMAKE_BINARY_DIR}/test-projects/CppBasics)
    set_tests_properties(playtest_cpp PROPERTIES TIMEOUT 300 FIXTURES_REQUIRED cpp_project)
endif()

# M3-G (D-169): every script API function reaches Lua, C# and C++, and each case in tests/gameplay/ plays the same in
# every language: the same "parity: " log lines in order and the same watched values.
if(DEFINED AYANA_MANIFEST)
    add_test(NAME api_parity
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/gameplay/check_api_parity.py
                ${AYANA_MANIFEST} ${AYANA_BINDINGS_DIR} ${PROJECT_SOURCE_DIR})
endif()
if(TARGET ayana-player)
    set(_parity_languages lua)
    if(TARGET ayana_dotnet)
        list(APPEND _parity_languages csharp)
    endif()
    if(TARGET ayana_scripting)
        list(APPEND _parity_languages cpp)
    endif()
    list(JOIN _parity_languages "," _parity_languages)
    file(GLOB _parity_cases CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/gameplay ${CMAKE_CURRENT_SOURCE_DIR}/gameplay/*/case.json)
    foreach(_case ${_parity_cases})
        set(_flow) # a case that's a graph is written in each language first (D-426). The tool comes later in the top CMakeLists.txt.
        if(_case MATCHES "^flow_")
            set(_flow --flow ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ayana-flow${CMAKE_EXECUTABLE_SUFFIX} ${AYANA_MANIFEST})
        endif()
        get_filename_component(_case ${_case} DIRECTORY)
        if(_case STREQUAL "path3d" AND NOT (AYANA_NAVIGATION AND AYANA_PHYSICS_3D))
            continue()
        endif()
        add_test(NAME gameplay_${_case}
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/gameplay/run_parity.py
                    $<TARGET_FILE:ayana-player> ${CMAKE_CURRENT_SOURCE_DIR}/gameplay/${_case}
                    --languages ${_parity_languages} ${_flow})
        set_tests_properties(gameplay_${_case} PROPERTIES LABELS gameplay TIMEOUT 900)
        if(_flow) # and the copies that run while the graph is watched do the same (D-429)
            add_test(NAME gameplay_${_case}_watched
                COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/gameplay/run_parity.py
                        $<TARGET_FILE:ayana-player> ${CMAKE_CURRENT_SOURCE_DIR}/gameplay/${_case}
                        --languages ${_parity_languages} ${_flow} --watched)
            set_tests_properties(gameplay_${_case}_watched PROPERTIES LABELS gameplay TIMEOUT 900)
        endif()
    endforeach()
    # The sample that's made only with Flow (TODO 8.8, D-432), its graphs in each language.
    add_test(NAME sample_fireflies
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/samples/test_fireflies.py $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR}
                ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ayana-flow${CMAKE_EXECUTABLE_SUFFIX} ${AYANA_MANIFEST} ${_parity_languages})
    set_tests_properties(sample_fireflies PROPERTIES LABELS "gameplay;sample" TIMEOUT 900)
    # Sample games written in every language (D-192) are played through the same way; case.json's "languages"
    # says which ones a sample has so far.
    # Meadow Dash's Lua project, written by the export tool, played in the editor from its menu.
    set(_meadow ${CMAKE_BINARY_DIR}/test-projects/MeadowDash-Lua)
    add_test(NAME sample_export_meadow_dash
        COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/samples/export_sample.py
                ${PROJECT_SOURCE_DIR}/samples/MeadowDash lua ${_meadow} --replace)
    set_tests_properties(sample_export_meadow_dash PROPERTIES LABELS sample FIXTURES_SETUP meadow_dash_project)
    ayana_editor_check(sample ${_meadow} FIXTURES meadow_dash_project ARGS --size 1440x900)
    file(GLOB _sample_cases CONFIGURE_DEPENDS RELATIVE ${PROJECT_SOURCE_DIR}/samples ${PROJECT_SOURCE_DIR}/samples/*/case.json)
    foreach(_case ${_sample_cases})
        get_filename_component(_case ${_case} DIRECTORY)
        add_test(NAME sample_${_case}
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/gameplay/run_parity.py
                    $<TARGET_FILE:ayana-player> ${PROJECT_SOURCE_DIR}/samples/${_case}
                    --languages ${_parity_languages})
        set_tests_properties(sample_${_case} PROPERTIES LABELS "gameplay;sample" TIMEOUT 900)
    endforeach()
endif()
