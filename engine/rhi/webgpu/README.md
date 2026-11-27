# WebGPU backend (not implemented)

Reserved for the WebGPU implementation of the Ayana RHI. Target platforms: Web (via Emscripten / Dawn).

To implement it, follow the steps in docs/ARCHITECTURE.md ("Adding an RHI backend"):

1. Add a `CMakeLists.txt` here that builds `ayana_rhi_webgpu` and calls
   `ayana_register_rhi_backend(ayana_rhi_webgpu)`.
2. Implement `ayana::rhi::Device`, `CommandList` and `Swapchain`.
3. Define `extern "C" void ayana_register_ayana_rhi_webgpu()` that calls
   `ayana::rhi::registerBackend(...)`.
4. Add `add_subdirectory(webgpu)` in `engine/rhi/CMakeLists.txt` behind a platform check.
