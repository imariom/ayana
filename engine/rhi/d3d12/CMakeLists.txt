# Direct3D 12 RHI backend (D-381): Windows. d3d12.dll and dxgi.dll are part of the system. Real GPUs, or the system's software
# adapter (WARP) where there's none or AYANA_D3D12_ADAPTER=warp asks for it.
add_library(ayana_rhi_d3d12 STATIC
    D3D12Device.cpp
    ${D3D12MemoryAllocator_SOURCE_DIR}/src/D3D12MemAlloc.cpp)
target_link_libraries(ayana_rhi_d3d12 PUBLIC ayana::rhi PRIVATE ayana_dxil d3d12 dxgi dxguid)
target_include_directories(ayana_rhi_d3d12 SYSTEM PRIVATE ${D3D12MemoryAllocator_SOURCE_DIR}/include)
target_compile_definitions(ayana_rhi_d3d12 PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ayana_add_shaders(ayana_rhi_d3d12 SOURCES ../shaders/depth_resolve.slang NO_METAL)
ayana_set_warnings(ayana_rhi_d3d12)
set_source_files_properties(${D3D12MemoryAllocator_SOURCE_DIR}/src/D3D12MemAlloc.cpp PROPERTIES COMPILE_OPTIONS
                            "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")
ayana_register_rhi_backend(ayana_rhi_d3d12)
