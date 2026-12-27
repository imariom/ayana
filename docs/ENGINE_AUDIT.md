# Engine audit: 2D completeness and 3D readiness

> **From 2026-12-15, before Milestones 0 to 5.** Most of what it calls missing exists now: see [FEATURES.md](../FEATURES.md).

Audited 2026-12-15 at commit `da0c6b4` (branch `m3b1/done`), on macOS (Apple M5), debug build. Statuses are judged from
code, tests and runs, not from the docs. The work that follows from this audit is in [TODO.md](../TODO.md).

Status values: **DONE** works end to end and is used; **PARTIAL** some of it works; **STUB** declarations only;
**MISSING** no implementation found; **UNKNOWN** could not be verified.

## 1. Executive summary

Ayana is a solid 2D engine with an unusually complete foundation, and an early 3D renderer that is a demo rather than
a base to build games on.

**Of 91 features: 19 DONE, 28 PARTIAL, 2 STUB, 41 MISSING, 1 UNKNOWN.**

* **Strong:** gameplay scripting in three languages from one manifest, the undo/redo and play-in-editor model, game
  UI, input, save data, text file formats, 2D physics, and an AI assistant that only acts through undoable proposals.
* **Biggest 2D gaps:** there is no kinematic character controller. Sprites can only use uniform grid sheets, so there
  are no atlases, pivots or slicer. There is no Y-sorting, parallax, autotiling or animation timeline. None of these
  blocks 3D.
* **Biggest shared gaps:** a finished game can't be packaged or shipped. Assets have no import settings or cooked
  output. All loading is synchronous, and the job system exists but nothing uses it.
* **3D today:** one directional light, untextured materials, static meshes, a fixed sky, and no shadows,
  anti-aliasing, animation or 3D physics.

**3D readiness: the design supports it, but five things must change first.** The RHI, reflection-based
serialization, quaternion transforms and dual-mode editor viewport are good starting points. Two of the blockers are
existing bugs, reproduced during this audit:

1. A 3D scene with about 1,000 meshes **crashes** (a uniform buffer overflow).
2. Script rotation and 2D physics **erase an object's X and Y rotation**.

The other three are missing RHI features (cube, array and mipmapped textures, comparison samplers), no material system,
and a renderer, vertex format and physics hook built around single fixed cases.

**Checks run:** the build is clean. 117 of 118 tests passed. `platformer_cs` failed because of an uncommitted edit to
`samples/Sandbox/Assets/Scenes/Main.scene`, not because of the engine (section 7).

## 2. Architecture overview

| Topic | Finding |
|---|---|
| Languages | C++20 (engine, editor), Slang (shaders), Luau, C# (.NET 11) and C++ for gameplay, Python (build and test tools) |
| Graphics | Own RHI with Metal and Vulkan 1.3 backends. D3D12 and WebGPU are README files only (`engine/rhi/d3d12/README.md:1`, `engine/rhi/webgpu/README.md:1`) |
| Platforms | macOS (primary), Linux, Windows; CI builds all three (`.github/workflows/ci.yml:31`, `.github/workflows/ci.yml:63`). No mobile, web or console |
| Libraries | SDL3, Box2D, Luau, miniaudio, cgltf, stb, Dear ImGui, nlohmann_json (editor), VMA, volk, metal-cpp, doctest, Tracy (optional); pinned in `cmake/Dependencies.cmake` |
| Object model | A sparse-set ECS behind a `Scene` API with a parent/child hierarchy (`engine/scene/include/ayana/scene/Scene.h:35`). Every entity has `EntityInfo`, `Hierarchy` and `Transform` |
| Reflection | Generated from annotated headers (`tools/reflect/ayana_reflect.py`). One manifest drives serialization, the Inspector and the Lua, C# and C++ bindings |

**Modules** are static libraries, in dependency order: core, math, assets, audio, physics, platform, rhi, render,
scene, scripting, then the editor or the player.

