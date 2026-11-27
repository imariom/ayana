# Direct3D 12 backend (not implemented)

Reserved for the Direct3D 12 implementation of the Ayana RHI. Target platforms: Windows, Xbox-class PC targets.

To implement it, follow the steps in docs/ARCHITECTURE.md ("Adding an RHI backend"):

1. Add a `CMakeLists.txt` here that builds `ayana_rhi_d3d12` and calls
   `ayana_register_rhi_backend(ayana_rhi_d3d12)`.
2. Implement `ayana::rhi::Device`, `CommandList` and `Swapchain`.
3. Define `extern "C" void ayana_register_ayana_rhi_d3d12()` that calls
   `ayana::rhi::registerBackend(...)`.
4. Add `add_subdirectory(d3d12)` in `engine/rhi/CMakeLists.txt` behind a platform check.
