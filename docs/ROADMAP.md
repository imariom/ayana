# Roadmap

Each milestone ends with a runnable build, passing tests, and updated docs.

## M0: "it runs" ✅

* CMake + Ninja presets, CPM dependencies, CI (macOS build + test; Linux/Windows engine-core build + test;
  everything on all three since M2 step 4).
* Core: logger with ring buffer, asserts, linear arena, job system with `parallelFor`, timers, Tracy hooks.
* Math library with tests.
* Platform interface with an SDL3 implementation (window, HiDPI, keyboard/mouse/gamepad, timer).
* RHI interface and Metal backend (triple buffering, offscreen targets, swapchain on CAMetalLayer).
* Slang shaders compiled at build time (`ayana_add_shaders()`).
* Forward renderer: PBR-ish cube, sky, infinite grid, ACES tonemap, fly camera.
* Editor: dark/light docking editor matching mockup 01 (Hierarchy, Scene, Inspector, Assets, Console).
* `ayana-player` renders the same scene standalone.

## M1: 2D renderer, Box2D, Lua ✅

Summary, verification and known limitations: [milestones/M1.md](milestones/M1.md).

* Sample project (`samples/Sandbox`) and an asset database: file scanning, image import via **stb_image**,
  reload on change, Assets panel on real files.
* 2D renderer: sprite batching, texture atlases, orthographic camera, pixel-perfect mode, tilemaps with a Tile
  Palette and paint/erase/fill tools (mockup 05).
* 2D physics with **Box2D v3** (`engine/physics`): rigid bodies, colliders, tilemap colliders.
* Minimal Play / Stop in the editor (scene copied on Play, restored on Stop). ✅
* Editing: picking, Move/Rotate/Scale gizmos, Hierarchy drag and drop, edit commands, snapshot undo (D-020). ✅
* One 40px top bar (macOS integrated title bar; borderless window with inline menus on Windows / Linux),
  layout presets and saved layouts, left / bottom / right panel toggles (D-024). ✅
* Lua scripting with **Luau** (`engine/scripting`), plus the Console's "Run Lua" prompt and script hot reload. ✅
* Audio with **miniaudio** (`engine/audio`): Audio Source component, Lua `audio.play`, editor previews. ✅
* glTF static mesh import via **cgltf** (`.gltf` / `.glb`, node transforms baked, material factors). ✅
* Scene files (`.scene`), New / Open / Save, the project's start scene (D-025). ✅
* Every control works or says when it arrives (D-026). ✅
* A small 2D platformer sample built from all of the above, with a Game view and a 2D game camera (D-027). ✅

## M2: Editor v1: undo, serialization, ECS, Vulkan (in progress, D-028)

* ✅ **Vulkan backend** (Linux/Steam Deck, Windows) and SPIR-V output from `ayana_add_shaders()`; the editor and
  player build and run on Linux in CI (lavapipe + Xvfb) and build on Windows. (Moved from M1, D-017; D-029, D-030.)
* ✅ ECS (`engine/ecs`, D-031) with code-generated reflection (`tools/reflect` + `engine/reflect`, D-032); the scene
  runs on it (D-033), scene files are written through it (D-034), and the Inspector and Lua bindings are
  generated from it, with script properties (D-035).
* ✅ Scene serialization v2 (reflection-driven text, entity and asset Guids, `.meta` sidecars, v1 still loads;
  D-034). ✅ Prefabs (D-037). ✅ Project files (engine version, targets) and the Project Hub (mockup 02, D-038).
* ✅ Undo/redo as a stack of named scene deltas (replacing M1's scene snapshots), multi-selection, Undo History
  panel, keeping Play mode changes (D-036).
* ✅ Command palette (Cmd/Ctrl K, mockup 03, D-039), full menus with shortcuts (mockup 04), ✅ Preferences
  (mockup 08, D-040) with a Dark Gray theme, accent presets, interface scale and density.
* Full Play mode UI: amber frame, banner, LIVE values (mockup 06), and a Game view. (M1 has a minimal
  Play/Stop.)
* ✅ Collision layers (D-041), Focus Mode / Fullscreen Panel, Play From Camera, Rect tool, LIVE value outlines,
  model thumbnails, restyled dialogs (D-042).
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
* **Game UI** (proposed here, early in M4): canvas, text, images, buttons, layout; replaces the sprite-based HUD
  of the M1 sample.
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