**Main loop** (player, `runtime/main.cpp:286`): variable frame time; script update; fixed 1/60 s physics steps with
`fixedUpdate`; events; late update; animators; build a `RenderWorld` from the scene; game UI; then *either* `render2D`
*or* `render`.

**Editor and runtime** share the engine libraries and the same `Renderer`, so Play runs the same systems as the
player. The player never links editor code. Both choose 2D or 3D for the whole frame, from the scene's camera
(`runtime/main.cpp:227`).

## 3. Summary of statuses

| Section | Tier | DONE | PARTIAL | STUB | MISSING | UNKNOWN | Total |
|---|---|---:|---:|---:|---:|---:|---:|
| A. Shared foundation | MUST | 13 | 4 | 0 | 1 | 0 | 18 |
| A. Shared foundation | WOW | 1 | 1 | 0 | 4 | 1 | 7 |
| A. Shared foundation | GOOD | 0 | 2 | 1 | 4 | 0 | 7 |
| B. 2D | MUST | 3 | 10 | 0 | 1 | 0 | 14 |
| B. 2D | WOW | 0 | 2 | 0 | 8 | 0 | 10 |
| B. 2D | GOOD | 2 | 0 | 0 | 7 | 0 | 9 |
| C. 3D | MUST | 0 | 9 | 1 | 4 | 0 | 14 |
| C. 3D | WOW | 0 | 0 | 0 | 7 | 0 | 7 |
| C. 3D | GOOD | 0 | 0 | 0 | 5 | 0 | 5 |
| **All** | MUST | 16 | 23 | 1 | 6 | 0 | 46 |
| **All** | WOW | 1 | 3 | 0 | 19 | 1 | 24 |
| **All** | GOOD | 2 | 2 | 1 | 16 | 0 | 21 |
| **All** | **All** | **19** | **28** | **2** | **41** | **1** | **91** |

## 4. Detailed findings

"What is missing" also lists limits of DONE features. MISSING was only given after searching for synonyms and for
libraries that could provide the feature.

### A. Shared foundation

