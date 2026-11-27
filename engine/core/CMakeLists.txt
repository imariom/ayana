add_library(ayana_core STATIC
    src/Version.cpp)
add_library(ayana::core ALIAS ayana_core)
target_include_directories(ayana_core PUBLIC include)
target_compile_features(ayana_core PUBLIC cxx_std_20)
target_compile_definitions(ayana_core PUBLIC
    AYANA_VERSION_STRING="${PROJECT_VERSION}")
ayana_set_warnings(ayana_core)
