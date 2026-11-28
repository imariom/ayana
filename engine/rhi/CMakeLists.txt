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
# d3d12/, vulkan/ and webgpu/ are reserved for future backends (see their READMEs).