| Feature | Tier | Status | Evidence | What is missing |
|---|---|---|---|---|
| Platform layer: window, files, threads, timing | MUST | DONE | `engine/platform/include/ayana/platform/Platform.h:43`, `engine/platform/sdl3/SdlPlatform.cpp:259` | Limit: files and threads use the C++ standard library directly; there is no virtual file system or pack file, which packaging will need |
| Input: keyboard, mouse, gamepad, action mapping, rebinding | MUST | DONE | `engine/platform/src/InputActions.cpp:81`, `engine/platform/sdl3/SdlPlatform.cpp:359`, rebinding `engine/scripting/src/Api.cpp:1209`, settings UI `editor/app/ProjectSettings.cpp:206`; tests in `tests/gameplay/` | |
| Fixed timestep with render interpolation | MUST | DONE | `engine/physics/src/World2D.cpp:234`, `engine/scene/src/PhysicsSystem2D.cpp:469`, `engine/scene/src/PhysicsSystem2D.cpp:518` | Limit: lives inside 2D physics, so 3D needs its own or a shared version |
| Job system, memory management, async loading | MUST | PARTIAL | `engine/core/include/ayana/core/JobSystem.h:32`, `engine/core/include/ayana/core/Memory.h:18`; tests only: `tests/test_jobs.cpp` | Nothing outside tests uses the job system or arena. No async loading: files load on first use, on the main thread (`engine/render/src/TextureCache.cpp:32`, `engine/render/src/ModelCache.cpp:32`). No memory tracking |
| Reflection and serialization, versioned formats | MUST | DONE | `engine/scene/include/ayana/scene/SceneFile.h:52`, `engine/scene/src/SceneFile.cpp:911`, `engine/reflect/include/ayana/reflect/Registry.h` | |
| Scene/object model, hierarchy, prefabs with overrides | MUST | DONE | `engine/scene/src/Scene.cpp:204`, `engine/scene/src/Prefab.cpp:123`, overrides `engine/scene/src/Prefab.cpp:162` | Limit: no nested prefabs or variants (`docs/milestones/M2.md:109`); moving a part to another parent inside an instance isn't an override |
| Gameplay scripting | MUST | DONE | `engine/scripting/src/ScriptSystem.cpp:2460`, `engine/scripting/include/ayana/scripting/Api.h:143`, `engine/scripting/dotnet/include/ayana/dotnet/CSharpScripts.h:25`, `engine/scripting/src/NativeModule.cpp` | Limit: the API is 2D in places (section 5) |
| Asset pipeline: import, stable IDs, caching, reimport | MUST | PARTIAL | GUIDs and change detection `engine/assets/src/AssetDatabase.cpp:154`, reimport `editor/app/EditorApp.cpp:620` | No import settings (`.meta` holds only the ID). No processed or cooked asset cache: the player decodes source PNG and glTF files at load |
| Audio: mixing, streaming, positional sound | MUST | PARTIAL | Groups and streaming `engine/audio/src/AudioEngine.cpp:124`, `engine/audio/src/AudioEngine.cpp:178`; component `engine/scene/include/ayana/scene/Components.h:454` | No positional sound (spatialization is switched off, `engine/audio/src/AudioEngine.cpp:123`). Pan can't be set by a component or script. No effects or custom buses |
| Game UI: layout, text, scaling, localization, gamepad navigation | MUST | DONE | Scaling `engine/scene/src/Ui.cpp:777`, navigation `engine/scene/include/ayana/scene/Ui.h:371`, localization `engine/scene/src/Localization.cpp:43`; `tests/test_ui.cpp` | Limit: no right-to-left or complex scripts, emoji, or rotated elements |
| Save/load system | MUST | DONE | `engine/scripting/src/SaveData.cpp:74`; `tests/gameplay/save` and the MeadowDash sample | |
| Editor: viewport, hierarchy, inspector, gizmos, asset browser | MUST | DONE | `editor/panels/HierarchyPanel.cpp:505`, `editor/panels/InspectorPanel.cpp:65`, `editor/panels/SceneViewTools.cpp:350`, `editor/panels/AssetsPanel.cpp:437` | |
| Undo/redo covering all editor operations | MUST | DONE | `editor/app/EditorCommands.cpp:961`, files `editor/app/EditorCommands.cpp:1097`, animator `editor/panels/AnimatorPanel.cpp:107`, settings `editor/app/ProjectSettings.cpp:374`; `tests/editor/test_editor_commands.cpp` | Off while playing, by design. The operations above were checked; not every menu command was tried by hand |
| Play-in-editor with state restored on stop | MUST | DONE | `editor/app/EditorApp.cpp:1260`, `editor/app/EditorApp.cpp:1385` | |
| CPU, GPU, and memory profiling; debug drawing; logging; crash reports | MUST | PARTIAL | Tracy hooks `engine/core/include/ayana/core/Profile.h:10`, stats overlay `editor/panels/SceneViewPanel.cpp:455`, debug drawing `engine/scene/include/ayana/scene/DebugDraw.h:22`, log console `editor/panels/ConsolePanel.cpp:110`, unsaved-work recovery `editor/app/Recovery.cpp:149` | No GPU timings, memory tracking, profiler window or crash reports. Tracy is off by default and covers few functions. Debug drawing only works with a 2D camera |
| One-click builds per target platform | MUST | MISSING | | No packaging, cooking or Build menu; only a source-exporting script for samples. Binaries contain source-tree paths (`editor/CMakeLists.txt:158`), so even the editor can't be moved to another machine yet |
| Version-control-friendly text formats | MUST | DONE | `engine/scene/src/SceneFile.cpp:892`, `engine/scene/include/ayana/scene/Animation2D.h:20`, `engine/assets/src/Project.cpp:93` | |
| Automated tests, documentation, sample projects | MUST | DONE | 118 tests, `.github/workflows/ci.yml:31`, `docs/tutorials/first-2d-game.md`, `samples/` | Limit: no pixel test covers the 3D renderer; macOS and Windows CI skip GPU tests; performance budgets aren't in CI |
| State-preserving hot reload of code, shaders, and assets | WOW | PARTIAL | Lua `engine/scripting/src/ScriptSystem.cpp:2577`, C# `editor/app/CSharpScripts.cpp:90`, C++ `editor/app/CppModules.cpp:86`, assets `editor/app/EditorApp.cpp:620` | No shader reload: shaders are compiled into the binary (`cmake/Shaders.cmake:1`). C# static values are lost |
| Time-travel debugging | WOW | MISSING | | Nothing records history. Good base: copyable scenes and repeatable headless runs (`runtime/Headless.cpp:192`) |
| Visual scripting | WOW | MISSING | | Planned as Flow (M3-B3), not started |
| Live on-device preview | WOW | MISSING | | |
| Live collaborative editing | WOW | MISSING | | |
| Project-aware AI assistant acting through undoable commands | WOW | DONE | `editor/assist/AssistSession.cpp:203`, `editor/app/AssistApply.cpp:60`, `editor/assist/McpServer.cpp`; tests `editor_check_assist`, `editor_check_mcp` | Not tested here with a real provider key |
| Fast startup and small download | WOW | UNKNOWN | | There is no release build or installer to measure. One data point: the debug player starts the Sandbox, draws one frame and exits in 0.3 s. Debug binaries are 31 MB (player) and 48 MB (editor). A packaged release build would settle it |
| Multiplayer: replication, prediction, rollback | GOOD | MISSING | | |
| Cinematic timeline | GOOD | MISSING | | |
| Plugin API, package manager, mod support | GOOD | PARTIAL | External engine modules `CMakeLists.txt:74`, C++ gameplay modules `engine/scripting/src/NativeModule.cpp` | No editor plugin API, package manager or mod support |
| Behavior trees and AI perception | GOOD | MISSING | | |
| Gameplay frameworks: abilities, inventory, quests, dialogue | GOOD | MISSING | | Sample scripts only, nothing reusable |
| Build automation, analytics, accessibility tools | GOOD | PARTIAL | CI `.github/workflows/ci.yml:31`, editor Reduce motion `editor/app/Preferences.cpp:577` | No game build automation, analytics, or accessibility features for games |
| Web export, console readiness | GOOD | STUB | Backend names `engine/rhi/include/ayana/rhi/Types.h:24`, module hook `CMakeLists.txt:57` | No WebGPU or console backend here (console code belongs in private repositories, D-001) |

