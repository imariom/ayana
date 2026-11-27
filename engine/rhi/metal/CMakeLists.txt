add_library(ayana_rhi_metal STATIC
    MetalDevice.cpp
    MetalImpl.cpp)
target_link_libraries(ayana_rhi_metal
    PUBLIC ayana::rhi metal_cpp::metal_cpp)
ayana_set_warnings(ayana_rhi_metal)
# MetalImpl.cpp only instantiates metal-cpp internals.
set_source_files_properties(MetalImpl.cpp PROPERTIES COMPILE_OPTIONS "-w")
ayana_register_rhi_backend(ayana_rhi_metal)
