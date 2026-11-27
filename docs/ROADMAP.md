# Roadmap

Each milestone ends with a runnable build, passing tests, and updated docs.

## M0: "it runs" ✅

* CMake + Ninja presets, CPM dependencies, CI (macOS build + test; Linux/Windows engine-core build + test).
* Core: logger with ring buffer, asserts, linear arena, job system with `parallelFor`, timers, Tracy hooks.
* Math library with tests.
* Platform interface with an SDL3 implementation (window, HiDPI, keyboard/mouse/gamepad, timer).
* RHI interface and Metal backend (triple buffering, offscreen targets, swapchain on CAMetalLayer).
* Slang shaders compiled at build time (`ayana_add_shaders()`).
* Forward renderer: PBR-ish cube, sky, infinite grid, ACES tonemap, fly camera.
* Editor: dark/light docking editor matching mockup 01 (Hierarchy, Scene, Inspector, Assets, Console).
* `ayana-player` renders the same scene standalone.

## M1: 2D renderer, Box2D, Lua

* 2D renderer: sprite batching, texture atlases, orthographic camera, pixel-perfect mode, tilemaps
  (mockup 05).
* Asset import: images via **stb_image**, glTF via **cgltf**. The asset database and the Assets panel use real
  files.
* 2D physics with **Box2D v3** (`engine/physics`).
* Lua scripting with **Luau** (`engine/scripting`), plus the Console's "Run Lua" prompt.
* Audio with **miniaudio** (`engine/audio`).
* Vulkan backend (Linux/Steam Deck, Windows), and SPIR-V output from `ayana_add_shaders()`.

## M2: Editor v1: undo, serialization, ECS

* ECS with code-generated reflection (`tools/`). It replaces `engine/scene` and drives serialization, the
  Inspector and scripting bindings.
* Scene/prefab serialization (text format, diff-friendly), project files, Project Hub (mockup 02).
* Undo/redo (command stack), multi-selection, transform gizmos (move/rotate/scale tools in the Scene view).
* Command palette (Cmd/Ctrl K, mockup 03), full menus with shortcuts (mockup 04), Preferences (mockup 08),
  layout presets that persist per user.
* Play mode with the amber frame, banner and LIVE values (mockup 06), and a Game view.
* Dear ImGui renderer on top of the RHI (it replaces the per-backend ImGui glue). Restyle floating windows.

## M3: C# and C++ hot reload

* C# scripting by hosting .NET through **hostfxr** on desktop. **NativeAOT** builds for consoles and iOS.
* C++ gameplay modules as hot-reloadable shared libraries.
* Script debugging hooks ("Attach Debugger").

## M4: 3D

* Clustered forward PBR: many lights, image-based lighting, shadows (cascaded + local), post stack.
* glTF meshes, materials, textures with mips/compression, skinned animation, and animation blending
  (the Animation window).
* 3D physics with **Jolt Physics**: character controller, colliders in the Inspector.
* D3D12 backend; DXIL output from Slang.

## M5: Console ports and packaging

* Private console modules (PS5, Xbox Series, Switch 2) in separate repos through `AYANA_EXTERNAL_MODULES`.
* Build & Platforms dialog (mockup 07), cooking/packaging per target, device deploy ("Build & Run").
* iOS/Android and the Web target (WebGPU backend, WGSL output).

## M6: Polish

* Profiler window (CPU/GPU timelines, frame history, mockup 06), memory tracking.
* Accessibility (keyboard navigation everywhere, focus rings, reduced motion), UI scale and density settings.
* Performance passes (job-system work stealing, bindless resources, GPU-driven rendering).
* Documentation site, sample projects, templates.