### B. 2D

| Feature | Tier | Status | Evidence | What is missing |
|---|---|---|---|---|
| Sprite renderer with batching and texture atlases | MUST | PARTIAL | `engine/render/src/Sprite.cpp:8`, `engine/render/src/Renderer.cpp:561` | Only uniform grid sheets (`engine/scene/include/ayana/scene/Components.h:193`): no atlas packing or free-form frame rectangles. Off-screen sprites aren't culled |
| Draw ordering: layers, order in layer, Y-sorting | MUST | PARTIAL | One integer, `engine/scene/include/ayana/scene/Components.h:211` | No named sorting layers and no Y-sort; Emberwood does it in script (`samples/emberwood/Assets/Scripts/World.cs:56`) |
| Dedicated 2D transforms | MUST | PARTIAL | Shared 3D `Transform` `engine/scene/include/ayana/scene/Components.h:54` with a 2D helper `engine/scene/src/Scene.cpp:353` | No 2D transform type; 2D objects use a 3D one. Works well for 2D in practice |
| 2D camera: follow, dead zones, bounds, zoom, shake | MUST | PARTIAL | Zoom and shake `engine/scripting/src/Api.cpp:993`, `engine/scene/src/Scene.cpp:642` | Follow and bounds exist only as sample scripts (`samples/Sandbox/Assets/Scripts/camera.lua`). No dead zones |
| Pixel-perfect mode: nearest filtering, integer scaling, snapping | MUST | DONE | `engine/render/src/Camera2D.cpp:18`; `tests/test_render2d.cpp:50` | Limit: no fixed virtual resolution; sprites can't choose linear filtering |
| Tilemaps: chunked rendering, merged collision, multiple layers | MUST | PARTIAL | Merged collision `engine/scene/src/Tilemap.cpp:75`, layers `engine/scene/include/ayana/scene/Tilemap.h:69`, view culling `engine/scene/src/Scene.cpp:516` | No chunked GPU buffers: visible tiles are rebuilt as sprites every frame. One tileset per tilemap |
| Sprite animation: clips, events, state machine | MUST | DONE | `engine/scene/src/Animation2D.cpp:439`, `engine/scene/include/ayana/scene/Animation2D.h:27`; `tests/gameplay/animation` | |
| 2D physics: rigid bodies, triggers, raycasts, one-way platforms | MUST | DONE | `engine/physics/src/World2D.cpp:61`, `engine/scene/src/PhysicsSystem2D.cpp:469`; `tests/test_physics_scene.cpp` | Limit: no polygon colliders (`engine/scene/include/ayana/scene/Components.h:355`) |
| Kinematic character controller | MUST | MISSING | | Samples set velocities on dynamic bodies (`samples/Sandbox/Assets/Scripts/player.lua`). No slope handling. Riders are carried by moving platforms, and tile collision is merged boxes rather than seam-free chains |
| 2D particles, parallax, crisp text | MUST | PARTIAL | Particles `engine/scene/src/Particles.cpp:207`, text `engine/render/src/FontCache.cpp:29` | No parallax |
| 2D viewport with pixel grid, snapping, rulers | MUST | PARTIAL | Grid `engine/render/src/Renderer.cpp:291`, snapping `editor/panels/SceneViewPanel.cpp:419` | No pixel grid or rulers |
| Sprite slicer with pivot and collision shape editing | MUST | PARTIAL | Collider editing in the Scene view `editor/panels/SceneViewColliders.cpp:56` | No slicer, sprite pivots, or per-sprite collision shapes |
| Tile painter: brush, fill, autotiling | MUST | PARTIAL | `editor/panels/SceneViewPanel.cpp:175`, fill `editor/panels/SceneViewPanel.cpp:223` | No autotiling or multi-tile brushes |
| Animation timeline with onion skinning | MUST | PARTIAL | Preview and frame list `editor/panels/AnimatorPanel.cpp:331` | No timeline or onion skinning |
| 2D lighting: normal maps, soft shadows, glow | WOW | PARTIAL | Soft shadows `engine/scene/src/Shadows2D.cpp:112`, `shaders/light2d.slang:61`, bloom `engine/render/src/Renderer.cpp:904` | No normal maps |
| 2D global illumination | WOW | MISSING | | |
| HD-2D: lit pixel sprites in 3D with depth of field | WOW | MISSING | | Sprites draw in 3D scenes but unlit and always facing +Z (`engine/render/src/Renderer.cpp:504`) |
| Destructible or simulated pixel worlds | WOW | MISSING | | |
| Sprite mesh deformation | WOW | MISSING | | |
| Live Aseprite import into the running game | WOW | MISSING | | PNG changes already reload live, which is most of the plumbing |
| Rule-based level painting | WOW | MISSING | | |
| Game-feel toolkit: hit-stop, shake, squash and stretch, tweens | WOW | PARTIAL | Shake `engine/scripting/src/Api.cpp:993`, time scale `engine/scripting/src/Api.cpp:1334`, tweens `engine/scripting/src/Api.cpp:1501`, fades `engine/scripting/src/Api.cpp:1021` | No ready-made hit-stop or squash and stretch |
| Gameplay rewind with ghost trails | WOW | MISSING | | |
| Instant web export with a shareable link | WOW | MISSING | | |
| Skeletal 2D animation with IK; Spine import | GOOD | MISSING | | The Spine runtime has its own license, so it would need approval |
| Spline-based terrain | GOOD | MISSING | | |
| Isometric and hexagonal grids | GOOD | MISSING | | |
| LDtk and Tiled import | GOOD | MISSING | | |
| 2D navigation and pathfinding | GOOD | DONE | Grid A* `engine/scene/src/Pathfinding.cpp:21`, script API `engine/scripting/src/Api.cpp:433`, `engine/scripting/src/Api.cpp:446`; `tests/gameplay/path` | Limit: grid only, no avoidance |
| Vector graphics and SDF shapes | GOOD | MISSING | | |
| Sprite shader presets | GOOD | MISSING | | Sprites have no custom materials |
| Procedural level generation | GOOD | MISSING | | Scripts can edit tiles, but there are no generators |
| Starter templates | GOOD | DONE | `editor/app/ProjectHub.cpp:128`; test `editor_check_hub` | 2D only |

