# Ayana architecture

This document covers how the engine is split into modules, what each module may depend on, and how
new backends (including private console modules) plug in.

## Modules and boundaries

```
core ─► math ─► assets ─► audio ─► physics ─► platform ─► rhi ─► render ─► scene ─► scripting ─┬─► editor  (ayana-editor)
  │                                               │          │                                 └─► runtime (ayana-player)
  └─► ecs ─► reflect  (used by scene and up)                        └─ sdl3/   └─ metal/, vulkan/, d3d12/  (backends; webgpu/ reserved)
```

Every module is a static library target (`ayana::core`, `ayana::math`, …). A module links **only** to
the modules to its left, so CMake rejects any dependency that points the wrong way.

| Module | Path | Responsibility | May use |
|---|---|---|---|
| core | `engine/core` | Types, asserts, `Guid`, logger + ring buffer, structured diagnostics (`Diagnostic`, compiler / Lua error parsers), `EventBus`, linear arena, job system, time, profiling macros | C++ standard library only |
| reflect | `engine/reflect` | `Registry` of reflected types (fields, attributes, enums, ECS component ops), filled by code generated from annotated headers (`tools/reflect`), which also write the reflection manifest (`ayana-manifest.json`: types, fields, enums, script API functions, doc comments; D-053) | core, math, ecs |
| ecs | `engine/ecs` | `World`: entities (index + generation handles, a `Guid` each), sparse-set component pools, views; copyable | core |
| math | `engine/math` | `vec2/3/4`, `quat`, `mat4` (column-major, reverse-Z projection) | core |
| assets | `engine/assets` | Project file, asset database (scan, change and move detection, a Guid per asset from `.meta` sidecars), image decoding (stb_image), glTF import (cgltf) | core, math |
| audio | `engine/audio` | `AudioEngine`: playback on miniaudio (voices, loop, pitch, pause), no miniaudio types in the API | core, miniaudio |
| physics | `engine/physics` | `World2D`: 2D physics on Box2D v3 behind an engine API (no Box2D types leak) | core, math, Box2D |
| platform | `engine/platform` | `Platform` / `Window` interfaces, events, `InputState`, backend registry | core, math |
| platform/sdl3 | `engine/platform/sdl3` | SDL3 implementation of the platform interface | platform, SDL3 |
| rhi | `engine/rhi` | Render Hardware Interface: `Device`, `CommandList`, `Swapchain`, handles, backend registry | core, platform (for the native surface type) |
| rhi/metal | `engine/rhi/metal` | Metal backend (metal-cpp) | rhi, metal-cpp |
| rhi/vulkan | `engine/rhi/vulkan` | Vulkan 1.3 backend (volk, VMA; D-029) | rhi, Vulkan-Headers, volk, VMA |
| rhi/d3d12 | `engine/rhi/d3d12` | Direct3D 12 backend, on Windows (D-381) | rhi, D3D12 Memory Allocator |
| render | `engine/render` | Camera + fly controls, meshes, forward renderer, screenshots, built-in shaders; fonts (`Font`: stb_truetype, `layoutText`, `caretStops`; `FontCache`: glyph atlases) and the game UI pass (`drawUi`) | rhi, math |
| scene | `engine/scene` | `Scene`: an entity tree on an `ecs::World` (EntityInfo, Hierarchy, Transform on every entity; reflected optional components in `Components.h`); builds a `RenderWorld`; `PhysicsSystem2D` with collision layers; scene files v2 (and the v1 reader); prefabs and scene deltas (undo); game UI (`Ui.h`: the UI components, `updateUi` layout to quads, `updateUiInput` pointer, focus, editing and events; docs/UI.md) | render, physics, ecs, reflect, platform |
| physics3d | `engine/physics3d` | 3D physics on Jolt behind `scene::Physics3D` (no Jolt types leak); left out with `AYANA_PHYSICS_3D=OFF` | scene, Jolt |
| navigation | `engine/navigation` | Navigation meshes, finding the way and crowds on Recast and Detour behind `scene/Navigation.h` (no Recast types leak); left out with `AYANA_NAVIGATION=OFF` | scene, physics3d, Recast |
| http | `engine/http` | HTTPS requests with streamed replies (`HttpStream`: NSURLSession, WinHTTP or the system's libcurl, loaded when it's first needed; D-197, D-383). Used by `analytics.*` in games and by Assist in the editor | the OS's HTTP client |
| net | `engine/net` (`ayana_network`) | Multiplayer's connection: `Session` (host, join, players, messages that surely arrive or may not, the line's quality, a made-up bad line) and `Bytes.h` (reading what others sent, checked) on GameNetworkingSockets, whose types stay in `Transport.cpp`; without it with `AYANA_NETWORK=OFF`, when nothing connects (D-398) | core, GameNetworkingSockets |
| multiplayer | `engine/multiplayer` | `SharedScene`: a scene everyone in a session has a copy of; the host tells of its Network Objects (made, changed, moved, gone), the others follow. `Values.h`: reflected values as bytes, read without trusting them (D-399) | scene, net |
| scripting | `engine/scripting` | The script API (`Api.h`: `AYANA_FUNCTION`s on an `api::Context`, described in the manifest; D-053) and its bindings generated from the manifest (D-054): the C ABI (`CApi.h`, `ayana_api.h`) for C# and C++ modules, and the Lua bindings; `ScriptSystem`: Luau VM, one sandboxed thread per script (docs/SCRIPTING.md); starts Audio Sources on Play; `Online`: the multiplayer session behind `net.*`, and whose input a script reads (D-401) | scene, multiplayer, platform, audio, Luau |
| scripting/dotnet | `engine/scripting/dotnet` + `managed/` | `dotnet::Host`: hosts .NET through nethost / hostfxr (only with `AYANA_ENABLE_DOTNET`); `dotnet::CSharpScripts`: C# Behaviours riding on the ScriptSystem, building the game code (D-057); `Ayana.Engine` (generated C# API + `Behaviour`) and `Ayana.Runtime` (entry points, the game code loader) (D-056) | scripting, core, nethost |
| scripting (behaviours, modules) | `engine/scripting` + `sdk/module/` | `BehaviourRuntime`: the C protocol shared by C# and C++ behaviours; `NativeModule`: building (CMake) and loading C++ gameplay modules; the module SDK (D-060) | scripting |
| editor | `editor/` | Editor application (Dear ImGui), theme, panels | everything above + Dear ImGui + SDL3 |
| flow | `editor/flow` (`ayana_flow`) | Flow without UI (D-426): graphs and their text (`FlowGraph`), the nodes there are, made from the reflection manifest (`FlowNodes`), what can be done to a graph (`FlowEdit`), nodes of one's own (`FlowOwn`, D-430: put in their place before a script is written), and the Lua, C# or C++ a graph writes (`FlowScript`). `writeWatched` writes the copy that runs while a graph is watched (D-429): it reports to the host's `api::FlowWatcher`, which is the editor's `FlowWatch`; a game has none. `ayana-flow` (tools/flow) is the same from the command line | core, math, nlohmann/json |
| assist | `editor/assist` (`ayana_assist`, `ayana_net`) | Ayana MCP and Assist without UI (D-163 to D-168, D-195 to D-202): Proposals and their checks, the tools and their JSON Schemas, MCP's JSON-RPC (`McpSession`), the loopback listener (`McpServer`), consent and waiting cards (`AgentHost`), Assist's conversation (`AssistSession`) and providers (`IAIProvider`: `MockProvider`, `OpenAIProvider`, `AnthropicProvider`), API keys in the OS's secure store (`Keys`), server-sent events (`SseParser`), and graphs in Proposals (`GraphHelp`, D-431) | scene, http, flow, code, nlohmann/json, OS sockets |
| ayana-mcp | `editor/mcp` | The stdio relay agents start: finds `Library/mcp.json`, relays MCP to the editor, answers alone while it isn't running | `ayana_net`, nlohmann/json |
| packaging | `packaging/` | `packageGame()` and `ayana-build`: a project as a standalone game (D-207), zipped, checked and reported, and the workflow that builds it on GitHub (D-384); a project's packages, from folders, `.zip` files and Git (D-405). Used by the editor, never part of a game | assets, platform (sdl3), scripting, scripting/dotnet |
| runtime | `runtime/` | `ayana-player`, the standalone game runtime | everything above, **not** editor |

