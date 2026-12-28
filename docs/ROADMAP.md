# Roadmap

> The milestones as they were first planned, kept for their details. What the engine has today, and what is still to be built, is in
> [FEATURES.md](../FEATURES.md).

Each milestone ends with a runnable build, passing tests, and updated docs. Order: M0, M1, M2, M3, M3-B (B0 first), M4, M5, M6.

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

## M2: Editor v1: undo, serialization, ECS, Vulkan ✅

Summary, verification and known limitations: [milestones/M2.md](milestones/M2.md). Plan: D-028. Readiness for M3 / M3-B: [milestones/M3-readiness-audit.md](milestones/M3-readiness-audit.md).

* **Vulkan backend** (Linux/Steam Deck, Windows; MoltenVK on macOS for development) and SPIR-V output from
  `ayana_add_shaders()`. The editor and player build and run on Linux and Windows, with CI on all three
  platforms (D-029, D-030). ✅
* Dear ImGui drawn through the RHI (replaces the per-backend ImGui glue). ✅
* ECS (`engine/ecs`, D-031) with code-generated reflection (`tools/reflect` + `engine/reflect`, D-032). The scene
  runs on it (D-033), scene files are written through it (D-034), and the Inspector and Lua bindings are
  generated from it, with script properties (D-035). ✅
* Scene serialization v2 (reflection-driven text, entity and asset Guids, `.meta` sidecars, v1 still loads;
  D-034). Prefabs (D-037). Project files and the Project Hub (mockup 02, D-038). ✅
* Undo/redo as a stack of named scene deltas, multi-selection, Undo History panel, keeping Play mode changes
  (D-036). ✅
* Command palette (mockup 03, D-039), full menus with shortcuts (mockup 04), Preferences with a Dark Gray theme,
  accent presets, interface scale and density (mockup 08, D-040). ✅
* Collision layers and Project Settings (D-041), Focus Mode / Fullscreen Panel, Play From Camera, Rect tool,
  LIVE value outlines (mockup 06), model thumbnails, restyled dialogs (D-042). ✅
* Moved on: the Profiler panel and the rest of mockup 06's Play mode UI (M6).

## M3: C# and C++ hot reload ✅

Summary, verification and known limitations: [milestones/M3.md](milestones/M3.md). Plan: D-049.

* C# scripting by hosting .NET through **hostfxr** on desktop (D-056–D-058). **NativeAOT** for the player,
  verified on macOS and Linux; console and iOS packaging is M5 (D-059). ✅
* C++ gameplay modules as hot-reloadable shared libraries (D-060, D-061). ✅
* A **binding generator**: the C#, Lua and C++ bindings come from one reflection manifest (D-053, D-054). ✅
* A **2D platformer template** written in C#, next to the Lua Sandbox template (D-063). ✅
* Script debugging hooks: Attach Debugger and Wait for Debugger (D-064). ✅

### M3-B readiness requirements