### C. 3D

| Feature | Tier | Status | Evidence | What is missing |
|---|---|---|---|---|
| 3D transforms with quaternions, and hierarchy | MUST | PARTIAL | `engine/scene/include/ayana/scene/Components.h:54`, `engine/math/include/ayana/math/Quat.h`, `engine/scene/src/Scene.cpp:347` | Scripts can only read and set Z rotation (`engine/scripting/src/Api.cpp:182`), and doing so erases X and Y. World matrices are recomputed on every call |
| Perspective and orthographic cameras, depth buffer | MUST | PARTIAL | Perspective and reverse-Z depth `engine/render/src/Camera.cpp:19`, `engine/render/src/Renderer.cpp:145` | No 3D orthographic camera (`engine/scene/include/ayana/scene/Components.h:93`). Camera roll is lost (`engine/scene/src/Scene.cpp:659`). Depth can't be read by later passes |
| Mesh rendering, instancing, culling, LOD | MUST | PARTIAL | `engine/render/src/Renderer.cpp:437` | One draw call per mesh; no instancing, frustum or occlusion culling, or LOD. Crashes at about 1,000 meshes |
| PBR materials with HDR and tone mapping | MUST | PARTIAL | `shaders/mesh_pbr.slang`, `shaders/tonemap.slang:24`, `engine/render/include/ayana/render/RenderWorld.h:20` | Base color, metallic and roughness factors only: no textures, normal maps, emissive or material assets |
| Directional, point, and spot lights with shadows | MUST | PARTIAL | One directional light `engine/scene/src/Scene.cpp:591` | No point or spot lights, and no 3D shadows |
| Environment lighting and skybox | MUST | PARTIAL | Fixed gradient sky `shaders/sky.slang:27` | Colors are hard-coded. No skybox texture or image-based lighting |
| Transparency, post-processing, anti-aliasing | MUST | PARTIAL | Tone mapping in `engine/render/src/Renderer.cpp:525` | Meshes are always opaque. Bloom is 2D only. No anti-aliasing: Vulkan ignores the sample count (`engine/rhi/vulkan/VulkanDevice.cpp:958`) |
| glTF import with materials, skeletons, and animations | MUST | PARTIAL | Static meshes and factors `engine/assets/src/Model.cpp:73`; `tests/test_model.cpp` | Textures are found but not drawn (`engine/render/src/ModelCache.cpp:51`). Nodes are flattened; no tangents, skeletons or animations. No FBX |
| Texture compression and mipmaps | MUST | STUB | A `mipLevels` field `engine/rhi/include/ayana/rhi/Types.h:118` | Only level 0 is uploaded (`engine/rhi/metal/MetalDevice.cpp:364`, `engine/rhi/vulkan/VulkanDevice.cpp:773`). No compressed formats (`engine/rhi/include/ayana/rhi/Types.h:53`) |
| Skeletal animation | MUST | MISSING | | The state machine in `Animation2D` drives sprite frames only |
| 3D physics | MUST | MISSING | | Planned with Jolt; only a comment exists |
| Navmesh generation and pathfinding | MUST | MISSING | | |
| 3D spatial audio | MUST | MISSING | | miniaudio supports it, but it is switched off |
| 3D editor viewport: fly/orbit camera, gizmos, picking, snapping | MUST | PARTIAL | Fly camera `engine/render/src/Camera.cpp:27`, gizmos `editor/panels/SceneViewTools.cpp:350`, picking `editor/panels/SceneViewTools.cpp:213` | No orbit, local/world switch, plane handles or surface snapping. Picks models by bounding box. Frame Selected ignores object size (`editor/app/EditorMenus.cpp:304`) |
| Real-time global illumination | WOW | MISSING | | |
| Virtualized geometry | WOW | MISSING | | |
| Large-world streaming | WOW | MISSING | | |
| Large-scale GPU particles and VFX | WOW | MISSING | | Needs compute support in the RHI |
| Motion matching | WOW | MISSING | | |
| Destruction, cloth, fluids, hair | WOW | MISSING | | |
| Procedural content tools | WOW | MISSING | | |
| Node-based material editor | GOOD | MISSING | | |
| Terrain, foliage, water, sky, weather | GOOD | MISSING | | 2D water exists and isn't counted |
| Upscaling and ray tracing | GOOD | MISSING | | |
| Crowds | GOOD | MISSING | | |
| VR/AR | GOOD | MISSING | | |

