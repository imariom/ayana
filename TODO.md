# TODO

**Looking for what the engine has, or what is still to build? See [FEATURES.md](FEATURES.md).** This file keeps the tasks of each
milestone: how each was planned, and how it was known to be done.

Work that follows from the [engine audit](docs/ENGINE_AUDIT.md) (2026-12-15), ordered by dependency. A ticked task is
done. Order agreed with the owner: 0.11 to 0.18 first, then Milestone 1, then the rest of Milestone 0.

Sizes: `S` up to 2 days, `M` up to a week, `L` 2 to 3 weeks, `XL` longer, for one experienced developer. They are rough
estimates. New libraries must be permissively licensed and pinned in `cmake/Dependencies.cmake`.

**What can be deferred:** none of the 2D must-haves in Milestone 1 block 3D. Tasks 0.1 to 0.10 are the ones 3D needs;
0.11 to 0.18 are foundation work that can run alongside or after it.

## Where everything is

| Section | What's in it | Status |
|---|---|---|
| [Milestone 0](#milestone-0-foundation-fixes-and-blockers-before-3d) | Foundation fixes and blockers before 3D | Done |
| [Milestone 1](#milestone-1-remaining-2d-must-haves) | 2D must-haves | Done |
| [Milestone 2](#milestone-2-minimum-viable-3d) | Minimum viable 3D | Done |
| [Milestone 3](#milestone-3-remaining-3d-must-haves) | 3D must-haves | Done |
| [Milestone 4](#milestone-4-wow-features) | WOW features | Done, but for 4.8 (web export), left out by the owner; 4.5 (Flow) came with Milestone 8 |
| [Milestone 5](#milestone-5-the-look) | The look: styles, finish, light, surfaces and staging | Done |
| [Milestone 6](#milestone-6-tools-and-reach) | Tools and reach: making levels and materials, more platforms and players | Done 2026-12-28 |
| [Milestone 7](#milestone-7-together-and-extended) | Together and extended: multiplayer, packages and mods, enemies that think, gameplay parts | Done 2026-12-30 |
| [Milestone 8](#milestone-8-writing-games-in-ayana) | Writing games in Ayana: a code editor for Lua, C# and C++, and visual scripting | Done 2026-12-31 |
| [Milestone 9](#milestone-9-what-is-seen) | What is seen: the visual gaps of FEATURES.md, in UI, water, weather, light, characters and terrain | Done 2027-01-01 |
| [Backlog](#backlog-good-to-have-features) | Good to have, not planned in detail | In [FEATURES.md](FEATURES.md#part-2-still-to-build) |

**One feature, one task, one place.** When a feature of FEATURES.md is started, its tasks go in a milestone here. Each task says:

* **Why:** what it gives a game, and which kinds of game.
* **Current state:** what exists today, with where in the code.
* **Done when:** what can be checked.
* **Depends on** and **Approach.**
* **Docs:** once done, its decision (`D-nnn`), its sample, and its manual page and tutorial.

## Milestone 0: foundation fixes and blockers before 3D

### Needed before 3D

- [x] **0.1 Make `platformer_cs` independent of local scene edits** `[MUST]` `[S]`
  - Why: the baseline is red, and the project rules say not to start a step on a red baseline
  - Current state: `tests/playtest/test_platformer_cs.py` takes Lua scripts from git but `samples/Sandbox/Assets/Scenes/Main.scene` from the working folder, where two coins have been moved
  - Done when: the full `ctest --preset macos-debug` passes with the scene edit still in place
  - Depends on: none
  - Approach: copy the committed scene in `copy_project`, as it already does for scripts. Committing or reverting the scene edit is the owner's choice

- [x] **0.2 Add a 3D rendering test** `[MUST]` `[S]`
  - Why: nothing detects a regression in 3D rendering, and the next tasks change that code heavily
  - Current state: `tests/gpu/` covers only 2D and water; `Renderer::render` has no pixel test
  - Done when: a small lit scene is checked on Metal and Vulkan, and breaking the mesh shader makes the test fail
  - Depends on: 0.1
  - Approach: add `tests/gpu/test_render3d_gpu.cpp`, following `tests/gpu/test_render2d_gpu.cpp`

- [x] **0.3 Remove the limit of about 1,000 meshes** `[MUST]` `[S]`
  - Why: ordinary 3D scenes crash
  - Current state: object data goes in a fixed 256 KB buffer (`engine/render/include/ayana/render/Renderer.h:88`), and overflow aborts (`engine/render/src/Renderer.cpp:387`)
  - Done when: a test draws 10,000 meshes on both backends without an error
  - Depends on: 0.2
  - Approach: a growable storage buffer indexed per object, like the sprite buffer at `engine/render/src/Renderer.cpp:611`. This also prepares for instancing

- [x] **0.4 Support full 3D rotation in scripts and physics write-back** `[MUST]` `[M]`
  - Why: gameplay code can't rotate 3D objects, and Z-only changes erase their X and Y rotation
  - Current state: `entity_set_rotation` takes one angle (`engine/scripting/src/Api.cpp:182`); 2D physics writes through `Scene::setWorldPose2D` (`engine/scene/src/Scene.cpp:353`)
  - Done when: Lua, C# and C++ can read and set a 3D rotation, look at a point, and read forward, right and up; changing only Z keeps X and Y; 2D scripts behave as before; the three-language tests pass
  - Depends on: 0.1
  - Approach: add functions to `engine/scripting/include/ayana/scripting/Api.h` so all bindings are generated. Keep `rotation` as degrees around Z

- [x] **0.5 Add mip, array and cube textures to the RHI** `[MUST]` `[M]`
  - Why: shadow cascades, skyboxes, image-based lighting and clean texture filtering all need them
  - Current state: one layer (`engine/rhi/vulkan/VulkanDevice.cpp:748`) and one uploaded mip level (`engine/rhi/metal/MetalDevice.cpp:364`)
  - Done when: GPU tests upload and sample each kind on both backends, and can render into one layer or mip level
  - Depends on: 0.2
  - Approach: extend `TextureDesc`, attachments and uploads in `engine/rhi/include/ayana/rhi/Types.h` and both backends

- [x] **0.6 Add shadow-map support to the RHI** `[MUST]` `[S]`
  - Why: shadow maps can't be rendered or sampled properly without it
  - Current state: no comparison samplers or depth bias; the scene depth buffer is discarded after use (`engine/render/src/Renderer.cpp:471`)
  - Done when: a GPU test renders depth, then samples it with comparison, on both backends
  - Depends on: 0.5
  - Approach: add the fields to the sampler and pipeline descriptions in `engine/rhi/include/ayana/rhi/Types.h`, and implement them twice

- [x] **0.7 Split the renderer into passes with one shared post chain** `[MUST]` `[M]`
  - Why: shadows, post-processing and mixed 2D/3D frames would otherwise be written twice
  - Current state: `engine/render/src/Renderer.cpp` is 1,115 lines with separate `render` and `render2D` paths; bloom is 2D only
  - Done when: both paths run as ordered passes with declared inputs and outputs, bloom works in 3D, and the existing 2D pixel tests pass unchanged
  - Depends on: 0.2, 0.3
  - Approach: move each pass to its own file with a small pass list. A full render graph isn't needed yet

- [x] **0.8 Add tangent and skinning vertex data** `[MUST]` `[S]`
  - Why: normal maps need tangents and animation needs joints and weights; changing the format later breaks every mesh path
  - Current state: one fixed position, normal and UV layout (`engine/render/include/ayana/render/Mesh.h:12`)
  - Done when: meshes declare which streams they have, glTF tangents are loaded or generated, and existing scenes look the same
  - Depends on: 0.2
  - Approach: separate vertex streams; MikkTSpace for missing tangents

- [x] **0.9 Add material assets and a pipeline cache** `[MUST]` `[L]`
  - Why: without them, every new surface type means editing the renderer
  - Current state: three factors per material (`engine/render/include/ayana/render/RenderWorld.h:20`) and hard-coded bindings (`engine/render/src/Renderer.cpp:89`)
  - Done when: a text `.material` asset with factors, textures, blend mode and double-sided settings can be edited in the Inspector with undo, reloads live, and renders on both backends
  - Depends on: 0.5, 0.7, 0.8
  - Approach: a reflected material type in `engine/assets` and `engine/render`; pipelines keyed by material features and vertex streams

- [x] **0.10 Make the simulation step independent of 2D physics** `[MUST]` `[M]`
  - Why: 3D physics needs the same fixed step, interpolation and events without copying the script system
  - Current state: `PhysicsSystem2D` is named directly in `engine/scripting/include/ayana/scripting/ScriptSystem.h:107`, the script context, the player and the editor
  - Done when: the script system steps a list of physics systems, all 2D physics tests pass unchanged, and a build without a 3D physics module works
  - Depends on: 0.4
  - Approach: a small interface (step, interpolate, take events) in `engine/scene`. Record in `docs/DECISIONS.md` that 3D physics and navigation are optional modules

### Foundation work that doesn't block 3D

- [x] **0.11 Add import settings and an asset cache** `[MUST]` `[L]`
  - Why: compression, atlases, color space and packaging all need a processed form of each asset
  - Current state: `.meta` files hold only an ID (`engine/assets/src/AssetDatabase.cpp:154`); the player decodes source files
  - Done when: texture and model settings are stored in `.meta` and edited with undo; outputs are cached by content hash and settings; changing a setting reimports only that asset
  - Depends on: 0.1
  - Approach: an import step in `engine/assets` writing to the project's `Library/` folder

- [x] **0.12 Load assets in the background** `[MUST]` `[L]`
  - Why: the first use of a large asset stalls the game
  - Current state: loads happen in `engine/render/src/TextureCache.cpp:32` and `engine/render/src/ModelCache.cpp:32`; the job system (`engine/core/include/ayana/core/JobSystem.h:32`) is unused
  - Done when: decoding runs on workers, a script can preload a scene and follow its progress, a placeholder shows until an asset is ready, and the thread sanitizer reports no errors
  - Depends on: 0.11
  - Approach: decode on jobs and upload on the main thread. See the deferred `load_async` notes in D-178

- [x] **0.13 Make the editor and player relocatable** `[MUST]` `[S]`
  - Why: neither can run properly on another machine, which blocks packaging
  - Current state: source paths are compiled in (`editor/CMakeLists.txt:158`)
  - Done when: both run from a copied folder with the source tree renamed, including templates and C# scripts
  - Depends on: none
  - Approach: find templates and managed files relative to the executable

- [x] **0.14 Package a desktop game in one click** `[MUST]` `[L]`
  - Why: games made with Ayana can't be shipped today
  - Current state: no packaging or Build menu; NativeAOT publishing for C# exists
  - Done when: a Build command turns MeadowDash into a standalone app for the current desktop system, and it runs on a machine without Ayana, the .NET SDK or source assets
  - Depends on: 0.11, 0.13
  - Approach: a packaging library used by the editor and a command-line tool, plus a pack-file reader in `engine/assets`. Build each system's package in CI. Signing and notarization can follow

- [x] **0.15 Add GPU timings and a profiler panel** `[MUST]` `[M]`
  - Why: 3D performance work needs numbers
  - Current state: optional Tracy hooks (`engine/core/include/ayana/core/Profile.h:10`) and a frame stats overlay
  - Done when: a panel shows CPU and GPU time per pass and texture, buffer and heap memory, on both backends
  - Depends on: 0.7
  - Approach: timestamp queries in the RHI; named scopes; counters at allocation points

- [x] **0.16 Write crash reports** `[MUST]` `[M]`
  - Why: crashes on other people's machines can't be diagnosed
  - Current state: only unsaved-work recovery (`editor/app/Recovery.cpp`)
  - Done when: a forced crash in the editor or player leaves a local report with a stack trace, version and recent log on all three systems; nothing is sent anywhere
  - Depends on: none
  - Approach: Crashpad (Apache-2.0), or a small handler per system

- [x] **0.17 Add positional audio for 2D and 3D** `[MUST]` `[M]`
  - Why: covers the positional audio must-haves for both 2D and 3D
  - Current state: spatialization is off (`engine/audio/src/AudioEngine.cpp:123`), and pan can't be set from a component or script
  - Done when: audio sources have 2D or 3D mode, range and falloff; a listener follows the camera or a chosen object; tests check left, right and distance gain
  - Depends on: 0.4
  - Approach: turn on miniaudio's spatializer; extend `AudioSource` (`engine/scene/include/ayana/scene/Components.h:454`) and add a listener component

- [x] **0.18 Update outdated documentation** `[MUST]` `[S]`
  - Why: the README undersells finished work and misleads new readers
  - Current state: `README.md:135` calls Assist a mock; `docs/ARCHITECTURE.md:219` says SPIR-V output is still to come
  - Done when: both match the code, and `docs/ROADMAP.md` points to this file for 3D ordering
  - Depends on: none
  - Approach: edit the three files

## Milestone 1: remaining 2D must-haves

**No task here blocks 3D**, so any of them can be deferred. If you do only a few, start with 1.1, 1.4 and 1.5: they affect
the most games.

- [x] **1.1 Add sprite assets with free-form frames and pivots** `[MUST]` `[L]`
  - Why: atlases, slicing, pivots and per-sprite collision all depend on it
  - Current state: frames are cells of a uniform grid (`engine/scene/include/ayana/scene/Components.h:193`)
  - Done when: a sprite can use any rectangle and pivot, small images are packed into atlases at import, off-screen sprites are skipped, and existing scenes load unchanged
  - Depends on: 0.11
  - Approach: store frame data with the texture's import settings; pack with stb_rect_pack; migrate by treating grids as generated frames

- [x] **1.2 Add polygon colliders** `[MUST]` `[S]`
  - Why: slopes and per-sprite shapes need them
  - Current state: box, circle and capsule only (`engine/scene/include/ayana/scene/Components.h:355`)
  - Done when: convex and concave outlines collide, can be edited in the Scene view, and are covered by tests
  - Depends on: none
  - Approach: split concave outlines into Box2D polygons

- [x] **1.3 Build a sprite slicer** `[MUST]` `[M]`
  - Why: entering frame sizes by hand is slow and can't handle irregular sheets
  - Current state: collider editing exists (`editor/panels/SceneViewColliders.cpp:56`); no slicer
  - Done when: a sheet can be sliced by grid or by transparent gaps, and pivots and collision shapes can be dragged, with undo
  - Depends on: 1.1, 1.2
  - Approach: a new editor panel that reuses the collider handles

- [x] **1.4 Add sorting layers and Y-sorting** `[MUST]` `[M]`
  - Why: top-down games need it, and today each one scripts its own
  - Current state: one integer order (`engine/scene/include/ayana/scene/Components.h:211`); Emberwood sorts in `samples/emberwood/Assets/Scripts/World.cs:56`
  - Done when: projects define named layers, sprites and tiles can sort by Y within a layer, old scenes look the same, and Emberwood no longer needs its script
  - Depends on: none
  - Approach: extend the sort key in `engine/render/src/Sprite.cpp:8`; store layers in project settings

- [x] **1.5 Add a 2D character controller** `[MUST]` `[L]`
  - Why: this is the only 2D must-have with no implementation, and most 2D games need it
  - Current state: samples push dynamic bodies (`samples/Sandbox/Assets/Scripts/player.lua`)
  - Done when: tests cover slopes with a maximum angle, steps, one-way and moving platforms, and crossing tile seams at speed without catching; all three languages can use it
  - Depends on: none
  - Approach: move-and-slide with capsule casts in `engine/physics`, or Box2D's own character mover functions; add a component and script API

- [x] **1.6 Use smooth outlines for tile collision** `[MUST]` `[M]`
  - Why: edges between merged boxes are a known cause of catching; rolling and fast bodies haven't been tested here
  - Current state: `engine/scene/src/Tilemap.cpp:75` merges tiles into boxes; `docs/milestones/physics-design.md` found no snagging for sliding boxes
  - Done when: balls and capsules roll across tile floors with no bumps in a test
  - Depends on: none
  - Approach: trace tile outlines and create Box2D chain shapes

- [x] **1.7 Render tilemaps in chunks** `[MUST]` `[M]`
  - Why: visible tiles are rebuilt every frame
  - Current state: tiles become sprites in `engine/scene/src/Scene.cpp:516`
  - Done when: an unchanged chunk does no per-frame CPU work, edits rebuild only their chunk, the large-view GPU test passes, and a map can use several tilesets
  - Depends on: 1.4
  - Approach: cached vertex buffers per chunk, split where sorting requires it

- [x] **1.8 Add a 2D follow camera and parallax** `[MUST]` `[M]`
  - Why: nearly every scrolling game rewrites these
  - Current state: zoom and shake are built in (`engine/scene/src/Scene.cpp:642`); follow and bounds are sample scripts; no parallax
  - Done when: components provide follow with smoothing, dead zone and bounds, plus parallax with optional repeat; the editor shows their areas; pixel-perfect mode doesn't jitter
  - Depends on: none
  - Approach: components in `engine/scene`, updated after late update; replace the sample scripts

- [x] **1.9 Add a pixel grid and rulers to the 2D view** `[MUST]` `[S]`
  - Why: pixel art needs exact placement
  - Current state: world grid and snapping (`editor/panels/SceneViewPanel.cpp:419`)
  - Done when: a pixel grid appears at high zoom, rulers follow pan and zoom, and both can be switched off
  - Depends on: none
  - Approach: extend `shaders/grid2d.slang` and the Scene view overlay

- [x] **1.10 Add autotiling and multi-tile brushes** `[MUST]` `[L]`
  - Why: painting edges and corners by hand is slow
  - Current state: brush, rectangle, fill, erase and pick (`editor/panels/SceneViewPanel.cpp:175`)
  - Done when: a tileset can define edge and corner rules, painting picks the right tiles and updates neighbors, and a selected block can be stamped, all with undo
  - Depends on: none
  - Approach: store rules in the tileset and share the solver with the script tile API

- [x] **1.11 Build an animation timeline with onion skinning** `[MUST]` `[L]`
  - Why: timing and alignment are hard to judge from a list of frame numbers
  - Current state: preview and text frame list (`editor/panels/AnimatorPanel.cpp:331`)
  - Done when: frames and events can be dragged on a timeline, playback can be scrubbed, and previous and next frames can be shown faintly, with undo
  - Depends on: none
  - Approach: a timeline widget in the Animator panel, designed so that 3D clips can reuse it

- [x] **1.12 Settle how 2D transforms are presented** `[MUST]` `[S]`
  - Why: the checklist asks for dedicated 2D transforms; a second type would add work everywhere for little gain
  - Current state: 2D objects use the 3D `Transform` (`engine/scene/include/ayana/scene/Components.h:54`)
  - Done when: 2D objects show X, Y, one rotation and scale in the Inspector, and the choice is recorded in `docs/DECISIONS.md`
  - Depends on: 0.4
  - Approach: recommended: keep one type and add a 2D Inspector layout

## Milestone 2: minimum viable 3D

Goal: a small 3D scene you can play, with textured models, shadows, physics and a controllable character.

- [x] **2.1 Import glTF textures and node hierarchy** `[MUST]` `[M]`
  - Why: imported models look flat, and their parts can't be moved separately
  - Current state: `engine/assets/src/Model.cpp:73` flattens nodes; textures are skipped with a warning (`engine/render/src/ModelCache.cpp:51`)
  - Done when: standard glTF sample models show the right textures, and a model can be placed as a prefab that keeps its nodes
  - Depends on: 0.9
  - Approach: create material assets and a prefab on import; keep the node tree in `assets::Model`

- [x] **2.2 Render textured PBR materials** `[MUST]` `[M]`
  - Why: this is the basic look of any 3D game
  - Current state: `shaders/mesh_pbr.slang` uses factors only
  - Done when: base color, normal, metallic-roughness, occlusion and emissive maps and alpha cutout match a reference image on both backends, with mipmaps
  - Depends on: 0.5, 0.9
  - Approach: extend the shader; generate mip levels when textures load

- [x] **2.3 Add sun shadows with cascades** `[MUST]` `[M]`
  - Why: objects seem to float without shadows
  - Current state: one directional light (`engine/scene/src/Scene.cpp:591`), no 3D shadows
  - Done when: shadows are stable while the camera moves, cascade count and distance can be set, and a pixel test covers them
  - Depends on: 0.6, 0.7
  - Approach: depth-only pass into a texture array with filtered comparison sampling

- [x] **2.4 Add point and spot lights** `[MUST]` `[M]`
  - Why: interiors and effects need local lights
  - Current state: not supported in 3D
  - Done when: a scene with 64 local lights renders correctly on both backends, with editor icons and range handles
  - Depends on: 0.3, 0.7
  - Approach: extend the `Light` component; sort lights into clusters on the CPU at first

- [x] **2.5 Add frustum culling and instancing** `[MUST]` `[M]`
  - Why: every mesh is its own draw call, even off-screen
  - Current state: `engine/render/src/Renderer.cpp:437` draws each item
  - Done when: 10,000 repeated objects draw in far fewer calls, off-screen objects are skipped (including in shadow passes), and the stats show both
  - Depends on: 0.3, 0.9
  - Approach: world-space bounds per object; group by mesh and material

- [x] **2.6 Add multisample anti-aliasing** `[MUST]` `[S]`
  - Why: jagged edges are very visible in 3D
  - Current state: Vulkan ignores the sample count (`engine/rhi/vulkan/VulkanDevice.cpp:958`)
  - Done when: 4x anti-aliasing works on both backends and can be switched off
  - Depends on: 0.7
  - Approach: resolve attachments in the RHI and a project setting

- [x] **2.7 Complete the 3D camera** `[MUST]` `[S]`
  - Why: cameras can't roll, and 3D scenes can't use orthographic views
  - Current state: yaw and pitch only (`engine/render/include/ayana/render/Camera.h:10`); two modes (`engine/scene/include/ayana/scene/Components.h:93`)
  - Done when: the camera follows its object's full rotation, 3D orthographic works, and scripts can turn a screen point into a 3D ray
  - Depends on: 0.4
  - Approach: use a quaternion in `render::Camera`; add a camera mode and a script function

- [x] **2.8 Add 3D rigid bodies, colliders and queries** `[MUST]` `[L]`
  - Why: gameplay needs collision
  - Current state: none; `engine/physics` is Box2D only
  - Done when: boxes, spheres, capsules, convex hulls and static meshes collide; triggers, layers and raycasts work from all three languages; motion is interpolated; a 2D-only build leaves the module out
  - Depends on: 0.10
  - Approach: Jolt Physics (MIT) in a new optional `engine/physics3d` module, following `World2D` and `PhysicsSystem2D`

- [x] **2.9 Add a 3D character controller** `[MUST]` `[M]`
  - Why: the playable scene needs a character
  - Current state: none
  - Done when: tests cover slopes, stairs, moving platforms and pushing bodies; all three languages can use it
  - Depends on: 2.8
  - Approach: Jolt's `CharacterVirtual`, with an API that matches 1.5 where possible

- [x] **2.10 Make the 3D editor view practical** `[MUST]` `[M]`
  - Why: building a level is awkward with the current camera and picking
  - Current state: fly camera (`engine/render/src/Camera.cpp:27`); picks by bounding box (`editor/panels/SceneViewTools.cpp:213`)
  - Done when: you can orbit the selection, frame it by size, switch between local and world axes, pick by triangle, and see colliders, lights and camera views
  - Depends on: 2.4, 2.7, 2.8
  - Approach: extend the Scene view tools, and follow `docs/design/STYLE.md`

- [x] **2.11 Make debug drawing work in 3D and hide the grid in games** `[MUST]` `[S]`
  - Why: physics and gameplay are hard to debug without it, and the editor grid shows in 3D games
  - Current state: debug drawing needs a 2D camera (`runtime/main.cpp:384`); the grid is only turned off for 2D (`runtime/main.cpp:398`)
  - Done when: lines, boxes and spheres can be drawn in 3D with or without depth testing, and the player never draws the grid
  - Depends on: 0.7
  - Approach: a line pass; have the player set `drawGrid` to false in both modes

- [x] **2.12 Ship a small playable 3D sample** `[MUST]` `[M]`
  - Why: it proves the parts work together and gives new projects a starting point
  - Current state: `Showcase3D` in the Sandbox is a static scene
  - Done when: a 3D template has a character, third-person camera, moving platforms, pickups, sound and UI; a scripted run completes it in `ctest`; and it holds 60 frames per second on the development Mac
  - Depends on: 0.17, 2.1, 2.2, 2.3, 2.4, 2.5, 2.6, 2.9, 2.10, 2.11
  - Approach: a new project in `samples/`, added to the Hub templates (`editor/app/ProjectHub.cpp:128`)

## Milestone 3: remaining 3D must-haves

3D spatial audio is covered by 0.17.

- [x] **3.1 Add skyboxes and image-based lighting** `[MUST]` `[L]`
  - Why: metals and shaded areas look wrong without an environment to reflect
  - Current state: hard-coded gradient (`shaders/sky.slang:27`)
  - Done when: an HDR image lights the scene and shows as the sky, with strength and rotation settings per scene
  - Depends on: 0.5, 2.2
  - Approach: prefilter a cube map at import and cache it

- [x] **3.2 Add shadows for point and spot lights** `[MUST]` `[M]`
  - Why: local lights shine through walls
  - Current state: none
  - Done when: chosen local lights cast shadows within a fixed memory budget
  - Depends on: 2.3, 2.4
  - Approach: a shared shadow atlas, updated only when something moves

- [x] **3.3 Add transparent meshes** `[MUST]` `[M]`
  - Why: glass, smoke and fades need it
  - Current state: meshes are always opaque
  - Done when: blended materials sort back to front and receive light, and sprites and particles mix correctly with them
  - Depends on: 2.2
  - Approach: a separate pass after opaque meshes

- [x] **3.4 Complete post-processing** `[MUST]` `[L]`
  - Why: exposure, ambient occlusion and stable edges make up much of a finished 3D look
  - Current state: tone mapping, plus bloom from 0.7
  - Done when: exposure, color grading, ambient occlusion and temporal anti-aliasing can be set per scene and switched off
  - Depends on: 0.7, 2.6
  - Approach: add depth, normal and motion outputs, then one pass per effect

- [x] **3.5 Add texture compression** `[MUST]` `[M]`
  - Why: uncompressed textures use 4 to 8 times more GPU memory
  - Current state: no compressed formats (`engine/rhi/include/ayana/rhi/Types.h:53`)
  - Done when: textures import as BC7 or BC5 (desktop) with mip levels, quality can be set per texture, and memory use falls as expected
  - Depends on: 0.5, 0.11
  - Approach: bc7enc_rdo (MIT) at import; add ASTC when mobile starts

- [x] **3.6 Add skinned animation** `[MUST]` `[L]`
  - Why: characters can't move without it
  - Current state: skeletons and animations are ignored on import
  - Done when: glTF characters play clips correctly on both backends, with correct bounds and shadows
  - Depends on: 0.8, 2.1
  - Approach: ozz-animation (MIT) or an own sampler; skin in the vertex shader

- [x] **3.7 Add animation blending, state machines and root motion** `[MUST]` `[L]`
  - Why: characters need smooth changes between movements
  - Current state: the sprite animator (`engine/scene/src/Animation2D.cpp:439`) has states but no blending
  - Done when: an animator can crossfade, blend by speed, layer an upper body, fire events and drive the character controller
  - Depends on: 2.9, 3.6
  - Approach: share the state machine and Animator panel with 2D

- [x] **3.8 Add basic inverse kinematics** `[MUST]` `[M]`
  - Why: feet and hands need to meet the world
  - Current state: none
  - Done when: two-bone and look-at solvers work from scripts, and the sample places feet on slopes
  - Depends on: 3.7
  - Approach: solvers that run after blending; ozz-animation includes both

- [x] **3.9 Add navmesh generation and pathfinding** `[MUST]` `[L]`
  - Why: 3D characters can't find their way
  - Current state: 2D grid paths only (`engine/scene/src/Pathfinding.cpp:21`)
  - Done when: a level's navmesh can be built and shown in the editor, agents walk to a target while avoiding each other, and the script API matches 2D `walk_to`
  - Depends on: 2.8
  - Approach: Recast and Detour (zlib) in an optional module

- [x] **3.10 Add level of detail** `[MUST]` `[M]`
  - Why: distant objects cost as much as near ones
  - Current state: none
  - Done when: simpler meshes are generated at import and switch by screen size without obvious popping
  - Depends on: 0.11, 2.5
  - Approach: meshoptimizer (MIT)

- [x] **3.11 Add compute and indirect drawing to the RHI** `[MUST]` `[L]`
  - Why: occlusion culling, GPU particles and later effects need it
  - Current state: graphics pipelines only (`engine/rhi/include/ayana/rhi/Device.h:63`); `QueueType` is ignored
  - Done when: GPU tests run compute shaders that write buffers and textures, and draw from a GPU-written buffer, on both backends
  - Depends on: 0.5
  - Approach: add compute pipelines, storage textures and indirect draws; remove or implement `QueueType`

- [x] **3.12 Add occlusion culling** `[MUST]` `[L]`
  - Why: hidden rooms are still drawn
  - Current state: none
  - Done when: an indoor test scene draws much less with no visible errors
  - Depends on: 2.5, 3.11
  - Approach: test bounds against the previous frame's depth pyramid

- [x] **3.13 Cache world matrices** `[MUST]` `[M]`
  - Why: deep hierarchies and skeletons repeat the same work many times per frame
  - Current state: `engine/scene/src/Scene.cpp:347` walks up the parents on every call
  - Done when: each changed matrix is computed once per frame, with a speed test for 50,000 objects
  - Depends on: 0.4
  - Approach: mark changed branches; update in parallel with the job system

- [x] **3.14 Finish the 3D editor view** `[MUST]` `[M]`
  - Why: larger levels need faster placement
  - Current state: the result of 2.10
  - Done when: plane handles, surface and vertex snapping, and top, front and side views work
  - Depends on: 2.10
  - Approach: extend `editor/panels/SceneViewTools.cpp`

## Milestone 4: WOW features

Started 2026-12-18. The order and the rules for the whole milestone are in [docs/milestones/wow-plan.md](docs/milestones/wow-plan.md).

### Recommended

These three build on what Ayana already does well, and each is easy to show.

- [x] **4.1 HD-2D: lit pixel sprites in 3D scenes** `[WOW]` `[L]`
  - Why: it joins the engine's strongest area (2D lighting and pixel-perfect art) to its next one, giving Ayana a distinct look instead of a smaller copy of larger engines
  - Current state: sprites draw in 3D scenes but are unlit and always face one way (`engine/render/src/Renderer.cpp:504`)
  - Done when: a sample shows camera-facing sprites that receive light, cast shadows and use normal maps in a 3D scene with depth of field
  - Depends on: 2.3, 2.4, 3.3, 3.4
  - Approach: a lit sprite material with alpha cutout shadows, and a depth of field pass

- [x] **4.2 Time-travel debugging** `[WOW]` `[L]`
  - Why: scenes can already be copied and headless runs repeat exactly, so much of the hard groundwork is done. It also gives the AI assistant exact evidence for finding bugs
  - Current state: no recording; repeatable runs in `runtime/Headless.cpp:192`
  - Done when: while paused, you can scrub back 30 seconds, inspect any object at any point, and see its path as a ghost trail, within a set memory budget
  - Depends on: 0.15
  - Approach: record changed components through reflection. Start with viewing only; resuming play from the past also needs script and physics state

- [x] **4.3 Live Aseprite import** `[WOW]` `[M]`
  - Why: the cheapest of the three and useful daily to pixel artists; images already reload while the game runs
  - Current state: image files reload live (`editor/app/EditorApp.cpp:620`); no Aseprite support
  - Done when: saving an `.aseprite` file updates frames, tags, timing and pivots in the running game without restarting
  - Depends on: 1.1
  - Approach: read the documented file format directly, and map tags to animation clips

### Candidates

- [x] **4.4 Reload shaders live** `[WOW]` `[M]`
  - Why: completes hot reload and speeds up all rendering work, so it is worth doing early
  - Current state: shaders are compiled into the binary (`cmake/Shaders.cmake:1`)
  - Done when: saving a shader updates the editor in about a second, and errors keep the old version
  - Depends on: 0.9
  - Approach: run the Slang compiler from the editor in development builds

- [x] **4.5 Visual scripting (Flow)** `[WOW]` `[XL]`: done as 8.5 to 8.8 in [Milestone 8](#milestone-8-writing-games-in-ayana)

- [x] **4.6 Rule-based level painting** `[WOW]` `[L]`
  - Why: a natural next step after autotiling
  - Current state: none
  - Done when: painting an area such as "forest" places matching tiles, decorations and collision
  - Depends on: 1.10
  - Approach: extend the autotile solver with layered rules

- [x] **4.7 Complete 2D lighting and game feel** `[WOW]` `[M]`
  - Why: small additions to features that mostly exist
  - Current state: soft shadows, bloom, shake, tweens and time scale exist
  - Done when: sprites support normal maps, and hit-stop and squash and stretch are single script calls
  - Depends on: 1.1
  - Approach: a normal-map slot for sprites, and helpers in the script API

- [ ] **4.8 Web export with a shareable link** `[WOW]` `[XL]`: not built; see [FEATURES.md](FEATURES.md#web-export-with-a-shareable-link)

- [x] **4.9 Measure and reduce startup time and download size** `[WOW]` `[S]`
  - Why: the audit couldn't judge this
  - Current state: no release package exists
  - Done when: CI records both, and each has an agreed limit
  - Depends on: 0.14
  - Approach: measure packaged builds, then remove the largest costs

- [x] **4.10 Gameplay rewind with ghost trails** `[WOW]` `[M]`
  - Why: turns the recorder from 4.2 into a game mechanic
  - Current state: none
  - Done when: a script can rewind chosen objects and show their trails
  - Depends on: 4.2
  - Approach: expose recording for selected objects

- [x] **4.11 Larger WOW features** `[WOW]` `[XL]` (each is its own task now: 4.12 to 4.24)
  - Why: kept so that nothing from the checklist is lost; each needs its own plan
  - Current state: none exist
  - Done when: each chosen feature has its own task
  - Depends on: 3.11 for most rendering features
  - Approach: choose by demand from:
    - Shared: on-device preview, live collaborative editing
    - 2D: global illumination, simulated pixel worlds, sprite mesh deformation
    - 3D: real-time global illumination, virtualized geometry, world streaming, GPU particles, motion matching, destruction, cloth, fluids, hair, procedural content tools

### Larger WOW features (planned 2026-12-18)

From 4.11's list, 3D first; the order and the rules for all of them are in [docs/milestones/wow-large-plan.md](docs/milestones/wow-large-plan.md).

- [x] **4.12 GPU particles in 3D** `[WOW]` `[M]`
  - Why: thousands of sparks, embers and dust in 3D; destruction's debris and fluids' rendering build on it
  - Current state: particles are 2D and simulated on the CPU (Particle Emitter 2D)
  - Done when: a Particle Emitter 3D simulates 100,000 particles on the GPU at 60 fps on the reference Mac, lit and sorted with see-through meshes, colliding with the depth buffer, with the 2D emitter's presets
  - Depends on: 3.11
  - Approach: emit, simulate and compact in compute; draw with indirect arguments; collide against the early pass's depth

- [x] **4.13 World streaming** `[WOW]` `[L]`
  - Why: worlds larger than memory, without loading screens
  - Current state: a scene loads whole; assets load in the background (0.12)
  - Done when: a sample world of a hundred cells streams in and out around the camera with no hitch over 2 ms, objects keep their state across a round trip, and the editor edits it cell by cell
  - Depends on: 0.11, 0.12, 3.10
  - Approach: a grid of cells, each a scene file; loaded on jobs by distance, with the far ones as their lowest detail level

- [x] **4.14 Virtualized geometry** `[WOW]` `[XL]` (D-289)
  - Why: film-quality models with millions of triangles, drawn at the detail the pixels need
  - Current state: whole-mesh levels of detail (3.10), GPU culling and indirect drawing (3.11, 3.12)
  - Done when: a scene of a billion source triangles draws at 60 fps on the reference Mac, with no visible popping, from clusters streamed in as they're needed
  - Depends on: 3.10, 3.11, 3.12, 4.13
  - Approach: clusters of 128 triangles in a hierarchy of simplified groups at import (meshoptimizer), chosen and culled per cluster in compute, drawn with indirect draws (no mesh shaders); software rasterizing of tiny triangles later

- [x] **4.15 Real-time global illumination** `[WOW]` `[XL]` (D-290)
  - Why: light that bounces, so rooms are lit by their windows and a red wall tints the floor, without baking
  - Current state: direct light, image-based light from the sky, ambient occlusion
  - Done when: moving the sun or a lamp changes the bounced light within a second, at under 3 ms a frame on the reference Mac, with light leaking through walls no thicker than 0.2 units
  - Depends on: 3.1, 3.11, 4.14 for its simple copy of the scene
  - Approach: a grid of irradiance probes (as DDGI) updated by rays marched in compute through a signed-distance copy of the scene; no hardware ray tracing

- [x] **4.16 Motion matching** `[WOW]` `[L]` (D-291)
  - Why: characters that move like people from a library of motion, without hand-made state machines
  - Current state: clips, blending, state machines, root motion and IK (3.6 to 3.8)
  - Done when: a character steered by a gamepad picks its motion from an hour of capture, turns, starts and stops naturally, and costs under 0.5 ms a frame
  - Depends on: 3.6, 3.7, 3.8
  - Approach: features of pose and trajectory from clips at import, a search for the nearest each few frames, blended in; a database tool in the Animator panel

- [x] **4.17 Cloth** `[WOW]` `[M]` (D-292)
  - Why: capes, flags and curtains that move with the wind and the body
  - Current state: Jolt has soft bodies; nothing uses them
  - Done when: a cloth on a skinned character follows its animation, collides with its body and with the world, and responds to wind, in a sample
  - Depends on: 2.8, 3.6
  - Approach: Jolt soft bodies from a mesh's vertices, pinned to the skeleton where painted

- [x] **4.18 Destruction** `[WOW]` `[L]` (D-293)
  - Why: walls, crates and pillars that break where they're hit
  - Current state: rigid bodies only
  - Done when: a wall in a sample breaks into pieces where it's hit, the pieces fall and settle, and dust rises, with the pieces made when the model is imported
  - Depends on: 2.8, 4.12
  - Approach: Voronoi fracture at import, a body per piece once broken, joints with a strength until then

- [x] **4.19 Fluids** `[WOW]` `[XL]` (D-294)
  - Why: water that pours, splashes and fills
  - Current state: 2D water surfaces (D-143); no 3D water
  - Done when: a height-field lake reacts to what moves through it; and a pour of 50,000 particles fills a basin at 60 fps on the reference Mac, drawn as a surface
  - Depends on: 4.12
  - Approach: shallow-water height fields first; then position-based fluids in compute, drawn as a screen-space surface

- [x] **4.20 Hair** `[WOW]` `[L]` (D-295)
  - Why: hair and fur that look like strands, not cards
  - Current state: none
  - Done when: a character's hair of 20,000 strands moves with its head and the wind and is lit with a strand model, at under 2 ms a frame
  - Depends on: 3.6, 4.17
  - Approach: strands simulated in compute (as TressFX) and drawn as thin lines with a Kajiya-Kay or Marschner model

- [x] **4.21 Procedural content tools** `[WOW]` `[L]` (D-296)
  - Why: build large 3D places by rules, as 4.6 does for tilemaps
  - Current state: hand placement, snapping and surface placement (D-265); 2D areas (4.6)
  - Done when: painting "forest" on terrain scatters trees, rocks and grass by slope and height, a spline lays a road with its fences, and both update when their rules change, with undo
  - Depends on: 4.6, 4.13
  - Approach: scatter rules and splines as components, evaluated in the editor into placed objects; the same rules from scripts

- [x] **4.22 2D global illumination** `[WOW]` `[L]` (D-297)
  - Why: light that bounces between sprites: a glowing crystal tints the cave around it
  - Current state: direct 2D light with soft shadows and normal maps
  - Done when: emissive sprites light what's around them and light bounces once off lit walls, at under 2 ms at 1080p, in a sample cave
  - Depends on: 4.7
  - Approach: radiance cascades over the light buffer, with occluders from shadow casters and tiles

- [x] **4.23 Simulated pixel worlds** `[WOW]` `[XL]` (D-298)
  - Why: worlds where every pixel is sand, water, fire or stone and behaves like it
  - Current state: none
  - Done when: a sample of 1024 x 1024 cells runs at 60 fps: sand falls, water flows, fire spreads, and Box2D bodies collide with the solid cells and can break them
  - Depends on: none
  - Approach: cells in 64 x 64 chunks updated on jobs where something moves; outlines of solid cells to Box2D shapes; drawn as a texture

- [x] **4.24 Sprite mesh deformation** `[WOW]` `[L]` (D-299)
  - Why: sprites that bend: breathing, swaying, limbs that move, without drawing every frame
  - Current state: sprites are quads; 3D skinning exists (3.6)
  - Done when: a sprite gets a mesh from its outline, bones are placed and weights painted in the editor, and it animates with clips in the Animator, as the backlog's skeletal 2D asks
  - Depends on: 3.6, 3.7
  - Approach: a 2D mesh per sprite, skinned with the 3D path's code; Spine import stays apart (its license)

## Milestone 5: the look

Started 2026-12-23, at the owner's request (D-350). The order, the rules and what each stage proves are in
[docs/milestones/look-plan.md](docs/milestones/look-plan.md).

### Stage 1: a style of its own (2D first)

What the owner's lantern-and-shadow game needs, each useful to any 2D game.

- [x] **5.1 Light and shadow as gameplay** `[LOOK]` `[M]` (D-351)
  - Why: stealth, horror and light puzzles ask "is this lit?", and a shadow can be a bridge
  - Current state: 2D shadows are worked out on the CPU as outlines and distances (`engine/scene/include/ayana/scene/Shadows2D.h`), for drawing only
  - Done when: a script asks how lit a point is and by which lights; a light's shadow of a caster is a solid that chosen layers stand on; a character on it is carried as the light moves, neither dropped nor crushed
  - Depends on: 4.7
  - Approach: the shadow of each outline cast from the light, clipped to its radius, as a kinematic Box2D body; queries from the same outlines
  - Docs: manual/2d/light-and-shadow-gameplay, tutorial shadow-bridge

- [x] **5.2 A finished picture in 2D and 3D** `[LOOK]` `[M]` (D-353)
  - Why: grading is most of what makes a scene look finished, in every game
  - Current state: 3D has exposure, contrast, saturation and white balance (D-270); 2D has bloom only, and what's brighter than white clips (`engine/render/src/Renderer.cpp`, `Curve::None`)
  - Done when: 2D scenes grade as 3D ones do, with a curve that keeps bright colors; both have lookup tables, vignette, grain and color fringes; a scene without them looks exactly as before
  - Depends on: 3.4
  - Approach: one last pass for both views, with a pipeline without any of it when nothing is asked for
  - Docs: manual/2d/picture-finish, tutorial night-look

- [x] **5.3 Custom materials** `[LOOK]` `[L]` (D-354)
  - Why: a game's own surfaces: water, holograms, force fields, a drawn style
  - Current state: materials are settings, not code (D-238); sprites have no material; the shader compiler comes only with editors built from source (D-277)
  - Done when: a `.shader` file in Assets makes a sprite's or a mesh's surface, with its settings in the Inspector and in scripts; saving it shows at once; mistakes show in the Console; a packaged game has it compiled, without the compiler
  - Depends on: 0.9, 4.4
  - Approach: a surface function in Slang put into the engine's own sprite and mesh shaders, so lights, shadows and fog go on working; compiled by the editor, and kept in the import cache
  - Docs: manual/3d/custom-shaders, tutorial dissolve-shader

- [x] **5.4 Ready-made styles** `[LOOK]` `[M]` (D-355)
  - Why: outline, glow, dissolve and flash are asked for in most 2D games; toon and rim light give 3D a drawn look
  - Current state: none. Was the backlog's "Sprite shader presets"
  - Done when: each is chosen in the Inspector and changed from scripts, on sprites (outline, glow, dissolve, flash, palette swap) and on meshes (toon steps, rim light, outline)
  - Depends on: 5.3
  - Approach: materials that come with the engine, made as a game's own are
  - Docs: manual/3d/styles, tutorial hit-and-highlight; the styles themselves, `shaders/styles/`

- [x] **5.5 2D atmosphere** `[LOOK]` `[M]` (D-356)
  - Why: depth and mood without painting them into each picture
  - Current state: 2D lights are round (`Light2D`); 2D has no haze or beams
  - Done when: a 2D light can be a cone or shine through a pattern; its beams show in the air and stop at walls; haze lies between layers, by sorting layer or by parallax
  - Depends on: 4.7, 4.22
  - Approach: shape and pattern in the light pass; beams from the light's own shadow row; haze as a layer of color between the sprites
  - Docs: manual/2d/atmosphere, tutorial misty-street

- [x] **5.6 A playable slice: the lantern and the shadow** `[LOOK]` `[M]` (D-357)
  - Why: proves 5.1 to 5.5 together, in a game
  - Current state: none
  - Done when: a level with two characters, a lantern with oil, crates to push and shadows to walk on, winnable, with a test that plays it
  - Depends on: 5.1 to 5.5
  - Approach: a sample with pictures drawn by its generator, until the owner has art made
  - Docs: docs/samples/lamplight, tutorial lamplight

### Stage 2: surfaces and air (3D)

What separates a clean 3D scene from a convincing one.

- [x] **5.7 Reflections** `[LOOK]` `[L]` (D-358)
  - Why: wet streets, polished floors, metal: the largest gap in realism
  - Current state: only the sky reflects (D-259)
  - Done when: a room's own reflections show in its surfaces, by probes that are captured in the editor and by what's on the screen, sharper the smoother the surface
  - Depends on: 3.1, 3.4
  - Approach: boxes with a captured cube map each, blended; then a screen-space trace over the early depth, falling back to them
  - Docs: manual 3d/reflections, tutorial polished-floor, docs/samples/atrium

- [x] **5.8 Volumetric fog and light** `[LOOK]` `[L]` (D-359)
  - Why: beams from any lamp, mist that light falls through
  - Current state: fog has no light in it but the sun's glow; shafts are the sun's only, in screen space (D-255)
  - Done when: lamps and the sun light the fog, with their shadows in it, in under 2 ms at 1080p
  - Depends on: 3.2, 3.11
  - Approach: a grid over the view filled in compute from the lights' lists and shadow maps, smoothed over frames
  - Docs: manual 3d/volumetric-fog, tutorial lamps-in-the-mist, docs/samples/atrium

- [x] **5.9 Decals** `[LOOK]` `[M]` (D-360)
  - Why: dirt, cracks, posters, blood and bullet holes break up clean surfaces
  - Current state: none
  - Done when: a box puts a picture, with its normals and roughness, onto what's inside it; scripts place them where something hit; a thousand are cheap
  - Depends on: 3.11
  - Approach: sorted into the lights' grid of the view, applied in the mesh shader before lighting
  - Docs: manual 3d/decals, tutorial bullet-holes, docs/samples/atrium

- [x] **5.10 Richer surfaces** `[LOOK]` `[M]` (D-361)
  - Why: skin, cloth, car paint and leaves stop looking like plastic
  - Current state: base color, metal and roughness (`shaders/mesh_pbr.slang`)
  - Done when: materials have clear coat, sheen and light that passes through (skin, leaves, wax), read from glTF where it has them, checked against a reference as D-244 does
  - Depends on: 2.2
  - Approach: extra lobes, each its own pipeline, so other materials cost the same
  - Docs: manual 3d/rich-surfaces, tutorial candle-and-velvet, docs/samples/surfaces

- [x] **5.11 Your own models as virtualized geometry** `[LOOK]` `[L]` (D-362)
  - Why: scanned and sculpted models without making simpler ones by hand
  - Current state: only the built-in Rock is one (D-289)
  - Done when: a model marked Virtual in its import settings is drawn as clusters, with its textures, and read level by level from disk
  - Depends on: 4.14
  - Approach: clusters made at import and kept in the cache; textures and normal maps in the cluster path
  - Docs: manual 3d/virtualized-geometry, tutorial scanned-model, docs/samples/boulders

- [x] **5.12 Upscaling** `[LOOK]` `[L]` (D-363)
  - Why: pays for the rest of this stage on weaker machines
  - Current state: temporal smoothing at full size only (D-271). Was half of the backlog's "Upscaling and ray tracing"
  - Done when: 3D is drawn at 50 to 100% and brought to full size, sharp and steady, on both backends, faster than drawn in full
  - Depends on: 3.4
  - Approach: temporal upscaling after AMD's FSR (MIT), on the motion and depth there are
  - Docs: manual 3d/upscaling, tutorial faster-on-weaker-machines, docs/samples/atrium

### Stage 3: how it moves, plays and sounds



- [x] **5.13 3D joints and locked axes** `[LOOK]` `[M]` (D-364)
  - Why: doors, chains, hanging signs, wheels; and side-on games in 3D
  - Current state: no joints in 3D (D-252); Jolt's axis locks are used for Fixed Rotation only (`engine/physics3d/src/PhysicsSystem3D.cpp`)
  - Done when: a Joint 3D (fixed, ball, hinge, slider, distance, spring) with limits, motors and a breaking force; a body's axes can be locked one by one
  - Depends on: 2.8
  - Approach: Jolt's constraints, with the 2D joints' names and script functions
  - Docs: manual 3d/joints-3d, tutorial contraption, docs/samples/contraption

- [x] **5.14 Cinematic timeline** `[LOOK]` `[L]` (D-365)
  - Why: cutscenes, intros, scripted moments
  - Current state: the timeline widget edits clips only. Was in the backlog
  - Done when: cameras, animation, sounds, any component's field and events are arranged on tracks, scrubbed in the editor and played from a script
  - Depends on: 1.11
  - Approach: a `.timeline` asset, tracks through reflection, the editor's timeline widget
  - Docs: manual 3d/timelines, tutorial cutscene, docs/samples/threshold

- [x] **5.15 Sound with space** `[LOOK]` `[M]` (D-366)
  - Why: a cave echoes, a door muffles
  - Current state: volume and pan by distance (D-209, D-273)
  - Done when: zones have an echo; what's behind a wall is muffled; both fade as one walks
  - Depends on: 0.17
  - Approach: reverb and a low-pass filter as nodes of miniaudio's graph, one ray per sound for walls
  - Docs: manual audio/sound-with-space, tutorial echoes-and-walls, docs/samples/hollow

- [x] **5.16 Terrain** `[LOOK]` `[XL]` (D-367)
  - Why: outdoor levels
  - Current state: a ground is a model or a cube. Was in the backlog's "Terrain, foliage, water, sky and weather", with the next two
  - Done when: a landscape is raised, smoothed and painted with layers in the editor, drawn at the detail its distance needs, and collided with
  - Depends on: 3.10
  - Approach: a height field in chunks, simplified by distance; painted weights; Jolt's height field shape
  - Docs: manual 3d/terrain, tutorial landscape, docs/samples/highland

- [x] **5.17 Foliage** `[LOOK]` `[L]` (D-368)
  - Why: meadows and forests that move
  - Current state: Scatter places objects one by one (D-296)
  - Done when: a hundred thousand plants sway in the wind and bend away from what walks through, painted on the terrain
  - Depends on: 5.16, 3.11
  - Approach: instances culled in compute; wind in the vertex shader
  - Docs: manual 3d/foliage, tutorial meadow-in-the-wind, docs/samples/highland

- [x] **5.18 Weather and time of day** `[LOOK]` `[M]` (D-369)
  - Why: rain, snow, storms, sunrise
  - Current state: sky, clouds and fog are settings (D-255)
  - Done when: one component goes through the day and between kinds of weather: sky, sun, fog, rain, snow and wet ground, from scripts too
  - Depends on: 5.7, 5.8, 5.17
  - Approach: drives what exists: Sky and Fog, the sun and the plants' wind; rain and snow of its own on the GPU, and wetness in every material
  - Docs: manual 3d/weather, tutorial a-day-of-weather, docs/samples/lookout

## Milestone 6: tools and reach

Started 2026-12-27, at the owner's request. The order, the rules and what can't be tested here are in
[docs/milestones/tools-plan.md](docs/milestones/tools-plan.md).

- [x] **6.1 Node-based material editor** `[TOOLS]` `[XL]` (D-374)
  - Why: lets artists make materials without code
  - Current state: materials are settings, or a `.shader` file written by hand (5.3, D-354)
  - Done when: a graph produces readable Slang and previews live; a material uses it as any shader; each edit is one undo step; a packaged game has it compiled
  - Depends on: 5.3
  - Approach: the graph is kept in the `.shader` file it writes, so everything that takes one takes a graph. A canvas for nodes that Flow (4.5) can use later
  - Docs: manual 3d/material-graphs, tutorial force-field, docs/samples/curios

- [x] **6.2 Files and textures from scripts** `[SCRIPTS]` `[S]` (D-375)
  - Why: game balance kept in a data file, and minimaps drawn from the level
  - Current state: scripts read only their save data (G8 and G14 in docs/emberwood-gaps.md)
  - Done when: a script reads a JSON file of the project, and shows a texture it made, in Lua, C# and C++; a packaged game has the file
  - Depends on: none
  - Approach: `assets.read_text`, and textures by name that go wherever a texture's path does
  - Docs: scripting/guides/data-files, scripting/guides/textures-from-scripts, tutorial minimap, docs/samples/sketchbook

- [x] **6.3 LDtk and Tiled import** `[2D]` `[M]` (D-376)
  - Why: many 2D teams already use these editors
  - Current state: none
  - Done when: sample maps from both import with layers and collision, and reimport on save
  - Depends on: 1.7
  - Approach: a map is read as a prefab, so placing it, reimport and packaging are the prefabs' own
  - Docs: manual 2d/ldtk-and-tiled, tutorial tiled-level, docs/samples/two-maps

- [x] **6.4 Isometric and hexagonal grids** `[2D]` `[L]` (D-377)
  - Why: supports more kinds of strategy and role-playing games
  - Current state: square grids only (`engine/scene/include/ayana/scene/Tilemap.h`)
  - Done when: painting, sorting, collision and pathfinding work on both
  - Depends on: 1.4, 1.7
  - Approach: put cell-to-world conversion behind a grid type
  - Docs: manual 2d/tile-grids, tutorial hexagon-board, docs/samples/hexfield

- [x] **6.5 Inverse kinematics for 2D bones, and Spine import** `[2D]` `[L]` (D-378)
  - Why: smooth character animation with few images
  - Current state: sprites have meshes, bones, weights and clips (4.24, D-299); no inverse kinematics
  - Done when: a rigged sprite's hand or foot reaches a point, and a Spine file plays
  - Depends on: 4.24
  - Approach: solvers on the sprite's rig; our own reader for Spine's documented formats, as its runtime has a license of its own
  - Docs: manual 2d/spine-and-reaching, tutorial spine-character, docs/samples/inkwood

- [x] **6.6 Spline terrain, vector shapes and SDF shapes** `[2D]` `[L]` (D-379)
  - Why: organic 2D levels and sharp graphics at any size
  - Current state: none
  - Done when: a spline can be edited, filled, textured and collided with; shapes stay sharp at any zoom
  - Depends on: 1.2
  - Approach: a shared path type with a triangulated mesh; the other shapes are formulas in the shader
  - Docs: manual 2d/shapes, tutorial rolling-hills, docs/samples/inkwood

- [x] **6.7 Procedural level generation** `[2D]` `[M]` (D-380)
  - Why: useful for roguelikes
  - Current state: areas paint by rules (4.6) and Scatter places things in 3D (4.21); no level generators
  - Done when: noise, rooms-and-corridors and rule-based generators work from scripts with a seed
  - Depends on: 1.10, 6.4
  - Approach: an engine library over the tile API
  - Docs: manual 2d/made-levels, tutorial endless-dungeon, docs/samples/hexfield

- [x] **6.8 D3D12 and console readiness** `[REACH]` `[XL]` (D-381)
  - Why: best Windows support, and a step toward consoles
  - Current state: `engine/rhi/d3d12/README.md` only
  - Done when: all GPU tests pass on D3D12
  - Depends on: 3.11
  - Approach: a third RHI backend, tried in CI on Windows' software adapter. Console code stays in private repositories (D-001)
  - Docs: manual ship/graphics-backends

- [x] **6.9 Game accessibility, analytics and build automation** `[REACH]` `[L]` (D-382, D-383, D-384)
  - Why: helps finished games reach and keep more players
  - Current state: editor Reduce motion (`editor/app/Preferences.cpp`) and engine CI
  - Done when: games get text scaling, color-blind filters and captions; builds run from one command in CI; analytics is opt-in
  - Depends on: 0.14
  - Approach: three separate pieces; accessibility first
  - Docs: manual ship/accessibility, ship/analytics and ship/build-automation, tutorials settings-for-everyone, what-players-do, docs/samples/market-day

- [x] **6.10 Ray tracing** `[3D]` `[XL]` (D-385)
  - Why: higher image quality on strong hardware
  - Current state: Traced Reflections in Post Processing 3D, on Metal and Vulkan (`engine/render/src/passes/RayTracing.cpp`); the screen's where the card can't. Not tried on a Vulkan graphics card, nor built for Direct3D 12
  - Done when: reflections or shadows are traced in hardware where there is any, and look alike where there isn't
  - Depends on: 5.7, 5.12
  - Approach: Metal's and Vulkan's ray tracing behind the RHI. DLSS has its own license and needs approval
  - Docs: manual 3d/reflections, tutorial hall-of-mirrors, docs/samples/gallery-of-mirrors

- [x] **6.11 Crowds** `[3D]` `[L]` (D-386)
  - Why: cities and large battles
  - Current state: characters keep out of each other's way on a Navigation Mesh (Detour Crowd, `engine/navigation/src/NavMesh.cpp`), and 1,000 of them run at 120 pictures a second on an Apple M5
  - Done when: 1,000 animated agents move at 60 frames per second
  - Depends on: 3.7, 3.9, 3.11
  - Approach: Detour Crowd with GPU skinning
  - Docs: manual 3d/crowds, tutorial busy-square, docs/samples/market-day

## Milestone 7: together and extended

The order is the owner's (2026-12-30). How each is built, and what's left out: [docs/milestones/extend-plan.md](docs/milestones/extend-plan.md).

- [x] **7.1 Multiplayer** `[2D]` `[3D]` `[XL]`
  - Why: a common request that is hard to add late
  - Current state: done on 2026-12-30 (D-398 to D-403). Not tried yet between two real computers, or on Windows
  - Done when: two players share a scene, their own characters answer at once and the others move smoothly, at 150 ms of lag with lost packets; from the editor, and from scripts in all three languages
  - Depends on: none
  - Approach: GameNetworkingSockets; the host decides, shared values are marked in the reflection, one's own character is predicted
  - [x] a. The connection (`engine/net`, D-398)
  - [x] b. Shared objects (`engine/multiplayer`, D-399)
  - [x] c. Movement: smoothing and prediction (D-400)
  - [x] d. Scripts, in all three languages, and a server without a window (D-401)
  - [x] e. The editor: Play with 2 to 4 players, a Network panel (D-402)
  - [x] f. The sample Dust Relay, the manual and a tutorial (D-403)
  - Docs: manual scripting/multiplayer, tutorial play-together, docs/samples/dust-relay

- [x] **7.2 Plugin API, packages and mods** `[REACH]` `[XL]`
  - Why: lets others extend the editor and games
  - Current state: external engine modules (`CMakeLists.txt`) and C++ gameplay modules (`sdk/module`); a project has one Assets folder
  - Done when: a package adds a component and an editor panel, and is installed by version; a player adds a mod to a finished game that allows it
  - Depends on: none
  - Approach: packages as extra asset folders with a lock file; editor extensions through the undo system; mods in Lua's sandbox only
  - [x] a. Packages in a project: assets, scripts and the packaged game (D-404)
  - [x] b. Where they come from: a folder, a zip or a Git address, with a lock file (D-405)
  - [x] c. The Package Manager: the Packages panel (D-406)
  - [x] d. What a package adds to the editor: panels, menu items, Inspector sections, importers, Scene view tools (D-407)
  - [x] e. Mods for finished games that allow them (D-408)
  - [x] f. The sample Workbench, the manual and a tutorial (D-409)
  - Docs: manual editor/packages, editor/extend-the-editor and ship/mods, tutorial a-belt-to-share, docs/samples/workbench

- [x] **7.3 Behavior trees and AI perception** `[2D]` `[3D]` `[L]`
  - Why: reusable enemy logic
  - Current state: none; navigation (3.9, 6.11) and a node canvas (`editor/app/NodeCanvas.h`) are there
  - Done when: a tree can be edited, watched while playing, and used from scripts
  - Depends on: none
  - Approach: a readable file, steps in scripts, senses as components
  - [x] a. Senses: sight, hearing and harm, in 2D and 3D (D-410)
  - [x] b. Behavior trees: the file, and running it with scripts (D-411)
  - [x] c. Their editor, and watching one while the game plays (D-412)
  - [x] d. The sample Night Watch, the manual and a tutorial (D-413)
  - Docs: scripting guides senses and behavior-trees (with the panel), tutorial guard-on-its-rounds, docs/samples/night-watch

- [x] **7.4 Gameplay frameworks** `[2D]` `[3D]` `[XL]`
  - Why: abilities, inventory, quests and dialogue recur in many games
  - Current state: sample scripts only
  - Done when: each is an optional package with a sample
  - Depends on: 7.2
  - Approach: script packages, not engine code
  - [x] a. Stats and abilities (D-414)
  - [x] b. Inventory and items, with a bag on the screen (D-415)
  - [x] c. Quests, and dialogue with translations (D-416)
  - [x] d. The sample Caravan, the manual and a tutorial (D-417)
  - Docs: docs/GAMEPLAY.md, manual page gameplay-packages, tutorial a-quest-for-the-well, docs/samples/caravan

## Milestone 8: writing games in Ayana

Approved by the owner on 2026-12-30, who wants **Lua, C# and C++ to have the same priority**: no task is done with one of them alone. How each is built, and what's left out:
[docs/milestones/write-plan.md](docs/milestones/write-plan.md).

- [x] **8.1 The Code panel** `[2D]` `[3D]` `[L]`
  - Why: small changes to a script without leaving the editor
  - Current state: done on 2026-12-30 (D-418)
  - Done when: a Lua, a C# and a C++ script are each made, written, saved and found again in the panel, and unsaved work comes back after a crash
  - Depends on: none
  - Approach: a text model of our own (D-418), and a panel that draws it
  - [x] a. The text: lines, cursors, undo, blocks, finding, and the colors of each language (D-418)
  - [x] b. The panel: tabs, writing, saving, find and replace, folding
  - [x] c. New scripts from the panel, unsaved work kept, and renamed files followed

- [x] **8.2 Help while writing, in Lua, C# and C++** `[2D]` `[3D]` `[XL]`
  - Why: the engine's functions are found by typing, and mistakes are seen before the game runs
  - Current state: done on 2026-12-30 (D-420)
  - Done when: in each of the three languages: names are completed, help shows over a name and in a call, an unknown name is underlined, and one goes to where a name is defined
  - Depends on: 8.1
  - Approach: Luau.Analysis; the compiler library in the .NET SDK; clangd when it's installed, and the module's headers without it

- [x] **8.9 The Code panel's bar, find box and map** `[2D]` `[3D]` `[M]`
  - Why: what one knows from other code editors is where one looks for it
  - Current state: the owner's list of 2026-12-30, to be done right after 8.2 and before 8.3; all of it is there (D-421, D-422)
  - Done when: everything below works in Lua, C# and C++ files alike, and in other text files where it makes sense
  - Depends on: 8.2
  - Approach: buttons at the foot that open one list with an input box, at the top of the text
  - [x] a. "Ln 10, Col 7": opens a box to type the line to go to, which says how many there are
  - [x] b. "Spaces: 4": indent with spaces or tabs, how wide a tab is shown, detect it from the text, change the whole file to either, and remove spaces at the ends of lines
  - [x] c. "LF" or "CRLF": how lines end
  - [x] d. The language: chosen from a list, or detected from the name; with colors for CMake and other files one opens here (Markdown, XML, Python, shell, YAML)
  - [x] e. How many errors and warnings there are: opens the list of them, and each leads to its line
  - [x] f. The kind of file as a picture on each tab
  - [x] g. Find and replace in a box that floats over the text, at its top right; replacing opens with an arrow
  - [x] h. A map of the whole file (minimap), to see where one is and to go somewhere else. In Preferences, and with a right click on it: shown or not, at the right or the left, how wide, letters or plain blocks, and whether the part in view is marked always or only under the mouse
  - [x] i. The size of the letters: Ctrl (Cmd on a Mac) with +, - or the mouse wheel, and 0 for the normal size, between a smallest and a largest; kept for the next time

- [x] **8.3 The code connected to the editor** `[2D]` `[3D]` `[M]`
  - Why: an error leads to its line, and a saved script runs at once
  - Current state: done on 2026-12-30 (D-423)
  - Done when: an error in the Console opens its line, saving reloads the running game, and a word is found in all of a project's scripts
  - Depends on: 8.1
  - Approach: the Console's places (D-050), the reload status (D-051)

- [x] **8.4 Assist in the code** `[2D]` `[3D]` `[M]`
  - Why: an error is explained, and a fix shown before it's made
  - Current state: done on 2026-12-30 (D-424)
  - Done when: "Fix with AI" and "Explain" work with the mock provider in each language, and a fix is seen as a difference, then accepted or rejected
  - Depends on: 8.1
  - Approach: Assist's own Proposals (D-044)

- [x] **8.10 How the Code panel looks** `[2D]` `[3D]` `[M]`
  - Why: one writes better in the font and the colors one is used to
  - Current state: done on 2026-12-31 (D-433), from the owner's list of that day
  - Done when: everything below applies at once to every open file, in Lua, C# and C++, and is kept
  - Depends on: 8.9
  - Approach: tables of colors, and the computer's own fonts
  - [x] a. The shown file's tab is one with the text, in its background color; no pictures in the tabs
  - [x] b. Errors and warnings in one row that doesn't move
  - [x] c. Preferences > Code Editor: font, size, line height, the cursor's style and animation, and back to the defaults
  - [x] d. Themes apart from the interface's: Ayana Dark and Light, Gruvbox Dark and Light
  - [x] e. The Scripting layout: the code in the middle, files left, Console below, Assist right
  - [x] f. The FileSystem panel stays where it's scrolled to

- [x] **8.5 Flow: graphs that run** `[2D]` `[3D]` `[XL]`
  - Why: games without writing code
  - Current state: done on 2026-12-30 (D-425, D-426). The panel to draw them in is 8.6
  - Done when: one graph, written as Lua, C# and C++, does the same in all three
  - Depends on: none
  - Approach: a form without a language, and a writer for each (D-419)

- [x] **8.6 The Flow panel** `[2D]` `[3D]` `[L]`
  - Why: graphs are made by hand
  - Current state: done on 2026-12-30 (D-427, D-428)
  - Done when: CoinPickup is built by hand, with its code shown beside it
  - Depends on: 8.1, 8.5
  - Approach: the node canvas, and the Code panel's text

- [x] **8.7 Watching a graph run** `[2D]` `[3D]` `[L]`
  - Why: one sees why a graph does what it does
  - Current state: done on 2026-12-30 (D-429)
  - Done when: wires light up while the game plays, values show, an error leads to its node, and the game stops at a node when asked
  - Depends on: 8.6
  - Approach: a copy of the script that says what it does, in each language

- [x] **8.8 Nodes of one's own, and Assist** `[2D]` `[3D]` `[L]`
  - Why: a graph stays small, and can be asked for
  - Current state: done on 2026-12-31: nodes of one's own (D-430), Assist (D-431), and [Fireflies](docs/samples/fireflies.md), a sample made only with Flow (D-432)
  - Done when: a group of nodes becomes one node, CoinPickup is built through Assist's panel, and a sample is made only with Flow
  - Depends on: 8.6
  - Approach: Proposals, as for scripts

## Fast start

Approved by the owner on 2026-12-31: the splash was only decorative, and nothing was prepared while it showed. Measured on the M5: the Hub is ready in 0.25 s, a first start takes 2.2 s, and a project's first opening
waits 0.3 to 1 s for C# and 1.9 s for C++, with the window frozen. Lua, C# and C++ count the same.

- [x] **F.1 A splash that shows the work, and each step's time in the log** `[S]` (D-434)
- [x] **F.2 A loading screen for projects** `[M]` (D-436): reading the files, the scene's pictures and models; the editor comes with the scene complete
- [x] **F.3 Scripts compile in the background** `[M]` (D-435): one looks around and edits at once, the status bar says so, and Play waits
- [x] **F.4 Preparing while the Hub shows** `[M]` (D-437): sound, .NET and the other renderers. A project's code never runs before it's opened
- [x] **F.5 More kept on disk** `[M]` (D-438): Vulkan's pipelines. Direct3D 12's wait for a real card's numbers; virtual geometry and the templates' pictures didn't need it
- [x] **F.6 Limits in CI** `[S]` (D-439): the editor's start, first and later, on macOS

## Milestone 9: what is seen

Approved by the owner on 2026-12-31: the gaps of FEATURES.md that a player sees, the first five in the owner's order. The order, and what was decided:
[docs/milestones/seen-plan.md](docs/milestones/seen-plan.md).

- [x] **9.1 Game UI: turned elements, complex scripts, color emoji** `[2D]` `[3D]` `[L]`
  - Why: livelier screens, and games in any language
  - Current state: done (D-440, D-441, D-442)
  - Done when: a menu in Arabic and one in Hindi read right, an emoji shows in color, and a turned button is clicked where it's seen
  - Depends on: none
  - Approach: a turn in UI Rect; HarfBuzz and SheenBidi; the font's own color pictures
  - [x] a. Turned elements: Rotation, a Rotate track in UI Tween, clicks and clipping that follow, and turning by hand in the UI Designer (D-440)
  - [x] b. Right-to-left and complex scripts: joined and combined letters, lines that run either way, fonts found for what a font lacks, carets and selections that follow (D-441)
  - [x] c. Color emoji, from a font the game brings: both of the ways fonts keep them, untinted, one step for the caret (D-442)

- [x] **9.2 Water: foam, and fluids that meet colliders** `[3D]` `[L]`
  - Why: shores that look alive, and liquid that fills a cup
  - Current state: done (D-443, D-444)
  - Done when: foam shows at a shore and behind what moves, and a poured fluid stays in a cup made of colliders
  - Depends on: none
  - Approach: foam kept on the water's own grid; colliders as distances in the fluid's shaders
  - [x] a. Foam: around what stands in the water, along any shore, and behind what moves (D-443)
  - [x] b. Fluids and colliders: boxes, balls and capsules, still or moving; a deep basin no longer sinks into a flat layer (D-444)

- [x] **9.3 Weather: tracks in snow, drops on windows, weather in 2D** `[2D]` `[3D]` `[M]`
  - Why: a world that reacts to its weather
  - Current state: Weather and Time (D-369), in 3D and in 2D (D-447); tracks in the snow (D-445); drops on windows (D-446)
  - Done when: who walks through snow leaves tracks that fill again, drops run down glass, and a 2D scene has rain, snow and fog
  - Depends on: none
  - Approach: to be planned with each part
  - [x] a. Tracks in the snow: footprints and furrows that new snow fills (D-445)
  - [x] b. Drops on windows: a material's Rain Drops hang there when it is wet and run down when it rains (D-446)
  - [x] c. Weather in 2D: rain and snow that lamps light, dry places under what is solid, snow on ledges, the light of the hour (D-447)

- [x] **9.4 Fog on particles, hair and unlit sprites** `[3D]` `[S]`
  - Why: nothing stands out of the mist
  - Current state: on meshes (D-359), and on particles, hair and unlit sprites (D-448)
  - Done when: each is as foggy as a mesh at the same place
  - Depends on: none
  - Approach: the same lookup in their shaders

- [x] **9.5 Motion blur, `.cube` looks, fading between looks** `[2D]` `[3D]` `[S]`
  - Why: a finish as in films
  - Current state: Post Processing (D-353); looks from `.cube` files, which fade into each other (D-449); motion blur (D-450)
  - Done when: a fast object leaves a trail, a `.cube` file colors the picture, and one look fades into another from a script
  - Depends on: none
  - Approach: motion for the blur; the look as tiles in one texture

- [x] **9.6 A camera into a texture, split screen, input for each player** `[2D]` `[3D]` `[M]`
  - Why: security screens, portals, minimaps, and two players on one screen
  - Current state: a camera draws into a Camera Picture, which materials, sprites and UI show (D-451); cameras share the screen (D-452); actions are read for each player (D-453)
  - [x] a. A camera into a texture (D-451)
  - [x] b. Split screen (D-452)
  - [x] c. Input for each player (D-453)
  - Done when: a screen in the world shows another camera, and two players play with two gamepads, each in half the window
  - Depends on: none
  - Approach: several views in one frame

- [x] **9.7 Morph targets** `[3D]` `[M]`
  - Why: faces that talk, blink and feel
  - Current state: a glTF face changes shape from its clips, the Inspector and scripts (D-454). Berry Bump, a split-screen game for two in Lua, C# and C++, shows it with 9.6 (D-455)
  - Done when: a glTF face changes shape from its clip, the Inspector and a script
  - Depends on: none
  - Approach: a vertex buffer for each changed object, written when its shape changes

- [x] **9.8 Hair and particle shadows, particles lit by lamps** `[3D]` `[M]`
  - Why: hair and smoke belong to the scene
  - Current state: lamps light both, and both take and cast shadows, each with its own setting (D-456). Breeze, Curios and Rubble show it
  - Done when: smoke is lit by a lamp and shades the floor, and hair shades a face
  - Depends on: 9.4
  - Approach: the lights' lists and shadow maps

- [x] **9.9 Shadows of custom shaders, outlines on see-through meshes** `[3D]` `[S]`
  - Why: no visible errors
  - Current state: shadows and the pass before the picture have the shader's shape and holes, and a see-through mesh has its outline (D-457)
  - Done when: a mesh that its shader bends has a bent shadow, and glass has an outline
  - Depends on: none
  - Approach: the shader's vertex part in the shadow pass

- [x] **9.10 Normal maps on tiles, a fixed resolution with bars** `[2D]` `[S]`
  - Why: better light on tilemaps, and cleaner pixel art
  - Current state: a tilemap and its layers have a normal map, and a 2D camera a Resolution with bars, which can be drawn small too (D-458). The Sandbox's Effects scene shows both
  - Done when: a lamp shows a tile's relief, and a 320 x 180 game has bars on any window
  - Depends on: none
  - Approach: the sprites' normal pass; a part of the screen, as split screen has

- [x] **9.11 A resolution that follows the frame time** `[3D]` `[S]`
  - Why: steady speed
  - Current state: Post Processing has a Target FPS, and a Smallest Size (D-459). Key 5 in the Atrium sample shows it
  - Done when: a heavy scene holds its frame time by drawing smaller, and goes back
  - Depends on: none
  - Approach: the GPU's own timings

- [x] **9.12 Decals on animated characters** `[3D]` `[M]`
  - Why: mud, wounds and wet clothes
  - Current state: a decal under a character is On Character: it stays on the skin and bends with it (D-460). Mud does so in the Lookout sample
  - Done when: a decal stays on a character's arm as it moves
  - Depends on: none
  - Approach: the decal lies on the skin as the model was made, which each vertex passes on

- [x] **9.13 2D shapes: holes, gradients, lines that change width** `[2D]` `[M]`
  - Why: more varied vector art
  - Current state: a shape under another can cut a hole in it, colors go from one to another, and an outline has a width at each point (D-461). Inkwood shows all three
  - Done when: each shows in the Inspector, and collision follows the holes
  - Depends on: none
  - Approach: holes are shapes of their own, cut out on the CPU; drawing, physics and shadows take what's left

- [x] **9.14 Cloth from a model's own mesh, and tearing** `[3D]` `[L]`
  - Why: real clothes
  - Current state: cloth can be a model, or a part of an animated character that hangs from its skin; it tears where it's stretched too far, and scripts can cut it (D-462). Windswept shows all three
  - Done when: a modeled cape hangs from a character, and a flag tears where it's cut
  - Depends on: none
  - Approach: the same soft bodies, made from the mesh's points and triangles, and made again with more points when it's torn

- [x] **9.15 Simple far models, crowds and world cells** `[3D]` `[L]`
  - Why: longer views at the same speed
  - Current state: with Far Pictures on, small models (D-464), characters that play one clip (D-465) and plants of a landscape (D-466) are drawn as pictures of them, and a World Streamer's Far Distance shows cells that aren't loaded (D-467). D-463 says what each cost before
  - Done when: the far part of each costs a fraction of what it does now, and the change isn't seen
  - Depends on: 9.6
  - Approach: pictures of a model from many sides

- [x] **9.16 Terrain: more layers, holes and caves** `[3D]` `[L]` (D-468)
  - Why: richer landscapes
  - Current state: was four layers, no holes (D-367)
  - Done when: a hillside has a cave one can walk into, and eight layers
  - Depends on: none
  - Docs: manual 3d/terrain, tutorial a-cave-in-the-hill, docs/samples/highland

## Backlog: good-to-have features

Moved to [FEATURES.md](FEATURES.md#part-2-still-to-build), which lists every feature, built or not (D-372).
