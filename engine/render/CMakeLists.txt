add_library(ayana_render STATIC
    src/Atlas.cpp
    src/Camera.cpp
    src/Camera2D.cpp
    src/Cascades.cpp
    src/ClothMesh.cpp
    src/Font.cpp
    src/FontCache.cpp
    src/MaterialAsset.cpp
    src/MaterialCache.cpp
    src/Frustum.cpp
    src/LightGrid.cpp
    src/LocalShadows.cpp
    src/Mesh.cpp
    src/ModelCache.cpp
    src/PassList.cpp
    src/Renderer.cpp
    src/SteadySize.cpp
    src/Screenshot.cpp
    src/ShaderAsset.cpp
    src/SkyCache.cpp
    src/Sprite.cpp
    src/Styles.cpp
    src/ColorGlyphs.cpp
    src/TextShaping.cpp
    src/TextureCache.cpp
    src/passes/Bloom.cpp src/passes/Shafts.cpp
    src/passes/Context.cpp
    src/passes/Lights2D.cpp
    src/passes/Occlusion.cpp
    src/passes/Output.cpp
    src/passes/SelectionOutline.cpp
    src/passes/Scene2D.cpp
    src/passes/Scene3D.cpp
    src/passes/Screen.cpp
    src/passes/Sprites.cpp
    src/passes/Water2D.cpp
    src/passes/Haze2D.cpp
    src/passes/Weather2D.cpp
    src/passes/Mist.cpp
    src/passes/Decals.cpp
    src/passes/RayTracing.cpp
    src/passes/Particles3D.cpp
    src/passes/Weather.cpp
    src/passes/VirtualGeometry.cpp
    src/passes/GlobalIllumination.cpp
    src/passes/Reflections.cpp
    src/passes/Fluid.cpp
    src/passes/Hair.cpp
    src/passes/Lamplight.cpp
    src/passes/Foliage.cpp src/passes/FarPictures.cpp
    src/PlantShapes.cpp
    src/passes/Gi2D.cpp
    src/passes/PixelWorlds.cpp
    src/TerrainCache.cpp
    src/VirtualMesh.cpp)
add_library(ayana::render ALIAS ayana_render)
target_include_directories(ayana_render PUBLIC include)
target_link_libraries(ayana_render PUBLIC ayana::core ayana::math ayana::reflect ayana::assets ayana::platform ayana::rhi PRIVATE stb::stb ayana_harfbuzz ayana_sheenbidi)
ayana_set_warnings(ayana_render)

# The styles that come with the engine (D-355), as text: they're compiled as a project's own shaders are.
set(_styles "")
foreach(_style Outline Glow Dissolve Flash "Palette Swap" Toon "Rim Light")
    string(TOLOWER "${_style}" _file)
    string(REPLACE " " "_" _file "${_file}")
    set(_file ${PROJECT_SOURCE_DIR}/shaders/styles/${_file}.shader)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_file})
    file(READ ${_file} _text)
    string(APPEND _styles "    {\"engine:${_style}\", R\"style(${_text})style\"},\n")
endforeach()
foreach(_part terrain.shader terrain_eight.shader terrain.slangh) # and the ones that draw landscapes (D-367, D-468)
    set(_file ${PROJECT_SOURCE_DIR}/shaders/${_part})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_file})
    file(READ ${_file} _${_part})
endforeach()
set(_terrain "${_terrain.shader}${_terrain.slangh}")
set(_terrain_eight "${_terrain_eight.shader}${_terrain.slangh}")
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/StyleFiles.h CONTENT [[
#pragma once
#include <string_view>
#include <utility>
inline constexpr std::pair<std::string_view, std::string_view> kStyleFiles[] = {
@_styles@};
inline constexpr std::string_view kTerrainFile = R"style(@_terrain@)style", kTerrainEightFile = R"style(@_terrain_eight@)style";
]] @ONLY)
target_include_directories(ayana_render PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)

