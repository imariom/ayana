# Vulkan RHI backend: Linux / Steam Deck, Windows, and macOS through MoltenVK
# (development only). volk loads the Vulkan loader at runtime: no link-time
# dependency, so the backend builds everywhere and reports "no Vulkan" at
# runtime where there's none.
add_library(ayana_rhi_vulkan STATIC
    VulkanDevice.cpp
    VulkanImpl.cpp
    ${volk_SOURCE_DIR}/volk.c)
target_link_libraries(ayana_rhi_vulkan PUBLIC ayana::rhi PRIVATE ${CMAKE_DL_LIBS})
target_include_directories(ayana_rhi_vulkan SYSTEM PRIVATE
    ${VulkanHeaders_SOURCE_DIR}/include
    ${volk_SOURCE_DIR}
    ${VulkanMemoryAllocator_SOURCE_DIR}/include)
target_compile_definitions(ayana_rhi_vulkan PRIVATE VK_NO_PROTOTYPES)
if(APPLE)
    target_compile_definitions(ayana_rhi_vulkan PRIVATE VK_USE_PLATFORM_METAL_EXT)
elseif(WIN32)
    target_compile_definitions(ayana_rhi_vulkan PRIVATE VK_USE_PLATFORM_WIN32_KHR NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
ayana_add_shaders(ayana_rhi_vulkan SOURCES ../shaders/depth_resolve.slang NO_METAL)
ayana_set_warnings(ayana_rhi_vulkan)
# `VkFooInfo x{VK_STRUCTURE_TYPE_FOO}` (zero-initialize the rest) is the idiomatic
# way to fill Vulkan structs; the warning would fire on every one of them.
if(NOT MSVC)
    target_compile_options(ayana_rhi_vulkan PRIVATE -Wno-missing-field-initializers)
endif()
set_source_files_properties(VulkanImpl.cpp ${volk_SOURCE_DIR}/volk.c PROPERTIES COMPILE_OPTIONS
                            "$<IF:$<COMPILE_LANG_AND_ID:CXX,MSVC>,/w,$<IF:$<COMPILE_LANG_AND_ID:C,MSVC>,/w,-w>>")
ayana_register_rhi_backend(ayana_rhi_vulkan)
