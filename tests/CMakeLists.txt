# Unit tests. One executable, many doctest test cases.
add_executable(ayana_tests
    main.cpp
    test_core.cpp
    test_math.cpp
    test_log.cpp
    test_memory.cpp
    test_jobs.cpp
    test_assets.cpp)
target_link_libraries(ayana_tests PRIVATE ayana::core ayana::math ayana::assets doctest::doctest)
ayana_set_warnings(ayana_tests)

# Register each test file as its own ctest entry (by doctest source-file filter)
# so failures are easy to locate in CTest output.
foreach(_suite core math log memory jobs assets)
    add_test(NAME ${_suite} COMMAND ayana_tests --source-file=*test_${_suite}.cpp)
endforeach()

# GPU smoke tests: launch the real executables for a few frames and save a
# screenshot. They need a GPU and a window server, so CI skips the "gpu" label
# (ctest -LE gpu).
if(TARGET ayana-player)
    add_test(NAME smoke_player
        COMMAND ayana-player --frames 30 --screenshot ${CMAKE_BINARY_DIR}/smoke-player.png)
    set_tests_properties(smoke_player PROPERTIES LABELS gpu TIMEOUT 60)
endif()
if(TARGET ayana-editor)
    add_test(NAME smoke_editor
        COMMAND ayana-editor --frames 30 --size 1280x800 --screenshot ${CMAKE_BINARY_DIR}/smoke-editor.png)
    set_tests_properties(smoke_editor PROPERTIES LABELS gpu TIMEOUT 60)
endif()