ayana_add_shaders(ayana_render
    SOURCES
        ${PROJECT_SOURCE_DIR}/shaders/mesh_pbr.slang
        ${PROJECT_SOURCE_DIR}/shaders/mesh_shadow.slang
        ${PROJECT_SOURCE_DIR}/shaders/mesh_motion.slang
        ${PROJECT_SOURCE_DIR}/shaders/ambient_occlusion.slang
        ${PROJECT_SOURCE_DIR}/shaders/temporal.slang
        ${PROJECT_SOURCE_DIR}/shaders/upscale.slang
        ${PROJECT_SOURCE_DIR}/shaders/depth_of_field.slang
        ${PROJECT_SOURCE_DIR}/shaders/motion_blur.slang
        ${PROJECT_SOURCE_DIR}/shaders/picture.slang
        ${PROJECT_SOURCE_DIR}/shaders/motion_tiles.slang
        ${PROJECT_SOURCE_DIR}/shaders/particles3d.slang
        ${PROJECT_SOURCE_DIR}/shaders/depth_pyramid.slang
        ${PROJECT_SOURCE_DIR}/shaders/occlusion.slang
        ${PROJECT_SOURCE_DIR}/shaders/virtual_geometry.slang
        ${PROJECT_SOURCE_DIR}/shaders/global_illumination.slang
        ${PROJECT_SOURCE_DIR}/shaders/fluid.slang
        ${PROJECT_SOURCE_DIR}/shaders/fluid_surface.slang
        ${PROJECT_SOURCE_DIR}/shaders/hair.slang
        ${PROJECT_SOURCE_DIR}/shaders/foliage.slang
        ${PROJECT_SOURCE_DIR}/shaders/far.slang
        ${PROJECT_SOURCE_DIR}/shaders/gi2d.slang
        ${PROJECT_SOURCE_DIR}/shaders/sky.slang
        ${PROJECT_SOURCE_DIR}/shaders/weather.slang
        ${PROJECT_SOURCE_DIR}/shaders/line.slang
        ${PROJECT_SOURCE_DIR}/shaders/grid.slang
        ${PROJECT_SOURCE_DIR}/shaders/meter.slang
        ${PROJECT_SOURCE_DIR}/shaders/tonemap.slang
        ${PROJECT_SOURCE_DIR}/shaders/color_filter.slang
        ${PROJECT_SOURCE_DIR}/shaders/selection_outline.slang
        ${PROJECT_SOURCE_DIR}/shaders/sprite.slang
        ${PROJECT_SOURCE_DIR}/shaders/light2d.slang
        ${PROJECT_SOURCE_DIR}/shaders/bloom.slang
        ${PROJECT_SOURCE_DIR}/shaders/shafts.slang
        ${PROJECT_SOURCE_DIR}/shaders/grid2d.slang
        ${PROJECT_SOURCE_DIR}/shaders/water2d.slang
        ${PROJECT_SOURCE_DIR}/shaders/haze2d.slang
        ${PROJECT_SOURCE_DIR}/shaders/weather2d.slang
        ${PROJECT_SOURCE_DIR}/shaders/reflection_probe.slang
        ${PROJECT_SOURCE_DIR}/shaders/mist_light.slang
        ${PROJECT_SOURCE_DIR}/shaders/decal_picture.slang
        ${PROJECT_SOURCE_DIR}/shaders/mesh_rich.slang
        ${PROJECT_SOURCE_DIR}/shaders/sprite_air.slang
    RAYS
        ${PROJECT_SOURCE_DIR}/shaders/mesh_pbr_rays.slang
        ${PROJECT_SOURCE_DIR}/shaders/mesh_rich_rays.slang
        ${PROJECT_SOURCE_DIR}/shaders/ray_triangles.slang
    INCLUDE_DIRS
        ${PROJECT_SOURCE_DIR}/shaders)

ayana_reflect(ayana_render NAME render HEADERS include/ayana/render/Sprite.h include/ayana/render/RenderWorld.h include/ayana/render/MaterialAsset.h include/ayana/render/Font.h)
