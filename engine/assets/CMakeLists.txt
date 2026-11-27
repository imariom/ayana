# Asset database and importers. Depends on core only (render consumes its data).
add_library(ayana_assets STATIC
    src/AssetDatabase.cpp
    src/Image.cpp
    src/Project.cpp)
add_library(ayana::assets ALIAS ayana_assets)
target_include_directories(ayana_assets PUBLIC include)
target_link_libraries(ayana_assets PUBLIC ayana::core PRIVATE stb::stb)
ayana_set_warnings(ayana_assets)