Rules:

* **render does not know about scene.** The scene produces a plain `render::RenderWorld` (draw items + light)
  each frame, and the renderer consumes it. The renderer knows nothing about the ECS or the scene.
* **runtime never links editor code.** The player and the editor share the engine libraries only.
  The editor's Scene panel calls the same `Renderer::render()` as the player, so both show the same scene.
* **The editor UI is drawn through the RHI.** `editor/app/ImGuiRenderer` renders Dear ImGui with its own Slang
  shader and supports ImGui's dynamic textures (uploads via `CommandList::copyBufferToTexture`); `ImGuiBackend`
  pairs it with SDL3 input. ImGui texture ids are RHI texture handles (`ui::texture()`), so a new RHI backend
  needs no editor code.

## Frame flow

Editor (`EditorApp::frame`):

1. Poll platform events. They feed `InputState`, and Dear ImGui receives the raw SDL events through
   `Platform::setNativeEventHook`. Native file-dialog results also arrive here, on the main thread.
2. Rescan the Assets folder twice a second; changed textures, models, sounds and scripts reload
   (`applyAssetChanges`).
3. Update the editor cameras when the Scene view is hovered or flying. In Play mode:
   `ScriptSystem::runFrame()` (D-094; the player and headless runs use the same): scripts matched to the scene,
   updates, physics steps with fixed updates, trigger / collision callbacks, late updates, then requests from
   scripts (`game.restart()`). Then `Scene::update()` (sprite animation, particles, behaviours).
