# Third-party notices

Ayana is MIT-licensed (see LICENSE). It uses the following third-party components. All versions are
pinned in `cmake/Dependencies.cmake`; vendored files live in the paths listed.

| Component | Version / pin | License | Used for | Ships in binaries |
|---|---|---|---|---|
| [CPM.cmake](https://github.com/cpm-cmake/CPM.cmake) | v0.43.2 (vendored `cmake/CPM.cmake`) | MIT | Dependency fetching | No |
| [SDL3](https://github.com/libsdl-org/SDL) | `release-3.4.20` | zlib | Window, input, gamepad | Yes |
| [Dear ImGui](https://github.com/ocornut/imgui) | `v1.93.1-docking` + `cmake/patches/imgui-dock-splitter-limits.patch` (see D-016) | MIT | Editor UI | Editor only |
| [metal-cpp](https://developer.apple.com/metal/cpp/) | `metal-cpp_26.zip`, SHA256 `4df3c078…a3a4` | Apache-2.0 | Metal C++ bindings | Yes (headers) |
| [Slang](https://github.com/shader-slang/slang) | v2026.23 prebuilt, SHA256 per host | Apache-2.0 WITH LLVM-exception | Shader compiler: at build time, and in the installed editor for a project's own shaders (D-354). Its license is in `share/ayana/slang` | With the editor, not in games |
| [stb](https://github.com/nothings/stb) (`stb_image.h`, `stb_image_write.h`) | commit `6b5799b` | MIT or public domain | Image import, PNG screenshots | Yes |
| [MikkTSpace](https://github.com/mmikk/MikkTSpace) | commit `3e895b4` | zlib | Tangents of imported models | Yes |
| [Box2D](https://github.com/erincatto/box2d) | v3.2.0 | MIT | 2D physics | Yes |
| [Jolt Physics](https://github.com/jrouwe/JoltPhysics) | v5.7.0 | MIT | 3D physics | Yes, unless built without 3D physics |
| [bc7enc_rdo](https://github.com/richgel999/bc7enc_rdo) | commit `b943862` | MIT | Compressing textures at import | Yes |
| [meshoptimizer](https://github.com/zeux/meshoptimizer) | v1.3 | MIT | Simpler versions of models for a distance | Yes |
| [Recast Navigation](https://github.com/recastnavigation/recastnavigation) | v1.6.0 | zlib | Navigation meshes and crowds | Yes, unless built without navigation |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | `vulkan-sdk-1.4.363.0` (archive + SHA256) | Apache-2.0 or MIT | Vulkan API headers | Yes (headers) |
| [volk](https://github.com/zeux/volk) | `vulkan-sdk-1.4.363.0` (archive + SHA256) | MIT | Loads Vulkan at runtime | Yes |
| [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | v3.5.0 (archive + SHA256) | MIT | Vulkan GPU memory | Yes |
| [doctest](https://github.com/doctest/doctest) | v2.5.3 | MIT | Unit tests | No |
| [Tracy](https://github.com/wolfpld/tracy) | v0.15.0 (only with `AYANA_ENABLE_TRACY=ON`) | BSD-3-Clause | Profiling | Only if enabled |
| [Inter](https://github.com/rsms/inter) | v4.1 (vendored) | SIL OFL 1.1 | Editor UI font | Editor only |
| [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono) | v2.304 (vendored) | SIL OFL 1.1 | Editor mono font | Editor only |
| [Space Grotesk](https://github.com/floriankarsten/space-grotesk) | 2.0.0 (vendored) | SIL OFL 1.1 | Editor headings | Editor only |
| [Lucide](https://github.com/lucide-icons/lucide) | 1.82.0 (vendored icon font) | ISC (parts MIT) | Editor icons | Editor only |
| [.NET](https://github.com/dotnet/runtime) nethost (`libnethost`, `nethost.h`, `hostfxr.h`, `coreclr_delegates.h`) | from the .NET SDK `11.0.100` in `global.json` (the `Microsoft.NETCore.App.Host.<rid>` pack) | MIT | Hosting .NET for C# scripts (D-056) | Yes, when C# scripting is built |
| .NET runtime (Microsoft.NETCore.App 11) | the installed runtime (not redistributed; NativeAOT builds in M3 step 10) | MIT | Runs C# scripts | No (installed separately) |

Development only, never fetched by the build or shipped (D-028): MoltenVK and the Vulkan loader (Apache-2.0,
from Homebrew) to run the Vulkan backend on macOS, and Mesa lavapipe (MIT) for GPU tests in Linux CI.

The full license texts of the vendored fonts and icons are in `editor/assets/fonts/`. Licenses of fetched
dependencies are included in their source archives (`.cache/cpm/…` after configuring). OFL is accepted for
font assets only. See docs/DECISIONS.md (D-003).

## Luau 0.748

* Source: https://github.com/luau-lang/luau (tag `0.748`), MIT License.
* Use: Lua scripting (`engine/scripting`), VM and compiler; Luau.Analysis in the `ayana-luau-check` tool
  (D-054), which isn't shipped.
* Copyright (c) 2019-2026 Roblox Corporation; Copyright (c) 1994-2019 Lua.org, PUC-Rio.

## miniaudio 0.11.26

* Source: https://github.com/mackron/miniaudio (tag `0.11.26`).
* License: dual-licensed public domain (Unlicense) or **MIT No Attribution**; Ayana uses it under MIT-0.
* Use: audio playback (`engine/audio`).
* Copyright 2025 David Reid.

## cgltf v1.15

* Source: https://github.com/jkuhlmann/cgltf (tag `v1.15`), MIT License.
* Use: glTF 2.0 model import (`engine/assets`).
* Copyright (c) 2018-2021 Johannes Kuhlmann.