## 5. 3D readiness

### What already supports 3D

* Transforms store a 3D position, quaternion and scale, and scenes serialize through reflection. New 3D components will
  save, load, undo and appear in the Inspector without extra work.
* The RHI hides Metal and Vulkan behind one interface, with explicit passes and reverse-Z depth.
* The renderer draws a `RenderWorld` and doesn't depend on the scene.
* Gizmos, picking and snapping already have 2D and 3D modes.

### Must change before 3D work starts

| # | Blocker | Evidence | Impact | Recommended change |
|---|---|---|---|---|
| 1 | Fixed per-frame uniform buffer | 256 KB at `engine/render/include/ayana/render/Renderer.h:88`, checked at `engine/render/src/Renderer.cpp:387`. Reproduced: 900 cubes ran; 1,100 aborted with "uniform ring overflow" | Ordinary 3D scenes crash | Put object data in a growable storage buffer, as sprites do (`engine/render/src/Renderer.cpp:611`) |
| 2 | Rotation is 2D in scripts and physics write-back | `engine/scripting/src/Api.cpp:182`, `engine/scene/src/Scene.cpp:353`. Reproduced: a tilted object lost its X and Y rotation after `self.rotation = 30`, and after getting a 2D rigid body | 3D objects can't be rotated correctly by gameplay code | Add a 3D rotation API to the manifest (Lua, C#, C++); make Z-only changes keep the other axes |
| 3 | Missing RHI features | Single-layer textures `engine/rhi/vulkan/VulkanDevice.cpp:748`; first mip only `engine/rhi/metal/MetalDevice.cpp:364`; no comparison samplers or depth bias | Shadows, skyboxes, image-based lighting and good texture filtering can't be written | Add mip, array and cube textures, per-layer render targets, comparison samplers and depth bias to both backends |
| 4 | No material or shader system | Pipelines and bindings are hard-coded, `engine/render/src/Renderer.cpp:89`; `Material` is three factors, `engine/render/include/ayana/render/RenderWorld.h:20` | Each new look means editing the renderer | Add material assets, texture bindings and a pipeline cache keyed by material features |
| 5 | Renderer, vertex format and physics hook are built for single fixed cases | Separate 2D and 3D frame paths (`engine/render/src/Renderer.cpp:437`, `engine/render/src/Renderer.cpp:957`); one vertex layout `engine/render/include/ayana/render/Mesh.h:12`; `PhysicsSystem2D` is a named parameter of the script system, `engine/scripting/include/ayana/scripting/ScriptSystem.h:107` | Shadows, post effects, normal maps, skinning and Jolt would each force a rewrite | Split the renderer into passes that share one post chain; add tangent and skin streams; step physics through a small interface |

