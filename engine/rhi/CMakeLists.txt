# RHI interface (backend-agnostic) + backends.
add_library(ayana_rhi STATIC src/Rhi.cpp)
add_library(ayana::rhi ALIAS ayana_rhi)
target_include_directories(ayana_rhi PUBLIC include)
target_link_libraries(ayana_rhi PUBLIC ayana::core ayana::platform)
ayana_set_warnings(ayana_rhi)

if(APPLE AND AYANA_BUILD_RENDERER)
    add_subdirectory(metal)
endif()
if(AYANA_BUILD_RENDERER AND AYANA_RHI_VULKAN)
    add_subdirectory(vulkan)
endif()
# Reads compiled Direct3D shaders: plain bytes, so it builds and is tested everywhere.
add_library(ayana_dxil STATIC d3d12/Dxil.cpp)
target_include_directories(ayana_dxil PUBLIC d3d12)
target_link_libraries(ayana_dxil PUBLIC ayana::core)
ayana_set_warnings(ayana_dxil)
if(AYANA_BUILD_RENDERER AND AYANA_RHI_D3D12)
    add_subdirectory(d3d12)
endif()
# webgpu/ is reserved for a future backend (see its README).
