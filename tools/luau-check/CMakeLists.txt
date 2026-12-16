# ayana-luau-check: type-checks Luau scripts against the generated ayana.d.luau (D-054). Luau.Analysis is MIT,
# from the same pinned Luau as the VM; it isn't linked into the editor or the player (yet: M3-B2's code editor).
add_executable(ayana-luau-check main.cpp)
target_link_libraries(ayana-luau-check PRIVATE Luau.Analysis Luau.Ast Luau.Config Luau.Common)
target_compile_features(ayana-luau-check PRIVATE cxx_std_20)
ayana_set_warnings(ayana-luau-check)

# The generated Luau type definitions (D-054): the Sandbox and Meadow Dash scripts and a strict, typed use of the whole API
# check clean; a script with known mistakes reports exactly those.
if(AYANA_BUILD_TESTS AND TARGET ayana_bindings)
    file(GLOB _sandbox_scripts CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/samples/Sandbox/Assets/Scripts/*.lua
                               ${PROJECT_SOURCE_DIR}/samples/MeadowDash/lua/*.lua)
    add_test(NAME luau_definitions
        COMMAND ayana-luau-check --definitions ${AYANA_BINDINGS_DIR}/luau/ayana.d.luau
                ${_sandbox_scripts} ${PROJECT_SOURCE_DIR}/tests/luau/typed_api.lua)
    add_test(NAME luau_definitions_catch_errors
        COMMAND ayana-luau-check --definitions ${AYANA_BINDINGS_DIR}/luau/ayana.d.luau
                ${PROJECT_SOURCE_DIR}/tests/luau/bad_api.lua)
    set_tests_properties(luau_definitions_catch_errors PROPERTIES PASS_REGULAR_EXPRESSION "\n5 problem\\(s\\)")
endif()
