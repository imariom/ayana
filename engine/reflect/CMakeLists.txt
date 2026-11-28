# Runtime reflection (D-032): type descriptions filled in by the code that
# tools/reflect/ayana_reflect.py generates from annotated headers.
add_library(ayana_reflect STATIC src/Registry.cpp)
add_library(ayana::reflect ALIAS ayana_reflect)
target_include_directories(ayana_reflect PUBLIC include)
target_link_libraries(ayana_reflect PUBLIC ayana::core ayana::math ayana::ecs)
ayana_set_warnings(ayana_reflect)