4. Build the UI: the top bar (`TopBar.cpp`), the play banner, the status bar and the dock space with the
   panels. Panels edit the scene through `EditorCommands` (create, delete, reparent, clipboard) and
   `EditorCommands::endFrame()` turns edits into undo snapshots (D-020). `SceneViewPanel` and `GamePanel`
   size their render targets to the panel in physical pixels (Retina aware) and show them with `ImGui::Image`.
5. `Device::beginFrame()`. This blocks while 3 frames are in flight, then releases resources that were
   destroyed 3 frames ago.
6. Record one command list:
   * The Scene view: `Renderer::render()` (HDR pass with sky, meshes, sprites, grid, then tonemap) or
     `Renderer::render2D()` (below), from the editor camera.
   * The Game view, when its tab is visible: the same through the scene's game camera, with a second
     `Renderer` instance (different target size).
   * The ImGui pass draws into the swapchain image.
7. Submit with present, then `Device::endFrame()`.

### Game UI (D-102 to D-112)

UI elements are scene objects with UI components (`engine/scene/include/ayana/scene/Ui.h`). Each frame, before
scripts:

1. `updateUi(scene, screen)` lays out every canvas (anchors, layouts, fit content, scroll offsets, value fills and
   handles) and writes each element's `rect` (canvas units) and `screenRect` (pixels).
2. `readUiKeys` turns `InputState` into a `UiInput` (navigation, wheel, the right stick, editing keys and typed
   text); `updateUiInput` does hover, press, click, drags, focus and navigation, toggles, sliders and text editing,
   and returns events plus what it used. The caller takes those from `InputState` (`consumeMouse`, `consumeWheel`,
   `consumeUiKeys`), turns the window's text input on while a field is edited, and queues the events on the
   `ScriptSystem`, which calls On Click / On Value Changed / On Submit at the start of the next update.