M3 is done only when these hold too, because M3-B builds on them (D-048). **All seven hold** at the end of M3;
[milestones/M3.md](milestones/M3.md#m3-b-readiness) maps each to its implementation and test.

* ✅ **a. One reflection manifest.** One machine-readable reflection manifest (JSON), regenerated at build time
  and at every hot reload. It lists types, fields, attributes (`[Expose]`, later `[Replicated]`), functions
  and doc comments. The C#, Lua and C++ bindings are generated from it, and so will be M3-B's AI tools,
  language server type definitions and Flow nodes.
* ✅ **b. Generated API stubs as build outputs:** Luau type definitions, C# stubs and C++ headers.
* ✅ **c. Every editor change goes through the command / undo system**, including edits to script components.
  Several edits can also be grouped into one named undo step.
* ✅ **d. A headless playtest mode** in `ayana-player`: `--headless --scene X --max-seconds N --report json`.
  It is deterministic (a fixed timestep and a seeded random generator) and time-limited, and its report holds
  the console output and the values of variables the caller asked for.
* ✅ **e. Structured errors.** Compiler and hot-reload errors are records (file, line, column, severity, code,
  message). The Console shows them, and clicking one opens its location.
* ✅ **f. Hot-reload status events** (Compiling / Reloaded in N ms / Failed), published on an editor event bus.
* ✅ **g. Script assets are plain text files with stable GUIDs** (`.meta` sidecars, D-034), in every scripting
  language.

## Between M3 and M3-B: 2D effects (D-088) ✅

Done early, for the default sample: 2D point lights with an ambient color, additive and emissive sprites, bloom
and CPU particles. Plan: [samples/emberwood-visuals-plan.md](samples/emberwood-visuals-plan.md).

## M3-B: AI-assisted creation (editor only)

Between M3 and M4. Everything in M3-B is editor-only: none of it is linked into `ayana-player` or shipped
in games (D-043). The AI never changes anything silently. Every change it makes is a Proposal, which you
preview, then accept or reject, and which applies as one undo step (D-044).

### M3-B0: Ayana MCP ✅

Outside AI agents (Claude Code, Codex, Grok, ...) work in the open editor through an MCP server: they read the
project and send Proposals, which you accept as one undo step each. They connect through the `ayana-mcp` relay;
the server is off until you turn it on for a project (D-163 to D-168). Plan:
[milestones/M3-B0-mcp-plan.md](milestones/M3-B0-mcp-plan.md); how to use it: [AI-AGENTS.md](AI-AGENTS.md).

**Status:** done ✅ (steps 1 to 8; the owner ran the "done when" with Claude Code, 2026-12-15).

**Done when:** with Claude Code connected, "create a cube called Crate at (2,0,0)" shows a card from Claude Code.
Accept creates the Crate, one Ctrl+Z removes it, and the agent runs a headless playtest and reads its report.

### M3-B1: Ayana Assist ✅

An Assist panel that turns requests into Proposals. It works through an `IAIProvider` with three providers:
a cloud provider (your own API key, kept in the OS keychain), a local one (later) and a mock (D-046). Project
data is sent only after you opt in (D-046). The tools the AI can call come from the reflection manifest.
Providers: OpenAI (the default) and Anthropic. Plan: [milestones/M3-B1-assist-plan.md](milestones/M3-B1-assist-plan.md)
(D-195 to D-202); how to use it: [AI-ASSIST.md](AI-ASSIST.md).

**Status:** done ✅ (steps 1 to 8, 2026-12-15; the owner closed it). The mock's "done when" runs in CI
(`--debug-assist`). The hand test with a real Anthropic key is still to come, when the owner has one.

**Done when:** in the Assist panel, using the MockProvider, "create a cube called Crate at (2,0,0)"
produces a proposal card. Accept applies it, and a single Ctrl+Z undoes it. By hand, the same request with a real
key does the same with OpenAI and with Anthropic.

### M3-B2: Engine-aware code editor

A lightweight code editor docked in the editor. It has highlighting and diagnostics for Luau, C# and C++,
completion from the generated stubs, structured errors (readiness item e), and AI actions such as "Fix with
AI" that produce a diff Proposal. Heavy C# / C++ debugging stays in external IDEs (D-047).

**Done when:** you open `PlayerController.cs`, see highlighting and a squiggle under an unknown name, and use
"Fix with AI" (mock). You accept the diff, save, and see the change hot-reload in a running game.

### M3-B3: Ayana Flow

No-code visual scripting. Flow graphs compile to readable Luau with a source map, and no Flow interpreter
ships (D-045). You can edit a graph by hand, or the AI can edit it through Proposals. Nodes come from the
reflection manifest.

**Done when:** you build CoinPickup both by hand and through the Assist panel, see the generated Luau in a
split view, press Play, and watch the wires pulse as the graph runs.

## M3-G: Gameplay scripting (Lua, C# and C++) ✅

What a whole game needs from scripts, in all three languages alike (D-169 to D-174). It runs right after M3-B0,
then M3-B1 (the owner's order, 2026-12-14). Plan:
[milestones/M3-G-gameplay-scripting-plan.md](milestones/M3-G-gameplay-scripting-plan.md).

* **G1, foundations:** time scale and pause, quit, timers, custom events, waiting (`wait` in Lua, `await` in C#).
* **G2, a whole game:** scene loading (single, additive, in the background, objects that survive), prefabs by
  path, save data.
* **G3, input:** every key, mouse, gamepads and rumble; named actions and rebinding.
* **G4, feel:** camera helpers and shake, tweens, music and volume groups, debug drawing.
* **G5, systems:** complete 2D physics (forces, joints, shape casts), tilemap editing, 2D pathfinding, sprite
  animation clips and states, game settings and localization.

**Done when:** a three-level game with a menu, saving, a pause menu, rebinding, music and mouse aiming is written
in Lua, C# and C++, and the three headless playtests give identical reports.

## M4: 3D

The [engine audit](ENGINE_AUDIT.md) lists what 3D needs first; [TODO.md](../TODO.md) has the tasks in order. Its Milestones 2 and
3 did this work, and Milestone 6 the D3D12 backend. TODO.md's own Milestone 4 is the WOW features (D-275).

* Clustered forward PBR: many lights, image-based lighting, shadows (cascaded + local), post stack.
* glTF meshes, materials, textures with mips/compression, skinned animation, and animation blending
  (the Animation window).
* 3D physics with **Jolt Physics**: character controller, colliders in the Inspector.
* **Game UI** (proposed here, early in M4): canvas, text, images, buttons, layout; replaces the sprite-based HUD
  of the M1 sample.
* D3D12 backend; DXIL output from Slang. ✅ (D-381)

## M5: Console ports and packaging

* Private console modules (PS5, Xbox Series, Switch 2) in separate repos through `AYANA_EXTERNAL_MODULES`.
* Build & Platforms dialog (mockup 07), cooking/packaging per target, device deploy ("Build & Run").
* iOS/Android and the Web target (WebGPU backend, WGSL output).

## M6: Polish

* Profiler window (CPU/GPU timelines, frame history, mockup 06), memory tracking. A first version is done (D-208).
* Accessibility (keyboard navigation everywhere, focus rings, reduced motion), UI scale and density settings.
* Performance passes (job-system work stealing, bindless resources, GPU-driven rendering).
* Documentation site, sample projects, templates.
