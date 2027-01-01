# Asset database and importers. Depends on core and math (render consumes its data).
add_library(ayana_assets STATIC
    src/AssetDatabase.cpp
    src/Aseprite.cpp
    src/CgltfImpl.c
    src/Compress.cpp
    src/Detail.cpp
    src/Image.cpp
    src/Import.cpp
    src/Look.cpp
    src/MapFile.cpp
    src/Sky.cpp
    src/SpineFile.cpp
    src/Slicing.cpp
    src/Tangents.cpp
    src/Caves.cpp
    src/Planting.cpp
    src/Terrain.cpp
    src/Model.cpp
    src/Mods.cpp
    src/Package.cpp
    src/Project.cpp
    src/VirtualMesh.cpp
    ${mikktspace_SOURCE_DIR}/mikktspace.c)
add_library(ayana::assets ALIAS ayana_assets)
target_include_directories(ayana_assets PUBLIC include)
target_link_libraries(ayana_assets PUBLIC ayana::core ayana::math PRIVATE stb::stb bc7enc meshoptimizer)
# Virtualized geometry (D-289): meshoptimizer's cluster LOD builder lives in its demo folder (MIT, as the library).
target_include_directories(ayana_assets SYSTEM PRIVATE ${cgltf_SOURCE_DIR} ${mikktspace_SOURCE_DIR} ${meshoptimizer_SOURCE_DIR}/src ${meshoptimizer_SOURCE_DIR}/demo)
if(NOT MSVC)
    set_source_files_properties(src/VirtualMesh.cpp PROPERTIES COMPILE_OPTIONS -O2) # in debug builds too, as meshoptimizer
endif()
set_source_files_properties(src/CgltfImpl.c ${mikktspace_SOURCE_DIR}/mikktspace.c PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
if(AYANA_SANITIZE) # MikkTSpace turns a number by 32 - 0 bits, which C leaves open; every processor makes the right thing of it
    set_property(SOURCE ${mikktspace_SOURCE_DIR}/mikktspace.c APPEND PROPERTY COMPILE_OPTIONS -fno-sanitize=shift-exponent)
endif()
ayana_set_warnings(ayana_assets)