3. When rendering, `updateUi(scene, screen, &renderWorld, textures, fonts)` adds `UiQuad`s (canvases by order,
   elements in Hierarchy order, each with its scroll views' clip) and the renderer's UI pass draws them after
   tonemapping, through the sprite shader's `fsUi` entry (sRGB out, scissored per clip).

Nothing in the UI writes what the user set: value displays, hidden checkmarks and clamped scrolling are worked out
at layout and draw time, and only transient fields (marked `Transient`) change.

### The simulation step (D-240)

`ScriptSystem::runFrame` steps a `scene::SimulationSystem`: in the player and the editor a `scene::Simulation`, a list that
holds `PhysicsSystem2D`. A frame runs the fixed steps that are due; before each, scripts' `on_fixed_update` runs once. Then
every system draws its objects between their last two poses, and its events go to the scripts. Another kind of physics
implements `SimulationSystem` and is added to the list.

### Drawing a view (D-235)

`Renderer::render` (3D) and `render2D` each put together a `PassList` and run it. A `Pass` declares the textures it
reads and what it draws into, and records its draws; the list works out the state changes between passes, and stops a
pass that reads something no earlier pass wrote. The passes are in `engine/render/src/passes`, a file each:

| File | What it adds |
|---|---|
| `Scene3D` | sky, meshes by material (`MaterialCache`, D-238) and sprites, and the 3D grid, which the scene hides and bloom doesn't touch |
| `Reflections` | before the main view: the pictures of reflection probes, from the scene drawn in six directions, folded into tiles from sharp to rough (D-358). `mesh_pbr.slang` reads them, and `Screen` keeps the last picture for what's mirrored from the screen |
| `RayTracing` | in compute, before the main view, where reflections are traced (D-385): the triangles of new and moving meshes (`ray_triangles.slang`), the structures that rays search, and copies of the pictures. `mesh_pbr_rays.slang` and `mesh_rich_rays.slang` are the mesh shaders that trace (`rays.slangh`) |
| `mesh_rich.slang` | `mesh_pbr.slang` built once more for materials with a clear coat, sheen or light that passes through (D-361); `Scene3D` picks it by the material |
| `VirtualGeometry` | in compute, before the scene: which clusters of the virtual meshes (the rock, D-289, and models imported as Virtual, D-362) each view needs. Reads their finer levels from the import cache as they're needed. The clusters are made by `assets::buildVirtualMesh` |
| `TerrainCache` | a Terrain's chunks as meshes with simpler versions, and its layers as a material for `shaders/terrain.shader` (D-367). `MaterialCache` has it; `Scene::buildRenderWorld` puts its chunks among the meshes |
| `Foliage` | a Terrain's plants (D-368). `assets::growPlants` works out where they stand and `TerrainCache` keeps them; `foliage.slang` picks those in view in compute, for the scene and each shadow map of the sun, and writes the indirect draws. `foliage.slangh` moves them with the wind in the vertex shaders |
| `Weather` | rain, splashes and snow around the camera, worked out in `weather.slang`'s vertex shader (D-369). `Scene3D::addAbove` makes the map of what's under the open sky; `mesh_pbr.slang` (`weathered`) makes surfaces wet and white. What the weather is, `scene/Weather.h` decides |
| `Decals` | sorts the decals in view into cells, as lights are, and copies their materials' pictures into a texture array (D-360). `mesh_pbr.slang` puts them on a surface before it lights it |
| `Mist` | before the scene, when Sky and Fog has light in the fog: how much the sun and the lamps light each box of the view, in compute, then added up from the camera on (D-359). `mesh_pbr.slang` and `sky.slang` look up what's before them |
| `Scene2D` | sprites with the water, haze (`Haze2D`) and light beams between them (D-356), and the 2D grid, after `Lights2D` and the reflections of `Water2D` |
| `Bloom`, `Output` (`Post.h`) | what follows either scene: the halo, then the curve and sRGB into the target |
| `Sprites` | draws sprites and tile chunks for the others, and adds the game's UI |
| `Context` | not a pass: the buffers, layouts, samplers and pipelines they share |

### The 2D frame (D-088)

`render2D` draws sprites, tiles and particles in one sorted, batched list (a batch shares texture, filter and
blend; alpha and additive have their own pipelines). The order is the sorting layer, the order in it, then Y in a layer
sorted by Y (`scene::drawOrder`, D-214).

1. **Light buffer** (only when the view is lit: a non-white ambient or any Light 2D): half resolution,
   RGBA16F, cleared to the ambient color; each light is a quad added into it (`light2d.slang`). When a sprite has a
   normal map, a **normal pass** first draws every sprite's direction (or "none") into an RGBA8 buffer, and the light
   buffer is full size and turns each light by it (D-278).
2. **Sprite pass** into RGBA16F: each fragment multiplies by the light buffer, mixed toward 1 by the sprite's
   emissive value. Unlit views sample a 1×1 white texture.
3. **Bloom** (only with strength above 0): the part above white goes down a five-level chain, back up it, and
   is added onto the scene (`bloom.slang`).
4. The editor grid, then the sRGB encode into the target (no tone curve, so colors up to white are as authored).

Particles are simulated on the CPU by `Scene::update` (`engine/scene/Particles.h`) and appended to the sprite
list by `buildRenderWorld`.

Player (`runtime/main.cpp`): opens the project's start scene, runs scripts, physics and audio every frame,
and renders through the scene's 2D game camera (else its perspective camera) straight into the swapchain.

### Editor structure

* `EditorApp`: owns the platform window, device, renderers, caches (textures, models), audio, the scene, the
  Play-mode systems (physics, scripts) and the panels. Split across `EditorApp.cpp` (frame, rendering,
  Play mode), `TopBar.cpp` (top bar, layouts, panel toggles), `EditorMenus.cpp` (the menu model shared by the
  macOS menu bar and the in-window menus), `SceneFiles.cpp` (New / Open / Save), `AssetOps.cpp` (asset
  file operations), `ProjectHub.cpp`, `CommandPalette.cpp`, `Preferences.cpp`, `ProjectSettings.cpp`,
  `CSharpScripts.cpp` and `CppModules.cpp` (background builds, loads and hot reloads of game code),
  `ScriptTemplates.cpp` (Create > Script), `Debugging.cpp` (Attach Debugger, Wait for Debugger, Open C#
  Project) and `ProjectManifest.cpp` (`Library/ayana-manifest.json`).
* `EventBus` (`engine/core`): typed, main-thread events; background builds post `ScriptReloadEvent`s that the
  status bar and the Console show (D-051).
* `Preferences`: the per-user settings (`editor-settings.txt`), applied through `Theme` and the ImGui backend
  (interface scale).
* `EditorContext`: the state panels share (scene, selection, cameras, viewports, callbacks into the app).
* `EditorCommands`: every scene edit and the undo history: named steps (grouped with `beginStep` / `endStep`) that hold scene deltas and file changes (asset operations, prefab files, project settings; D-052).
* `Layouts`: dock layouts as a small tree format, built-in presets, the user's saved layouts.
* Panels (`editor/panels`): Hierarchy, Scene (+ `SceneViewTools.cpp`: picking, gizmos, the Rect tool, drops),
  Game, Inspector (+ `InspectorFields.cpp`: fields generated from reflection), Assets, Tile Palette, Console,
  Timeline (its preview is `app/TimelinePreview`: the scene is changed only while the views are drawn, D-365),
  History and Assist (it draws an `assist::AssistSession`, owned by `app/Assist.cpp`, one per open project:
  the conversation, tool lines and Proposal cards; Accept applies through EditorCommands, M3-B1, D-195). Assist also
  shows agents' Proposal cards (below).
* Ayana MCP (`Agents.cpp`, docs/AI-AGENTS.md): when Project Settings > AI is on, `McpServer` listens on
  127.0.0.1 and writes `Library/mcp.json`. Sockets are read and written on background threads; `poll()` hands
  the messages to `AgentHost` on the main thread every frame. Read tools answer from the editor's state; `propose`
  is checked on a copy of the scene, then waits as a card; Accept runs it through `EditorCommands` (`AssistApply`)
  as one named undo step. Run tools (play, stop, screenshot, playtest) act directly (D-168).
* Ayana Assist (`Assist.cpp`, docs/AI-ASSIST.md, M3-B1): one `AssistSession` per open project, built from
  Preferences > AI (the provider, model and effort), the key (`assist::findApiKey`: the OS's store, else the
  environment) and the project's consent in `Library/ai.ayana`. Without a key or consent there's no session, and the
  panel says what's missing. The session sends the conversation, the fixed system prompt and B0's tools to the
  provider. It runs read tools at once, run tools through `runAgentTool` (as for agents), and `propose` as a card
  that Accept applies through `AssistApply`. Each provider turns that request into its API's JSON and its streamed
  reply (`HttpStream` + `SseParser`) into `ProviderEvent`s, polled on the main thread. A provider's own record of a
  reply (OpenAI's encrypted reasoning, Claude's signed thinking blocks) goes back unchanged on the next round
  (`Turn::raw`). The history only grows (D-200), so prompt caches and thinking stay valid (D-196, D-202).

```
  agent ──stdio── ayana-mcp ──127.0.0.1 + token── McpServer ── poll() ── McpSession ── AgentHost ──► read tools
                                                  (threads)    (main thread)                   ├──► cards in Assist ──► EditorCommands
                                                                                               └──► play / stop / screenshot / playtest
```

```
  Assist panel ── AssistSession ──► IAIProvider ── HttpStream (background thread) ──► OpenAI / Anthropic (HTTPS, your key)
   (main thread)    │    ▲            (Mock: no network)     │ SseParser
                    │    └────────── ProviderEvents ◄────────┘ (text, tool calls, done / error)
                    ├──► read tools ─ run tools (runAgentTool) ─ propose ──► card ──► Accept ──► EditorCommands
                    └── turns (append-only, with each provider's raw record)
```

## Scripting languages and the C ABI (M3)

```
                    reflection manifest (tools/reflect → ayana-manifest.json, D-053)
                                         │  tools/bindgen (D-054)
        ┌───────────────────┬────────────┴───────┬──────────────────────┬───────────────────────┐
   Lua bindings        C ABI: AyanaApi       C#: Ayana.Engine.g.cs   C++: ayana/module/Api.g.h   Luau types,
   (LuaApi.g.cpp)      (ayana_api.h)         (delegate* unmanaged)   (module SDK)                docs/api/csharp.md
        │                  │  ▲                       │                       │
   ScriptSystem ──────────►│  └──────── calls ────────┴───────────────────────┘
   (Luau VM; owns the       │
    frame order)      BehaviourRuntime (ayana_* protocol, D-060) ── one per language:
                        • C#: hostfxr + Ayana.Runtime (JIT, collectible AssemblyLoadContext) or a NativeAOT library
                        • C++: NativeModule (a CMake-built shared library, loaded under a unique name)
```

* **One API, three languages.** `engine/scripting/include/ayana/scripting/Api.h` declares every script API
  function once (`AYANA_FUNCTION` on an `api::Context`). The generator turns it and the reflected components
  into the Lua bindings, the C ABI table and its C# and C++ wrappers. Game code links no engine library: it gets
  the `AyanaApi` table when it initializes.
* **One scheduler** (D-096). An object's scripts are the ordered entries of its `Scripts` component (D-095).
  `ScriptSystem` decides which of them exist and calls them all in one order, whatever the language. It runs
  the Lua ones itself; `BehaviourRuntime` plugs C# and C++ in as backends, which take script handles
  (neighbouring scripts of a language in one call). So every language sees the same frame order, destroy
  queue and physics callbacks. Script instances live in their runtime, not in ECS pools.
* **Builds and hot reload** run in the editor's background threads: `dotnet build` for C# (D-057, D-058),
  CMake for C++ (D-061). The main thread only swaps the code and moves the instances' fields across.
* **The player** loads the same code: the C# game through hostfxr, or a NativeAOT library with no .NET installed
  (D-059); the C++ module from `Library/Modules`. `--headless` runs a deterministic playtest (D-055), `--server` the game
  for others to join (D-401).
* **Tools** read the project manifest the editor writes at every load and reload
  (`<project>/Library/ayana-manifest.json`: the engine manifest plus the game code's classes).

## RHI design

The RHI follows the explicit APIs (D3D12 / Vulkan / Metal 3):

* **Handles, not pointers.** `BufferHandle`, `TextureHandle`, `PipelineHandle`, … are 32-bit index +
  generation pairs (`rhi/Types.h`). Backends store objects in a `HandlePool`. A stale handle is detected
  rather than causing a crash.
* **Rays** (`DeviceInfo::rayQueries`, D-385): `createAcceleration` makes a mesh's structure or a scene's, `buildAccelerations` and `buildInstances` fill them on the GPU, and a shader asks them through a binding of type `Acceleration`. A device without them ignores the calls.
* **Textures** are 2D, arrays or cubes (`TextureDesc::type`), with mip levels. A render pass or a copy works on one level of
  one layer (`mip`, `layer`). Initial data holds every level of layer 0, then of layer 1, and so on.
* **Command lists** record render passes, pipeline/descriptor binding, draws, copies and barriers.
* **Descriptor sets** are created from layouts. `UniformBufferDynamic` bindings take per-draw offsets,
  which the renderer uses for its per-frame uniform ring.
* **Explicit barriers** (`CommandList::barrier`) declare state transitions. The Metal backend records them as
  no-ops because Metal tracks hazards itself; Vulkan and Direct3D 12 translate them.
* **Frames in flight:** `kMaxFramesInFlight = 3`. Destruction is deferred per frame slot.
* **Native interop:** `Device::nativeDevice()`, `nativeTexture()` and `CommandList::native()` expose backend
  objects for code that has to be backend-specific (the ImGui renderer).

### Binding model and shaders

Shaders are written in Slang (`shaders/*.slang`). `ayana_add_shaders()` (in `cmake/Shaders.cmake`) compiles each
module at build time and embeds the output in a generated header (`<ayana/shaders/NAME.h>`): Metal Shading
Language, which the Metal backend compiles at load time, SPIR-V for Vulkan, and DXIL for Direct3D 12 (on Windows, with
Microsoft's DXC, D-387). `shaders::NAME::codes()` has them all, and `rhi::shaderDesc()` takes the one a device reads. The accessors ask
`ayana::shaders::code()` (core `ShaderCode.h`) first: an editor built from source compiles a saved shader again with
`slangc` and replaces its code there, then each `Renderer` makes its passes again (`editor/app/ShaderReload`, D-277).

A project's own `.shader` files (D-354) are compiled while the editor runs: `render::wrapShader` puts one into `sprite.slang` or
`mesh_pbr.slang` with `shaders/custom*.slangh`, `scripting::compileShader` runs `slangc`, and `render::ShaderCache` keeps the
result in the import cache. Packaging puts the compiled code in the game, which has no compiler. The engine's styles (`shaders/styles/`, `render::styles()`, D-355) go the same way, from text built into the engine.

Convention: shaders declare resources in `(set, binding)` order with `[[vk::binding(b, s)]]`. Slang then numbers
Metal resources per kind (buffers, textures, samplers) in that order, and the Metal backend derives the same
numbers from the pipeline's descriptor set layouts. Vertex buffers use the top of the Metal buffer table
(`30 - slot`). Direct3D 12 counts its registers (`b`, `t`, `u`, `s`) in the same order, so a layout says which of its buffers the
shader writes: `DescriptorBinding::writes`, for a `RWStructuredBuffer`. `SV_VulkanInstanceID` and `SV_VulkanVertexID` count from the
draw's first instance and vertex on every backend.

Conventions shared by all backends: right-handed world, column vectors (`M * v`), column-major matrices,
reverse-Z depth (clear to 0, `GREATER` test), clip-space z in [0, 1].

## Adding an RHI backend

`engine/rhi/metal`, `engine/rhi/vulkan` and `engine/rhi/d3d12` are complete references. For a new one, `foo`:

1. Create `engine/rhi/foo/CMakeLists.txt`:
   ```cmake
   add_library(ayana_rhi_foo STATIC FooDevice.cpp)
   target_link_libraries(ayana_rhi_foo PUBLIC ayana::rhi)
   ayana_set_warnings(ayana_rhi_foo)
   ayana_register_rhi_backend(ayana_rhi_foo)
   ```
2. Implement `rhi::Device`, `rhi::CommandList` and `rhi::Swapchain`.
3. Export the registration function. Its name is derived from the target name:
   ```cpp
   extern "C" void ayana_register_ayana_rhi_foo() {
       ayana::rhi::registerBackend({"foo", ayana::rhi::Backend::Foo,
                                    ayana::platform::SurfaceKind::Win32Window, &createFooDevice});
   }
   ```
4. Add its folder in `engine/rhi/CMakeLists.txt` behind the right platform check. If it reads another kind of shader, add that to
   `ayana_add_shaders()`, `ShaderCodes`, `rhi::shaderDesc()`, `scripting::compileShader()` (a project's own shaders) and
   `packaging::Package`. The editor needs nothing: Dear ImGui is drawn through the RHI.
5. Teach the platform layer to provide the native surface (`platform::SurfaceKind`) for that backend if it's new.
6. Add a group to the GPU tests in `tests/CMakeLists.txt` (`ayana_gpu_group`). They're what says that a backend is complete.

`ayana_link_backends(<exe>)` links every registered backend into an executable and generates
`ayana::registerAllBackends()`, which calls each registration function. No static-initializer tricks are needed.
At runtime `rhi::findBackend(name)` picks a backend (the first registered one by default). When that one can't start and wasn't asked for
by name, `rhi::createDeviceOrAnother()` tries the others.

## Private console modules

Console SDKs are under NDA, so console code never lives in this repository. Extension points:

* **Out-of-tree modules:** configure with `-DAYANA_EXTERNAL_MODULES=/path/to/ayana-console-x`. Each directory is
  added with `add_subdirectory()` after the engine. There it can:
  * add an RHI backend (`ayana_register_rhi_backend(...)`) and/or a platform backend
    (`ayana_register_platform(...)`), exactly as above;
  * add `platform::SurfaceKind::Custom` surfaces and its own toolchain/preset files;
  * add shader targets by wrapping `ayana_add_shaders()` (the public CMake API) with its own compiler.
* **Toolchains and presets:** a private repo ships its own `CMakeUserPresets.json` / toolchain file that
  includes the public presets.
* **Nothing in this repository refers to console SDK names or APIs.** The public interfaces (`Platform`,
  `rhi::Device`, the registries) are the whole contract.

## Threading

* The main thread owns the platform, the device and the UI.
* `JobSystem` (core) is a fixed pool of `hardware_concurrency - 1` workers with a shared queue.
  `wait()` and `parallelFor()` run queued jobs while waiting, so nested parallelism cannot deadlock.
* `Logger` is thread-safe. The editor Console reads the `LogRingBuffer` with `copySince(sequence)`.

## Profiling

`ayana/core/Profile.h` defines `AYANA_PROFILE_FRAME/SCOPE/FUNCTION`. The named scopes feed the
editor's Profiler panel (`core/Profiler.h`, D-208), which also shows the GPU's render passes (`rhi::Device::gpuTimes`)
and memory (`rhi::Device::memory`). With `-DAYANA_ENABLE_TRACY=ON`, which fetches Tracy and links its client, they go to
Tracy too.
