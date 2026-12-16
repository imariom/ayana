# Asset database and importers. Depends on core and math (render consumes its data).
add_library(ayana_assets STATIC
    src/AssetDatabase.cpp
    src/CgltfImpl.c
    src/Image.cpp
    src/Import.cpp
    src/Slicing.cpp
    src/Model.cpp
    src/Project.cpp)
add_library(ayana::assets ALIAS ayana_assets)
target_include_directories(ayana_assets PUBLIC include)
target_link_libraries(ayana_assets PUBLIC ayana::core ayana::math PRIVATE stb::stb)
target_include_directories(ayana_assets SYSTEM PRIVATE ${cgltf_SOURCE_DIR})
set_source_files_properties(src/CgltfImpl.c PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
ayana_set_warnings(ayana_assets)