A 3D pixel test should come before the renderer changes, because nothing currently detects a 3D rendering regression.

### Can wait

| Finding | Evidence | Why it can wait |
|---|---|---|
| Synchronous loading | `engine/render/src/ModelCache.cpp:32` | Causes hitches, not wrong results. Needed before larger 3D levels |
| No import settings or cooked assets | `engine/assets/src/AssetDatabase.cpp:154` | Sensible defaults carry a first 3D scene; compression and packaging need it |
| No compute pipelines | `engine/rhi/include/ayana/rhi/Device.h:63` | Forward lighting and shadows work without it. GPU particles and GPU culling don't |
| A frame is either 2D or 3D | `runtime/main.cpp:390` | Only mixed scenes (HD-2D) need both |
| World matrices aren't cached | `engine/scene/src/Scene.cpp:347` | A speed problem for large scenes only |
| No 2D-only builds | Mesh rendering and cgltf sit inside the shared `render` and `assets` libraries; build options are at `CMakeLists.txt:51` | The extra size is small today. Keep Jolt and navmesh code in optional modules from day one, so it stays that way |
| Full render graph, D3D12, occlusion culling | | Explicit passes and Vulkan on Windows are enough for now |

**Can 2D-only games leave out 3D?** Not today. The static-library layout makes it achievable, as long as new 3D systems
start as separate optional modules.

