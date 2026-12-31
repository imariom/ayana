# ayana-flow: writes the script of a Flow graph without the editor (D-426). For tests and builds; it isn't installed.
add_executable(ayana-flow main.cpp)
target_link_libraries(ayana-flow PRIVATE ayana_flow)
target_compile_features(ayana-flow PRIVATE cxx_std_20)
ayana_set_warnings(ayana-flow)
