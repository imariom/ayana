# Unit tests. One executable, many doctest test cases.
add_executable(ayana_tests
    main.cpp
    test_core.cpp
    test_math.cpp
    test_log.cpp
    test_memory.cpp
    test_jobs.cpp)
target_link_libraries(ayana_tests PRIVATE ayana::core ayana::math doctest::doctest)
ayana_set_warnings(ayana_tests)

# Register each test file as its own ctest entry (by doctest source-file filter)
# so failures are easy to locate in CTest output.
foreach(_suite core math log memory jobs)
    add_test(NAME ${_suite} COMMAND ayana_tests --source-file=*test_${_suite}.cpp)
endforeach()
