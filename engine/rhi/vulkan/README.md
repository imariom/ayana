# Vulkan backend (not implemented)

Reserved for the Vulkan implementation of the Ayana RHI. Target platforms: Linux, Steam Deck, Android, Windows (optional).

To implement it, follow the steps in docs/ARCHITECTURE.md ("Adding an RHI backend"):

1. Add a `CMakeLists.txt` here that builds `ayana_rhi_vulkan` and calls
   `ayana_register_rhi_backend(ayana_rhi_vulkan)`.
2. Implement `ayana::rhi::Device`, `CommandList` and `Swapchain`.
3. Define `extern "C" void ayana_register_ayana_rhi_vulkan()` that calls
   `ayana::rhi::registerBackend(...)`.
4. Add `add_subdirectory(vulkan)` in `engine/rhi/CMakeLists.txt` behind a platform check.
