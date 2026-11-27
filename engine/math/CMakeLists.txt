add_library(ayana_math STATIC
    src/Mat4.cpp
    src/Quat.cpp)
add_library(ayana::math ALIAS ayana_math)
target_include_directories(ayana_math PUBLIC include)
target_link_libraries(ayana_math PUBLIC ayana::core)
ayana_set_warnings(ayana_math)
