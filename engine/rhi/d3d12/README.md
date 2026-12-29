# Direct3D 12 backend

Windows only (D-381). Its shaders are compiled with Microsoft's DXC, which CMake downloads and the editor ships with (D-387);
`-DAYANA_RHI_D3D12=OFF` leaves both out.

* **Use it:** `ayana-editor --rhi d3d12`, `ayana-player --rhi d3d12`, the variable `AYANA_RHI=d3d12`, or Preferences > Graphics backend.
  Without any of these, Windows uses Vulkan, and Direct3D 12 when Vulkan can't start.
* **Test it:** `ctest --preset windows-debug -L d3d12` runs every GPU test on it.
* **`AYANA_VALIDATION=1`** turns on Direct3D's debug layer (the Windows feature "Graphics Tools") and logs what it says.
* **`AYANA_D3D12_ADAPTER=warp`** uses Windows' software adapter instead of the GPU, as CI does. It's slow.

| File | What it holds |
|---|---|
| `D3D12Device.cpp` | Device, command list and swapchain |
| `Dxil.h`, `Dxil.cpp` | Packs of compiled shaders, and what's read out of one. Built and tested on every system |
| `../shaders/depth_resolve.slang` | Resolves multisampled depth, which Direct3D 12 only does itself on some GPUs |
