# Asset database and importers. Depends on core and math (render consumes its data).
add_library(ayana_assets STATIC
    src/AssetDatabase.cpp
    src/Aseprite.cpp
    src/CgltfImpl.c
    src/Compress.cpp
    src/Detail.cpp
    src/Image.cpp
    src/Import.cpp
    src/Sky.cpp
    src/Slicing.cpp
    src/Tangents.cpp
    src/Model.cpp
    src/Project.cpp
    ${mikktspace_SOURCE_DIR}/mikktspace.c)
add_library(ayana::assets ALIAS ayana_assets)
target_include_directories(ayana_assets PUBLIC include)
target_link_libraries(ayana_assets PUBLIC ayana::core ayana::math PRIVATE stb::stb bc7enc meshoptimizer)
target_include_directories(ayana_assets SYSTEM PRIVATE ${cgltf_SOURCE_DIR} ${mikktspace_SOURCE_DIR})
set_source_files_properties(src/CgltfImpl.c ${mikktspace_SOURCE_DIR}/mikktspace.c PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
if(AYANA_SANITIZE) # MikkTSpace turns a number by 32 - 0 bits, which C leaves open; every processor makes the right thing of it
    set_property(SOURCE ${mikktspace_SOURCE_DIR}/mikktspace.c APPEND PROPERTY COMPILE_OPTIONS -fno-sanitize=shift-exponent)
endif()
ayana_set_warnings(ayana_assets)