## 6. Top risks and technical debt

1. **No way to ship a game.** Packaging is scheduled for M5, after 3D. The longer it waits, the more code will depend
   on source-tree paths and loose source assets.
2. **3D rendering has no automated visual test**, and only Linux CI runs GPU tests.
3. **The renderer is one 1,115-line class file** with separate 2D and 3D paths. Adding 3D features to it as it stands
   would be costly to undo.
4. **The job system is unused.** Its first real use will touch the asset database and prefab library, which aren't
   thread-safe.
5. **2D and 3D would compete for time.** Eleven 2D must-haves are partial or missing, so decide deliberately which to
   defer.
6. **A crash in a C++ gameplay module takes the editor down.** Recovery limits the loss to recent work.
7. **Documentation is out of date:** `README.md:135` calls Assist a mock, and `docs/ARCHITECTURE.md:219` says SPIR-V
   output is still to come.
8. **The player draws the editor grid in 3D games.** It is only turned off for 2D (`runtime/main.cpp:398`).
9. **`QueueType` does nothing:** both backends ignore it (`engine/rhi/metal/MetalDevice.cpp:612`,
   `engine/rhi/vulkan/VulkanDevice.cpp:1077`).
10. **Some 2D gaps found while making Emberwood are still open**, such as reading data files from scripts and a virtual
    resolution (`docs/emberwood-gaps.md`).

## 7. Verification, and what could not be verified

### What was run

| Check | Result |
|---|---|
| Debug build | Passed with no warnings. It was already up to date, so this wasn't a rebuild from scratch |
| Full test suite | 117 of 118 passed, including Metal and Vulkan GPU tests |
| `platformer_cs` | **Failed**, twice. The uncommitted change to `samples/Sandbox/Assets/Scenes/Main.scene` moves two coins, so the Lua run scores 0 instead of 7. With the committed scene the Lua and C# comparison passes (the NativeAOT variant wasn't rerun). The test takes scripts from git but the scene from the working folder |
| 3D sample scene in the player | Ran and looked right, apart from the editor grid being visible |
| 3D stress test | **Crashed** at 1,100 cubes (blocker 1) |
| Rotation test | **X and Y rotation lost** (blocker 2) |

### Not verified

| Item | What would settle it |
|---|---|
| Startup time and download size | A packaged release build |
| Windows and Linux behavior, and real GPUs on them | Running the tests and editor on those machines |
| Performance budgets and sanitizers | A release build with `AYANA_PERF_TESTS`, and the sanitizer preset |
| AI providers with real keys | A short manual session per provider |
| Every editor operation being undoable | A hands-on pass through each menu and panel |
| Gamepad hardware and audible sound | A manual test; automated tests simulate input |
