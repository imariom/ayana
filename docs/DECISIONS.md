# Decisions

Each entry records a choice made where the brief left room, why it was made, and what would change it.

## D-001 Dependencies through CPM.cmake, not vcpkg (2026-11-27)

**Choice:** CPM.cmake v0.43.2, vendored as `cmake/CPM.cmake`. Every dependency is pinned in
`cmake/Dependencies.cmake` to a tag, a commit or a URL with a SHA256.

**Why:**
* The build needs no extra tool: `cmake --preset …` is enough, on every platform and in CI.
* Some dependencies don't fit a package manager well: Dear ImGui's *docking* release tags, Apple's metal-cpp zip,
  and prebuilt Slang compiler archives (a build tool, per host). CPM handles all of them the same way.
* Pins sit next to the build code, so updating a dependency is a one-line diff.
* Private console repos can add their own packages with the same mechanism.

`CPM_SOURCE_CACHE` is set to `.cache/cpm` in the presets, so clean rebuilds don't download again.

**Would change if:** the number of heavy, compiled dependencies grows (for example LLVM or ICU), where binary
caching in vcpkg pays off.

## D-002 Metal backend compiles MSL at load time (2026-11-27)

The Xcode install here has no offline Metal compiler (`xcodebuild -downloadComponent MetalToolchain`), and
CI runners may not have it either. `ayana_add_shaders()` therefore embeds Slang's MSL output, and the Metal
backend compiles it with `newLibrary(source:)` at startup (tens of milliseconds for the built-in shaders).
`rhi::ShaderCodeFormat::MetalLibrary` is already supported, so switching to precompiled `.metallib`s only
changes the build step.

## D-003 Licenses: OFL fonts and ISC icons accepted for assets (2026-11-27, approved by the project owner)

Code dependencies must be MIT, BSD, zlib or Apache-2.0. Agreed exceptions:
* SIL OFL 1.1 for the font files required by `docs/design/STYLE.md` (Inter, JetBrains Mono, Space Grotesk).
  They are vendored in `editor/assets/fonts/` with their license texts and embedded in the editor binary.
* SIL OFL 1.1 for **Inter as the default game font** (D-100): new projects and shipped games may carry it, always
  with `Inter-OFL.txt` beside it.
* ISC (equivalent to MIT) for the Lucide icon font.
* Apache-2.0 WITH LLVM-exception for the Slang compiler, which is only a build tool.

## D-004 `std::format` instead of fmt (2026-11-27)

Apple clang 21, recent GCC and MSVC ship `std::format`, so the logger uses it and fmt is not needed.

## D-005 Editor chrome drawn on top of Dear ImGui docking (2026-11-27)

The mockups use floating rounded panel cards with 40 pt headers, 34 pt tabs (grip, type icon, title, ×) and 8 pt
gaps. Dear ImGui docking can't style tabs per item. So:
* ImGui still owns the docking behavior: dragging tabs, drop targets, splitters, closing.
* ImGui's tab and title colors are transparent, and each window's label is blank padding of the right width.
* `editor/app/DockChrome.cpp` reads the dock-node geometry after `DockSpace()` and draws the cards, headers,
  tabs and header actions into the background draw list.
* `DockingSeparatorSize = 8` gives the gaps between cards.

Floating dock nodes get the same chrome, drawn into their host window. Undocked single windows get a tab-style
title drawn after `Begin()`.

## D-006 macOS: integrated title bar and native menu bar, like VS Code (2026-11-27, revised)

On macOS the editor window uses a full-size content view under a transparent title bar. The traffic-light
buttons are re-centered in the 52 pt title row, which shows the centered search and the project name and
avatar. There is no logo, and the menus live in the system menu bar. Elsewhere the title row keeps the
mockup's logo and in-window menus.

* **One menu model** (`platform::MenuItem`, built in `editor/app/EditorMenus.cpp`). On macOS it becomes an
  `NSMenu` (`Platform::setNativeMenuBar`): the "Ayana" app menu (About, Settings…, Hide, Quit) plus File, Edit,
  Assets, Create, View, Run, Build, Window (with the standard Minimize/Zoom and the window list) and Help.
  Enabled/checked state is validated live from the model. On other platforms ImGui draws the same model and
  dispatches its shortcuts. `Mod` means Cmd on macOS and Ctrl elsewhere. Single-key shortcuts (F, G, 2) are
  disabled while a text field has focus.
* **Title-bar events:** AppKit consumes mouse events in the title-bar band before they reach the content view.
  `SdlCocoa.mm` hooks `-sendEvent:` on SDL's window class and handles that band itself:
  * events over the editor's controls (search, avatar, in-window menus) go to the content view;
  * a press on empty space starts `performWindowDragWithEvent:`;
  * a double-click follows the user's "double-click a window's title bar" setting;
  * the traffic lights keep their native handling.

  The editor reports the drag area and its controls every frame (`Window::setTitleBarDragRegion`).
* **App name:** an Info.plist is embedded in the executable (`__TEXT,__info_plist`), so the plain
  `ayana-editor` binary shows "Ayana" in the menu bar without an .app bundle.
* Debug flags for checking this without screen recording: `--debug-click-search` (posts a real click on the
  title-bar search field and logs whether it arrived), `--debug-chrome <png>` (snapshots the native frame)
  and `--no-native-menus` (shows the in-window fallback on macOS).

## D-007 UI sizes are points; HiDPI via framebuffer scale (2026-11-27)

STYLE.md pixel values are treated as logical points. The window is created with SDL's high-pixel-density
flag; Dear ImGui (1.92+) rasterizes fonts at the framebuffer scale, and the Scene viewport allocates its
render target in physical pixels (`points × DisplayFramebufferScale`), so everything is sharp on Retina.

## D-008 Where the mockup and STYLE.md differ (2026-11-27)

* In the light mockups, selected rows show near-white text on `#ECEAFB`. STYLE.md specifies `#17171B` text on
  `bg.selected` in light mode, so the editor follows STYLE.md.
* The mockup content is illustrative. In M0:
  * The toolbar target reads "macOS · Metal", the real backend.
  * Hierarchy, Inspector and Console show the real scene and log.
  * Play / Pause / Step and Build & Run are present and log which milestone delivers them.
  * Game, Animation and Profiler are placeholder tabs.
* `icon.grip` has no light value in STYLE.md. The dark value (`#80808C`) is used in both themes.
* Menus: on macOS they are native, so their look comes from the OS. The in-window fallback uses
  `menu.highlight`; Dear ImGui keeps the text color on hover, which makes the light theme's black highlight
  low-contrast. Custom menu rows are tracked for M2.

## D-009 One RHI device API with runtime backend selection (2026-11-27)

`rhi::Device` is an abstract interface chosen at runtime through a registry, rather than a compile-time
alias. Windows will ship D3D12 and Vulkan in one binary, and a virtual call per command is negligible next to
driver cost. Resource objects are handles, so the virtual boundary is only at the device and command-list level.

## D-010 Scene is a placeholder (2026-11-27)

`engine/scene` is a flat entity list with fixed optional components. It exists to drive the renderer and editor
in M0. The ECS with generated reflection (M2) replaces it. The `RenderWorld` boundary keeps that change away
from the renderer.

## D-011 Presets use Ninja; Windows uses MSVC (`cl`) (2026-11-27)

The brief asks for Ninja. On Windows the presets select `cl` and expect a Developer Command Prompt (CI uses
`ilammy/msvc-dev-cmd`). A `clang-cl` variant can be added when needed.

## D-012 Warning level (2026-11-27)

Our own targets build with `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast
-Wnon-virtual-dtor -Wcast-align -Wnull-dereference -Wformat=2 -Wimplicit-fallthrough` (`/W4 /permissive-` on MSVC).
`-Werror` is on in CI (`AYANA_WARNINGS_AS_ERRORS=ON`). Third-party code is compiled with warnings off and
included as `SYSTEM`.
`-Wdouble-promotion` was dropped because Metal's API takes doubles (clear colors, viewports). Apple's
"duplicate libraries" linker warning is silenced because CMake repeats static libraries on purpose.

## D-013 Editor polish against mockup 01 (2026-11-27)

* **Tabs:** each tab's blank ImGui label is resized per state. Selected tabs show grip + icon + semibold title + ×;
  inactive tabs show icon + title. The × is drawn by the editor over ImGui's hit area (always on the active tab,
  on hover otherwise). The Scene group has a "+" that reopens closed panels. Shared numbers live in
  `editor/app/TabLayout.h`.
* **Inspector numbers** are left-aligned like the mockup (`ui::dragFloat` hides ImGui's centered text and draws
  its own, except while typing).
* **Move gizmo:** drawn on the selected object for the Select/Move tools. Dragging an arrow moves the object
  along that world axis.
* **Asset thumbnails** are rendered once at startup with a second `Renderer` (cube, sphere, material preview).
* **Status bar Git** information comes from `git status --porcelain -b`, polled every 5 s on a background thread.

## D-014 Denser UI, radii capped at 6 pt (2026-11-27, requested by the project owner)

The owner asked for corner radii of at most 6 pt and slightly smaller fonts, icons and padding.
`docs/design/STYLE.md` was updated to these values on 2026-11-28, so it matches `editor/app/Theme.h`
(`ThemeMetrics`) again. The old and new values:

| | STYLE.md | Now |
|---|---|---|
| Radii | panels 10, tabs 8, buttons/inputs 6–8, menus 10, dialogs/pills 14 | panels/tabs/buttons/menus/dialogs 6, inputs 5, chips 4, small 3 |
| Fonts | UI 13.5, menus 14, captions 12, mono 12.5, headings 22 | 12.5 / 13 / 11 / 11.5 / 20 |
| Icons | 16 | 14 |
| Heights | title 52, toolbar 54 (38 controls), status 34, header 40, tab 34, row 29, input 28–32 | 46, 48 (34), 30, 36, 30, 26, 27 (fields 30) |
| Gaps | panel gap 8, window padding 8 | 6, 6 |

Prominent sizes that used to be literals in panel code are now tokens too: `fieldHeight`, `checkboxSize`,
`avatarSize`, `logoSize`, `assetTile`, the toolbar widths and `radiusSmall`.

## D-015 Panel minimum and maximum sizes (2026-11-28, requested by the project owner)

Dear ImGui docking has one global minimum (`WindowMinSize`) and no maximum, so panels could be dragged to any
size. Each panel now declares `Panel::sizeLimits()` in points:

| Panel | Min (w × h) | Max (w × h) | Why |
|---|---|---|---|
| Hierarchy | 200 × 140 | 520 × ∞ | Names stay readable; wider than ~520 only wastes viewport space |
| Inspector | 310 × 200 | 600 × ∞ | Label column + three X/Y/Z fields need ~310 |
| Scene / Game / Animation | 360 × 260 | ∞ | The viewport takes all spare space; 260 keeps the tool strip clear of the camera hint |
| Assets | 340 × 150 | ∞ × 640 | Folder column + at least one tile row |
| Console / Profiler | 300 × 150 | ∞ × 640 | Filter chips on one line; the bottom row never squeezes the viewport |

`editor/app/DockConstraints.cpp` enforces these every frame, before `DockSpace()`:
* A node's limits combine its tabs (largest minimum, smallest maximum). Along a split the limits add up;
  across it they intersect.
* A split outside its range is locked to the nearest valid size (`WantLockSizeOnce`). The side holding the
  viewport (the dockspace's central node) absorbs the difference and is never capped.
* Floating panels use `SetNextWindowSizeConstraints`, and floating dock nodes get the same split rules.
* The OS window's minimum size follows the dock tree's minimum (and at least 980 × 560 for the toolbar).

`--debug-dock-sizes` forces extreme sizes at frame 10 and logs every panel's final size against its limits.

## D-016 Local patch to Dear ImGui: splitter limits (2026-11-28, requested by the project owner)

D-015's limits were first enforced one frame after ImGui moved a splitter, so a drag past a limit overshot for
a frame and snapped back. To make the splitter itself stop at the limit, ImGui needs to know the limits
while it processes the drag, and it has no hook for that.

`cmake/patches/imgui-dock-splitter-limits.patch` (applied by CPM's `PATCHES` to the pinned `v1.93.1-docking`)
adds `ImGui::SetDockSplitterLimitsCallback()` and one call in `DockNodeTreeUpdateSplitter()`. Together they let
the editor raise the minimum of each side before `SplitterBehavior()` runs. A minimum on one side is a maximum
for the other, so that one value covers both limits. The patch is 19 lines, marked `[Ayana patch]`, and only
adds code.

* `editor/app/DockConstraints.cpp` installs the callback. The same `splitRange()` feeds both the callback (during
  drags) and the per-frame check (window resizes, saved layouts).
* **Updating ImGui:** bump the tag. If the patch no longer applies, regenerate it against the new source; the
  change is small enough to redo by hand. The callback is process-global (we use one ImGui context).
* Verified with `--debug-drag-splitter`, which queues a 600 pt mouse drag straight into ImGui: the Hierarchy
  follows the mouse one-for-one and stops at exactly 520 pt in the frame the mouse passes it, with no overshoot.

## D-017 M1 scope (2026-11-28, agreed with the project owner)

* **Vulkan moves to M2.** M1 stays focused on 2D, physics and Lua, all testable on this Mac with Metal.
  Testing Vulkan here would need MoltenVK built from source.
* **Minimal Play/Stop in M1.** Scripts and physics need a running game to test. The M0 scene is plain data,
  so Play copies it and Stop restores the copy. The play-mode UI from mockup 06 stays in M2.
* **miniaudio is accepted under MIT-0** (it is dual-licensed Unlicense / MIT-0; both are at least as
  permissive as MIT).
* **New components go on the placeholder scene model** (Sprite, Tilemap, RigidBody2D, Collider2D, LuaScript,
  AudioSource). The ECS with reflection stays in M2.
* **Assets are identified by their path** relative to the project's `Assets/` folder. Stable IDs arrive with
  serialization in M2.
* **Sample art is generated** by `tools/gen_sample_art.py`, so it is MIT like the rest of the repo.

## D-018 2D renderer design (2026-11-28, M1 step 2)

* **Vertex pulling for sprites.** The sprite shader reads each sprite from a `StructuredBuffer` by
  `SV_InstanceID` plus a per-batch base index in a small uniform. It doesn't use instance-rate vertex
  attributes with a base instance, because base-instance semantics differ between APIs (D3D's `SV_InstanceID`
  excludes it, Metal's and Vulkan's include it). One draw call per texture/filter run; sprites are sorted by
  (order, depth) with a stable sort.
* **No tone curve in 2D.** `Renderer::render2D()` resolves with a passthrough (sRGB encode only), so sprite
  colors match the source art exactly. The 3D view keeps ACES; sprites there are world-space quads.
* **Pixel-perfect camera.** `Camera2D` snaps the zoom to integer art-pixel scales and the position to whole
  screen pixels. Wheel zoom keeps the point under the cursor fixed.
* **Bug found while building this:** the Metal backend flushed every dirty descriptor set, including sets the
  current pipeline doesn't declare. A set left bound by an earlier pipeline then landed on slot 0 and
  overwrote the real binding. It surfaced as the final resolve pass sampling the last sprite texture instead
  of the scene. `flushBindings()` now only flushes the pipeline's own sets. `ayana_gpu_tests` (label `gpu`)
  renders known sprites and checks pixels, and fails without the fix.

## D-019 Minimal Play mode (2026-11-28, M1 step 5)

* **Play** copies the whole `scene::Scene` (it is plain data) and starts `PhysicsSystem2D`. **Stop** stops
  physics and assigns the copy back, so every change made while playing is discarded. Scripts (step 6) will
  start and stop at the same points.
* **Pause** freezes physics and behaviours; **Step Frame** advances exactly one fixed physics step
  (1/60 s) and leaves the editor paused. Step while stopped enters Play first, already paused.
* The chrome follows STYLE.md §7 now rather than in M2: amber 2 px frame, title bar and toolbar in
  `play.chrome`, the "Playing / Paused" banner, Play turning into Stop, and LIVE badges in the Hierarchy
  and Inspector headers (`Panel::headerBadge`). "Keep selected changes" needs undo/serialization and
  only logs a message until M2.
* Editing stays enabled while playing, as the banner says it is discarded on Stop.

## D-020 Editing in M1: snapshot undo, picking, gizmos (2026-11-28)

The editor needs real editing before scripting is useful (attaching a script is "add a component" or
a drag and drop), so this lands in M1 rather than M2:

* **Scene model**: stable entity ids through an id → index map; the vector order is the sibling order.
  `destroy`, `setParent` (keeps the world transform, rejects cycles), `duplicate`, `subtree` /
  `instantiate` (clipboard).
* **Undo / redo** (`editor/app/EditorCommands`): the scene is plain data, so a history entry is a full
  scene copy. Each idle frame refreshes a "stable" copy; the first frame of an edit pushes it. Edits are
  ImGui value changes in the Inspector (detected from ImGui's edited flag) or explicit `markEdit()` from
  tools and commands. Holding a widget or the viewport keeps a drag as one step. 100 steps, no history
  in Play mode. The M2 command stack replaces this when the ECS lands (scene copies get expensive with
  large worlds).
* **Commands**: Edit menu (Undo, Redo, Cut, Copy, Paste, Duplicate, Rename F2, Delete, Frame Selected,
  Find in Scene), Create menu, Hierarchy "+" / context menus, File > New Scene (saving waits for
  serialization, M2). On macOS Mod+Z/X/C/V and Delete fall through to text fields while typing.
* **Hierarchy**: double-click / F2 rename, drag and drop (top/bottom quarter = before/after, middle =
  child, scene row = root), texture assets dropped on a row become a child sprite.
* **Scene view**: click picking (2D: topmost sprite / tile / trigger by draw order; 3D: camera and light
  icons, then ray vs. cube / sphere / sprite and tile planes), Move / Rotate / Scale gizmo (Q W E R T,
  Ctrl snaps 0.5 / 15° / 0.1), center handle = free move or uniform scale, dragging a picked 2D object
  moves it, Esc deselects, texture assets dropped on the view become sprites.
* In the 2D view WASD now pans only while RMB / MMB is held (arrows always pan), so W/E/R reach the tools.
* **Inspector**: Add Component, Remove Component (⋮ menu), mesh picker, texture / tileset fields with
  a project asset list and drop targets.
* Not yet: multi-selection, Select All, Undo History window, scene save/load (M2).

## D-021 Luau scripting design (2026-11-28, M1 step 6)

* **Luau 0.748** (MIT), VM + compiler only (`EXCLUDE_FROM_ALL`, the analysis/CLI targets are not built).
  Scripts compile from source at load time; precompiled bytecode for shipping builds comes with cooking (M5).
* **One VM per `ScriptSystem`**, one **sandboxed thread per script instance** (`luaL_sandbox` +
  `luaL_sandboxthread`): engine libraries are read-only and each object's globals are its own, so the same
  file on two objects doesn't share state by accident.
* **API shape**: entities are userdata handles (an entity id), properties via `__index`/`__newindex`
  (`self.position = vec(...)`), positions and velocities as Luau's native `vector`. Snake-case names, as is
  common in Lua. The API is hand-written for M1; M2's reflection generates the component bindings.
* **Errors pause the script** until its file changes (no error spam every frame). Each call has a 1 s
  budget enforced by Luau's interrupt callback.
* **Order per frame**: `on_update` → physics step → trigger/collision callbacks; `destroy()` applies after
  each phase. Spawned objects get physics bodies and start their scripts immediately.
* **Editor**: the Play mode VM is created on Play and dropped on Stop. The Console runs Lua in the Play VM
  while playing, otherwise in an edit-mode VM bound to the edit scene (no physics; each command is one
  undo step). In Play mode the editor's tool keys and 2D keyboard panning are off: keys belong to the game.
* `PhysicsSystem2D` now tracks bodies per entity (for spawn/destroy, `syncTransform`, raycast hits on
  tilemaps report the tilemap entity).

## D-022 Audio on miniaudio (2026-11-28, M1 step 7)

* **miniaudio 0.11.26**, used under its MIT No Attribution alternative (approved). Built from
  `miniaudio.c` inside `engine/audio` with `MA_NO_ENCODING`, `MA_NO_GENERATION` and
  `MA_NO_RUNTIME_LINKING` (the OS audio frameworks are linked directly).
* `audio::AudioEngine` wraps `ma_engine`: voices are handles (`Voice{id}`, stale handles are no-ops),
  max 64 (the oldest one-shot is dropped first), files up to 1 MB are decoded up front, larger ones streamed.
  No spatial audio in M1 (all sounds are 2D; pan is a parameter).
* If there is no output device (CI runners) the engine stays a silent no-op. Tests use the no-device
  mode and pull mixed frames with `readFrames()` to check levels.
* Audio Sources are started by `ScriptSystem::startScripts()` (it is the "Play starts" hook shared by the
  editor and the player). Pause in the editor pauses the device; Stop stops every voice. Changed audio
  files stop their voices and are read again on the next play.
* Editor runs with `--frames` (screenshots, scripted checks) are muted; `--mute` mutes interactively.
* The sample sounds are generated by `tools/gen_sample_audio.py` (deterministic, MIT), like the art.

## D-023 glTF static mesh import (2026-11-28, M1 step 8)

* **cgltf v1.15** (MIT) in `engine/assets` (`assets::loadModel`): `.gltf` (embedded or external buffers) and
  `.glb`. The default scene's node hierarchy is flattened: node transforms are baked into the vertices
  (mirrored transforms flip the winding), and triangles are merged per material, so a model costs one draw
  per material. Points, lines and strips are skipped; missing normals are computed (smooth, area-weighted).
* Materials keep the glTF factors (base color, metallic, roughness). **Base color textures are not rendered
  yet**: textured meshes need per-draw texture bindings in the mesh shader and arrive with M4's material
  system. A model that has them logs a warning and uses its factors. Primitives without a material get a
  default one with metallic 0 (glTF's default of 1 renders nearly black without image-based lighting).
* `render::ModelCache` mirrors `TextureCache`: loads on first use, reloads on change. Meshes use 32-bit
  indices (`GpuMesh::indexType`). `DrawItem::gpuMesh` points at any uploaded mesh, so the renderer still
  doesn't know about assets or scenes.
* `MeshRenderer::model` selects a model; its `material.baseColor` then tints the imported materials.
  Scene view picking uses the model's bounding box.
* Sample models are generated by `tools/gen_sample_models.py` (`tree.gltf` with a node hierarchy and two
  materials, `rock.glb` binary), so both file kinds are covered by tests.

## D-024 One compact top bar; layouts; panel toggles (2026-11-28)

* The title bar and the toolbar are replaced by one 40px top bar ("Compact top bar" mockups; STYLE.md
  section 5). The "Layout: Default" button is gone; layouts live in View > Layout.
* **Logo on macOS:** mockup A shows the Ayana mark after the traffic lights, which reverses the earlier
  "no logo on macOS" request; the newer mockup wins. Only mockup A was in the repo when this was built;
  B (Windows / Linux), C (narrow) and D (View menu) were implemented from the written spec and should be
  checked against the PNGs when they arrive.
* **Window dragging:** Windows / Linux use a borderless window and `SDL_SetWindowHitTest` (drag region,
  6px resize edges, the OS handles move / maximize). On macOS, `SDL_SetWindowHitTest` is not used:
  AppKit consumes clicks in the title-bar band of a full-size-content window before SDL sees them (found
  in M0), so the existing `sendEvent:` routing keeps doing the same job (drag region from the editor,
  double-click per the system setting). The editor reports the same drag rectangles to both.
* **Responsive levels:** the window width sets the minimum level (spec: < 1200 / < 900 px), and the bar
  steps down further until its three groups fit, because inline menus (~520px) don't fit next to the
  rest at common widths. Extra level, as in VS Code on Windows: the menus collapse into a ☰ button.
* **Layouts** are stored in Ayana's own small text format (a tree of splits with fixed side-panel sizes,
  tab order, the selected tab, closed panels) and rebuilt with DockBuilder, rather than as Dear ImGui ini
  snapshots: loading ini data mid-session doesn't rebuild existing dock nodes reliably, and the same code
  path serves the built-in presets. Saved layouts: `<settings>/layouts/<name>.layout`. Dear ImGui's ini
  still restores the last arrangement on startup.
* **Panel toggles** close the panels in the area left of, below or right of the viewport (decided by
  dock-node geometry against the central node) and reopen exactly those; Dear ImGui keeps a closed
  window's dock node, so it returns to the same place and the viewport takes the space meanwhile.
* Build & Run (Cmd/Ctrl B) and the run-target list are wired but still only report that packaging arrives
  in M5. The project / scene switcher lists the project's scenes; opening them waits for scene files.

## D-025 Scene files in M1 (2026-11-28, step 9b)

* Scenes are saved as `.scene` text files (`engine/scene/SceneFile`): a versioned, line-based format, one
  line per component with key / value pairs, entities written parents first so the hierarchy order
  survives, tilemap cells sorted so files diff cleanly. A second write of a loaded file is byte-identical
  (tested). Unknown keys are errors, with line numbers.
* It is deliberately small and hand-written for the current component list. **M2's reflection-generated
  serializer replaces it**, with stable asset IDs instead of paths and prefabs; no compatibility is
  promised between this format and M2's (a converter can be written if needed).
* Saving writes `<file>.tmp` and renames it over the scene, so a failed save never truncates a file.
* The editor opens the project's `start_scene` (or `--scene <asset>`); New / Open (native dialog) /
  Save / Save As; Save is disabled in Play mode. Unsaved changes show "•" after the scene name and "*"
  in the window title; New, Open and Quit ask Save / Don't Save / Cancel first. The player opens the
  same start scene.
* Native file dialogs come from SDL3; their results are delivered on the main thread from `pollEvents`.
* Sandbox scenes: `Scenes/Main.scene` (start scene) and `Scenes/Showcase3D.scene` (the 3D content moved
  out of the 2D demo). `ayana-editor --write-sample-scenes` regenerates them from `SampleScenes.cpp`.
* Every component got an `enabled` flag and entities a `tag` in this format version (used from step 9c).

## D-026 No control without behavior (2026-11-28, step 9c)

Rule from now on: a control either works or is drawn disabled with a tooltip saying when it arrives.
Wired in 9c:
* Component enable checkboxes (rendering, physics, cameras, rotators, audio and scripts honor `enabled`; a
  disabled Rigidbody 2D with a collider becomes static). Entity tags (Inspector field with common tags; Lua
  `e.tag`, `scene.find_tag`, `scene.find_all`). Layer stays disabled until collision layers (M2).
* Hierarchy filter: words match names, `t:<component>` (sprite, tilemap, mesh, model, light, camera,
  rigidbody, collider, trigger, script, audio, rotator), `tag:<tag>`; all terms must match.
* Snap chip in both views: on/off, move / rotate / scale steps; Ctrl inverts while dragging.
* Assets: Import (native dialog, copies files in), Show in Finder, Open in Default App, Rename, Delete
  (Trash on macOS; elsewhere a permanent delete after a warning), New Folder / Scene / Lua Script,
  Reimport, Reimport All, Refresh; also in the Assets menu. Renaming doesn't update references (paths)
  until M2's asset IDs.
* Run > Simulate Physics (Play without scripts), Run > Hot Reload Scripts. Help > Documentation and
  Scripting API open the docs. The status bar shows the real shader pipeline count.
* Disabled with a tooltip: the Rect tool, "Keep selected changes", the Scene panel's Maximize button,
  the Layer field. Removed: "Visual Script Graph" (not in any milestone).

## D-027 The Sandbox platformer (2026-11-28, M1 step 10)

* `Scenes/Main.scene` is a small complete game built only from M1 features: a 64-tile tilemap level
  (three layers, collision on Ground), Box2D bodies, Lua scripts, sprites, sounds and music. It is
  generated by `makePlatformer()` (`--write-sample-scenes`); edit the `.scene` file in the editor from now on.
* **Game camera:** the Camera component gained a 2D mode (`view_height`, pixels per unit, pixel-perfect).
  The editor's **Game view** (replacing the placeholder) and the player render through the first enabled
  2D camera, else the first perspective camera. The Game view uses its own Renderer instance so the Scene
  and Game views don't fight over render-target sizes. Play brings the Game tab forward; Stop the Scene tab.
* **HUD without a UI system:** sprites parented to the camera (sprite digits from `Textures/digits.png`),
  pinned with `game.view_size()`. A real game UI system is still unscheduled (proposed: early M4).
* **Lua `game` library:** `view_size()`, `restart()` (editor: Stop + Play; player: reload the start
  scene) and `state`, a table all scripts share.
* Found and fixed while testing: `Scene::destroy` could loop forever when the destroyed entity wasn't the
  first in the list (it walked the id index while `erase_if` was moving entities). Regression test added.
* `--debug-platformer` plays the level with scripted input and Lua checks (run, stomp, side hit, goal,
  restart).

## D-028 M2 plan and choices (2026-11-28, agreed with the project owner)

M2 ("Editor v1") in 16 steps: (1) Dear ImGui renderer on the RHI, (2) SPIR-V shaders, (3) Vulkan backend,
(4) editor + player on Linux / Windows with CI, (5) ECS core, (6) reflection codegen, (7) port the scene to
the ECS, (8) serialization v2 with asset GUIDs and a v1 converter, (9) generated Inspector and Lua bindings
with script properties, (10) command-stack undo, multi-selection, Undo History, keep Play changes,
(11) prefabs, (12) Project Hub, (13) command palette, (14) Preferences, (15) remaining editor items, (16) docs.

* **Vulkan testing:** MoltenVK (Apache-2.0) + the Vulkan loader on macOS, development only (never shipped);
  Mesa lavapipe (software Vulkan) for GPU tests in Linux CI. New pinned dependencies: Vulkan-Headers
  (Apache-2.0 / MIT), volk (MIT), VulkanMemoryAllocator (MIT).
* **ECS:** our own small sparse-set ECS (index + generation handles, a persistent GUID per entity,
  deterministic iteration). No EnTT.
* **Reflection:** components stay plain C++ structs with light annotation macros; a Python generator in
  `tools/` parses that restricted subset at build time and writes the reflection tables. C++ is the source of
  truth; no libclang.
* **Asset IDs:** a `.meta` sidecar next to each asset (GUID + import settings), merge-friendly, survives
  renames done in the editor or in git.

## D-029 The Vulkan backend (2026-11-28, M2 step 3)

* **Vulkan 1.3** with dynamic rendering and synchronization2 (no VkRenderPass / framebuffer objects),
  Vulkan 1.1 `shaderDrawParameters` (Slang's SPIR-V uses it). Memory through VMA. volk loads the loader at
  runtime, so the backend builds everywhere (no SDK, no link dependency) and simply isn't available where there
  is no Vulkan. Dependencies are pinned as release archives with SHA256 (cloning Vulkan-Headers kept failing).
* **Clip space:** a negative-height viewport gives Vulkan Metal's y-up convention, so shaders, matrices and
  winding are shared unchanged (verified: identical 3D and 2D screenshots).
* **Image layouts are tracked by the backend** per texture at record time. Render passes, copies and present
  transition what they need; after a render pass, attachments that can be sampled move to
  SHADER_READ_ONLY. The engine's explicit `barrier()` calls (written for Metal, which ignores them) stay valid
  but aren't required. Barriers use conservative stages for now (refine when profiling).
* Frames: 3 in flight, a fence per frame slot signaled by an empty submit in `endFrame()`, deferred deletion
  per slot, a semaphore per swapchain image for presentation. Descriptor sets come from growable pools.
* **Choosing a backend:** `--rhi metal|vulkan`, or `AYANA_RHI`. Validation: `AYANA_VALIDATION=1` (falls back
  to no validation when the layer can't load). On macOS (MoltenVK, development only):
  `AYANA_VALIDATION=1 DYLD_LIBRARY_PATH=/opt/homebrew/lib
  VK_LAYER_PATH=/opt/homebrew/opt/vulkan-validationlayers/share/vulkan/explicit_layer.d`.
* Verified on MoltenVK: GPU pixel tests (also as `render2d_gpu_vulkan` in CTest), the player (2D and 3D),
  the editor in Play mode, `--debug-edit` and `--debug-platformer`, all with zero validation messages.

## D-030 Linux and Windows builds, CI (2026-11-28, M2 step 4)

* **Everything builds everywhere.** `AYANA_RHI_VULKAN` (default ON) is declared before the backend check, so
  Linux and Windows build the platform layer, renderer, editor and player, not just the engine core.
* **CI** (`.github/workflows/ci.yml`), three jobs, all with warnings as errors:
  * macOS: build, unit tests (no GPU on the runners), release build.
  * Linux (ubuntu-24.04, clang 18): build, unit tests, then the GPU tests and editor/player smoke tests on
    **lavapipe** (Mesa's software Vulkan) under `xvfb-run`. `AYANA_REQUIRE_GPU=1` makes the GPU pixel tests
    fail instead of skipping when no device is found, so a broken driver setup can't pass as green. The smoke
    screenshots are uploaded as the `linux-smoke-screenshots` artifact.
  * Windows (MSVC): build, unit tests. GitHub's Windows runners have no Vulkan driver, so the GPU tests are
    skipped there.
  * Linux and Windows builds run with `-k 0` so one run reports every compile error.
* **Local reproduction:** `tools/linux/Dockerfile` (the same packages) and `tools/linux/build-and-test.sh`.
* **Warnings:** `-Wno-missing-field-initializers` on clang/GCC. Partial designated initializers
  (`{.texture = t}`) are the house style; clang 19+ no longer warns about them, but clang 18 and GCC do.
  MSVC: `/W4 /permissive- /utf-8 /Zc:preprocessor /wd4324` plus `_CRT_SECURE_NO_WARNINGS`, `NOMINMAX`,
  `WIN32_LEAN_AND_MEAN`.
* **Window chrome:** on Linux and Windows the top bar uses the borderless window with inline menus and its
  own min/max/close (D-026); the Linux CI screenshot confirms it.
* Not covered yet: running the editor on a real Windows GPU, Wayland (CI uses X11 via Xvfb), Steam Deck.

## D-031 The ECS core (2026-11-28, M2 step 5)

`engine/ecs` (depends only on core), as agreed in D-028. Step 7 moves the scene onto it.

* **Entity** = 32-bit slot index + 32-bit generation. Destroying bumps the slot's generation, so stale
  handles are never `alive()`, even after the slot is reused. Free slots are reused last-in first-out.
* **Guid per entity** (`ayana::Guid` in core, 128-bit random, RFC 4122 v4 layout; text form is 32 hex digits).
  `World::create(guid)` restores a known id (loading, undo) and refuses duplicates; `find(guid)` maps back.
  Handles are runtime-only; files and cross-references will use Guids (step 8).
* **Storage:** one sparse set per component type (`Pool<T>`: sparse index → dense slot, components packed in
  a vector). O(1) add / get / has / remove; removal swaps the last slot in. Components must be copyable.
* **Views:** `world.view<A, B>().each(f)` walks the smallest pool backwards and checks the others. Walking
  backwards makes removing/destroying the *current* entity and adding new ones safe during iteration.
* **Determinism:** iteration order depends only on the sequence of operations (no hashing, addresses or
  timing), so the same edits give the same order on every machine; a test checks this.
* **Copyable World:** a deep copy keeps handles and Guids. Play mode and undo snapshots build on that.
* **Not yet:** component reflection and names (step 6), hierarchy/transform components and the scene port
  (step 7), multithreaded systems, archetype-style grouping. The ECS stays single-threaded per World.
* Measured (Apple M1, release build, 1M entities): create + add 1M ≈ 320 ms (mostly Guid generation), a two-component
  view over 500k matches ≈ 1.3 ms, a full World copy ≈ 75 ms.

## D-032 Reflection codegen (2026-11-28, M2 step 6)

As agreed in D-028: C++ is the source of truth, a Python script generates the tables, no libclang.

* **Annotations** (`<ayana/reflect/Annotations.h>`, macros that expand to nothing): `AYANA_COMPONENT(...)`,
  `AYANA_STRUCT(...)`, `AYANA_ENUM(...)` before a type; `AYANA_FIELD(...)` / `AYANA_IGNORE()` before a member.
  Every public data member of a reflected struct is reflected unless ignored (opt-out, so a new field can't
  be forgotten by the serializer or the Inspector).
* **Attributes** are a closed set, checked by the generator so typos fail the build: types take
  `DisplayName, Category, Icon, Tooltip, Hidden`; fields take `DisplayName, Tooltip, Min, Max, Step, Category,
  Hidden, ReadOnly, Transient, Color, Multiline`. Display names default to the member name split into words
  (`pixelsPerUnit` → "Pixels Per Unit").
* **Split of work.** `tools/reflect/ayana_reflect.py` (stdlib only, Python 3.9+) only finds types, member
  *names* and annotation arguments in a restricted C++ subset (namespaces; structs without base classes; one
  data member per declaration; no bit-fields, C arrays or references, which must be ignored). It skips member
  functions, statics, aliases, templates and unannotated nested types. The generated code uses
  `r.addField<&T::member>(...)`, and the *compiler* classifies each member's type (`describe<decltype>`), so
  type spellings, aliases and typedefs never confuse the script, and an unsupported type is a
  `static_assert` at the field. Errors print `file:line: error: ...` like a compiler.
* **Supported field types:** bool, integers, float, double, `std::string`, `vec2/3/4`, `quat`, `Guid`,
  `ecs::Entity`, reflected enums and structs, `std::vector` of those (not `vector<bool>`).
  `Registry::validate()` reports struct/enum fields whose type wasn't reflected, and duplicate short names.
* **Runtime:** `engine/reflect` (core, math, ecs). `TypeInfo` has fields (name, display name, `TypeDesc`,
  accessor function, attributes), size/align, construct/destruct/copy, and for components `ComponentOps`
  (has/get/add/remove on an `ecs::World`). Accessors are generated functions, not `offsetof`, so non-standard-
  layout structs (with `std::string` members) are fine. Generic helpers read and write ints, enums and floats.
* **Build:** `ayana_reflect(<target> NAME <module> HEADERS ...)` runs the script when a header or the script
  changes and compiles `register_<module>(Registry&)` into the target (header
  `<ayana/generated/reflect_<module>.h>`). Registration is explicit (no static initializers, which static
  libraries drop) and idempotent per module.
* Python becomes a build requirement (CMake finds it with `find_package(Python3)`); it is preinstalled on
  macOS and on the CI runners.
* **Not yet:** the engine's real components are annotated when the scene moves onto the ECS (step 7); the
  serializer (step 8) and the generated Inspector / Lua bindings (step 9) consume the registry.

## D-033 The scene on the ECS (2026-11-28, M2 step 7)

* `scene::Scene` keeps its role (tree of entities, render world, cameras, copy/paste) but stores everything in
  an `ecs::World`. `EntityId` is now `ecs::Entity` (index + generation); stale handles are simply not
  `exists()`, also after a slot is reused. Handles survive Scene copies (undo snapshots, Play mode).
* **Components** live in `engine/scene/Components.h`, annotated for reflection (D-032). Every entity has
  `EntityInfo` (name, tag, active), `Hierarchy` (parent + children in display order) and `Transform`;
  `MeshRenderer`, `SpriteRenderer`, `Tilemap`, `Light`, `CameraComponent`, `RigidBody2D`, `Collider2D`,
  `AudioSource`, `LuaScript` and `Rotator` are optional pools. `render::Material/MeshId` and
  `physics::BodyType` are reflected in their own modules.
* **API:** `get<T>(id)` / `has<T>` / `set<T>(id, value)` (add or replace) / `remove<T>`, `info(id)`,
  `transform(id)`, `parent(id)`, `children(id)`, `roots()`, `all()` (display order: depth-first, parents
  first), `world()` for views. The fat `Entity` struct of optionals is gone.
* **Hierarchy:** both sides are kept by the Scene (`Hierarchy.children` per entity, root order in the
  Scene); `setParent()` is the only way to change it. Display order no longer depends on storage order.
* **Copying** (duplicate, copy/paste, Lua `scene.spawn`) goes through the reflection registry:
  `subtree()` returns a small Scene, `instantiate()` copies every reflected component of each entity, so a
  new component type needs no copy code. Copies get new Guids; runtime handles (physics bodies, audio
  voices) are reset.
* Physics stores the entity handle bits as the body's user data; systems iterate in display order where
  order matters (physics write-back, first camera, render list) and use ECS views elsewhere.
* The scene file format is still v1 (D-025): loading creates fresh Guids. Step 8 adds Guids and
  reflection-driven serialization.
* Verified: all unit tests; editor flows (`--debug-edit`, `--debug-play`, `--debug-platformer`,
  `--debug-scene-io`, `--debug-assets`) give the same results as before the port. (`--debug-paint` and
  some `--debug-edit` runs failed at the time because an earlier scripted run had saved the 2D layout
  preset; since D-034 scripted runs always use the default layout and never save settings.)

## D-034 Asset Guids and scene files v2 (2026-11-28, M2 step 8)

**Asset identity: `.meta` sidecars** (chosen in D-028).
* Every asset file `X` has `X.meta` next to it: `ayana-meta 1` and `guid <32 hex>`; room for import settings
  later. Folders have none. They are committed with the assets.
* The `AssetDatabase` creates missing `.meta` files, replaces malformed ones, gives a copied file (same Guid
  as another) a new Guid while the original keeps its own, and deletes `.meta` files whose asset is gone.
  `.meta` files aren't listed as assets. Unchanged `.meta` files aren't re-read on refresh.
* `refresh()` reports a file that disappeared and reappeared elsewhere with the same Guid as `Moved` (from,
  to), not Removed + Added. The editor then rewrites the path in the open scene, its undo history and the
  pre-Play copy (`scene::renameAssetReferences`, reflection-driven).
* The editor's rename/move and delete carry the `.meta` along (delete moves both to the Trash).

**Scene files v2** (`engine/scene/SceneFile.h` has the full grammar).
* Written and read entirely through reflection: `entity <guid> { parent <guid>  Component { field value ... } }`.
  Values: numbers, `true`/`false`, strings, enum names, Guids, `(tuples)` for vectors and quaternions,
  `[lists]`, `{ nested structs }`. One field per line, entities parents-first in display order, so files
  diff and merge well. A new reflected component or field is saved with no format code.
* Entities are identified by their Guid; parents and entity-reference fields by Guid.
* Asset fields are `std::string` paths marked `AYANA_FIELD(Asset = Texture|Model|Audio|Script|Scene)`; files
  store `@<guid> "path"`. On load the Guid wins (references survive renames done in the editor, in git or in
  a file manager as long as the `.meta` moves too); the path is a readable hint and the fallback, with a
  warning, when the Guid isn't in the project. Keeping paths at runtime means no engine system changed.
* Transient fields (`AYANA_FIELD(Transient)`) and Transient component types (Hierarchy, written as `parent` +
  order) aren't saved. Tile layer cells are written by the serializer itself (`cells [x y tile ...]`).
* Forward compatibility: unknown components and fields are skipped with a warning; missing fields keep their
  defaults. Errors give the line number.
* All fields are written, not just the ones that differ from defaults: changing a default in C++ never
  silently changes existing scenes. Files are longer (Main.scene: 370 -> 1320 lines), which is fine for text
  diffs; prefabs (step 11) will store overrides only.
* **Version 1** files (D-025) still load (`SceneFileV1.cpp`) and save as v2. `ayana-editor --upgrade-project`
  creates missing `.meta` files and resaves every scene in a project; the Sandbox was converted with it.

**Scripted editor runs** (`--debug-*`, `--debug-chrome`, `--screenshot`) now always start from the default
layout and never save the user's settings, so their clicks are deterministic and they leave no state behind.

## D-035 Generated Inspector, Lua component access, script properties (2026-11-28, M2 step 9)

**Inspector.** The Inspector draws every registered component from reflection: a header (enable flag when
the component has an `enabled` field, `Icon`, `DisplayName`, a C++/Lua badge, Remove) and one row per field,
chosen by the field's kind and attributes: `Min`/`Max`/`Step` (number fields and drag speed), `Color`,
`Tooltip`, `Hidden`, `ReadOnly`, `Multiline`, `Asset = ...` (asset picker plus drop target), enums as
combos, quaternions as Euler degrees, entity references as a picker with Hierarchy drag-and-drop, nested
structs indented, lists with Add / Remove. Add Component lists every component by `Category`.
* Custom drawers stay only where the UI is more than fields: MeshRenderer (Cube / Sphere / Model switch with
  import info) and Tilemap (the layer list). Audio Source (Preview) and Lua Script (New Script, Properties)
  add UI after their generated fields; Collider2D filters radius/size by shape. A new component needs none
  of this: it appears in the Inspector and Add Component as soon as it is annotated.
* The widgets live in `editor/panels/InspectorFields.{h,cpp}`.

**Lua.** `e.TypeName` (or nil) and `e:has/add/remove("TypeName")` give scripts every reflected component;
fields map to Lua values by kind (docs/SCRIPTING.md). A component value is a userdata holding the entity,
the type and a path through nested struct fields, resolved on every access, so a reference never dangles
(it errors when the component is gone). Lists are copied in and out. Hierarchy isn't scriptable (the Scene
owns it); EntityInfo and Transform can't be removed. Adding or removing a component during Play rebuilds
the entity's physics bodies.

**Script properties.** A script declares `properties = { name = literal, ... }` (or `local properties`).
* The editor reads it **statically with Luau's parser** (`scripting::parseScriptProperties`, links
  `Luau.Ast`): no user code runs in edit mode. Only literals (number, boolean, string, `vec(...)`) are shown;
  other entries are reported under the component. The parse is cached per file and redone when the file
  changes.
* Overrides are stored per entity in `LuaScript.properties` (a reflected list of `ScriptProperty`: name,
  type, value), so they are saved, copied, undone and pasted like any other field. Only values that differ
  from the script's default are stored, so scenes follow later changes to the defaults.
* At run time the overrides replace the defaults in the script's `properties` table after the chunk runs,
  before `on_start` and after every hot reload.
* The Sandbox's `player.lua` and `slime.lua` declare their tuning values this way.

`ayana-editor --select <name>` selects an object at startup (Inspector screenshots).

## D-036 Undo as scene deltas, multi-selection, keeping Play changes (2026-11-29, M2 step 10)

**Undo history.** M1 pushed a whole scene copy per step (D-020). Now each step is a `scene::SceneDelta`: the
changed entities before and after, each captured as an `EntityState` (reflected copies of its components
except Hierarchy, its parent's Guid and its next sibling's Guid), keyed by entity Guid.
* `diffScenes(before, after)` finds created, deleted and changed entities; `applyStates(scene, states)`
  recreates missing entities with their Guids, sets components, restores parents and sibling order (later
  siblings first, after detaching to avoid temporary cycles) and deletes the rest. Undo applies `before`,
  redo `after`. A randomized test checks that both directions round-trip exactly.
* Equality is reflection-driven (`reflect::objectsEqual`); a type's own `operator==` is used when it has one,
  which is how tile cells (private, not reflected) are compared. Transient fields (animation clocks, audio
  voices) don't count as changes.
* The editor keeps one baseline scene copy; when an edit ends (nothing held), the difference to the baseline
  is pushed as a step and the baseline refreshed. Memory grows with the size of edits, not of the scene.
* Steps are named: discrete commands name themselves ("Duplicate Player", "Paste 2 objects", "Rename A to B")
  and always form their own step; other edits are named from the delta ("Change Transform on Player",
  "Add Collider 2D to Coin", "Delete 3 objects"). Up to 200 steps.
* The **History** panel (a tab next to the Console) lists the steps, highlights the current one, dims undone
  ones, and jumps to any of them (`EditorCommands::jumpTo`).
* Edit mode no longer runs behaviours: Rotator spins only in Play (sprite animation previews still run), so
  the scene never changes by itself while editing and every step holds only edits.

**Multi-selection.** `EditorContext::selected` stays the primary object (Inspector, gizmo); `selection` holds
the group. Assigning `selected` directly still means a single selection, so existing code keeps working.
* Hierarchy: Ctrl/Cmd-click toggles, Shift-click selects the range of visible rows. Scene view:
  Ctrl/Cmd/Shift-click toggles; all selected objects are highlighted; the move gizmo and 2D drag move the
  group (rotate and scale act on the primary).
* Delete, duplicate, copy, cut and paste act on the selected top-level objects (children come along);
  undo steps restore the whole selection.
* Inspector: edits to the primary are copied field by field (`reflect::copyValue`) to the other selected
  objects that have the component, as are the enable flag, tag and active state; Add / Remove Component apply
  to all. The Mesh Renderer and Tilemap custom bodies still edit the primary only.

**Keeping Play changes.** In Play mode, a component's ⋮ menu has **Keep Values After Play** (a KEEP badge marks
it; it applies to every selected object with the component). On Stop the marked components are copied from
the play scene into the restored scene (by entity Guid; Transient fields keep their edit values, so physics
handles and audio voices don't leak), as one undo step "Keep Play changes (...)". Objects created during Play
aren't kept.

## D-037 Prefabs (2026-11-29, M2 step 11)

* **Asset.** A `.prefab` is a v2 scene file (D-034) with one root entity. "Open Prefab" opens it like a scene;
  saving writes the prefab.
* **Instances in memory** are ordinary entities (every system works unchanged) with a hidden `PrefabLink`
  component: the prefab asset, the matching *source* entity in the prefab, and the instance root's Guid.
* **Instances in files: the prefab plus overrides.** An instance root is written as `prefab @guid "path"`,
  `source`, `removedParts [...]` and only what differs from the prefab: changed fields, added components
  (in full) and `removedComponent X`. Parts are written only when they have overrides. Loading rebuilds each
  instance from the current prefab and applies the overrides, so prefab changes reach every scene, except
  where an instance overrides them. Objects added under an instance are ordinary entities. If the prefab
  can't be loaded, the saved values are kept with a warning, and the link survives.
* **Stable part Guids without storing them:** a part's Guid is `instanceRoot XOR source` (`partGuid`). That
  makes it stable across loads and reversible, so objects can become an instance while keeping their Guids
  (Create Prefab), and objects added under an instance can become parts on Apply. Parts whose Guid isn't
  the derived one (a copied instance) are written with their Guid (`part <instance>` + `source`).
* **Overrides are computed, not tracked:** a field is overridden when it differs from the prefab
  (`isOverridden`). There's no list to keep in sync; the Inspector marks overridden fields with an accent bar.
* **Operations:**
  * **Create Prefab** (Hierarchy menu) writes `Prefabs/<name>.prefab` and links the objects in place.
  * **Instantiate:** drag a prefab into the Scene view or Hierarchy, or use the Assets menu.
  * **Apply:** the instance becomes the prefab content. Its root position is reset to 0 in the prefab (each
    instance says where it is), and added objects become parts.
  * **Revert:** values, components and removed parts come back from the prefab. The root keeps its
    position and name.
  * **Unpack:** removes the links.
  Every operation is one undo step.
* **Prefab changes** (Apply, saving an opened prefab, an edit in git) arrive as asset changes. The editor
  updates the open scene's instances with a three-way merge (`updatePrefabInstances`): fields equal to the
  *previous* prefab take the new value; new parts and components arrive; parts and components removed from
  the prefab go away unless the instance changed them. The previous version comes from the
  `PrefabLibrary` cache, which loads prefabs on demand, reloads them when the file changes and guards
  against a prefab that contains itself.
* **Copying** (duplicate, paste, spawn) remaps links to the copied root. A copy of only part of an instance
  becomes plain objects.
* **Limits (for now):** nested instances inside a prefab are kept in the prefab file, but an instance of the
  outer prefab sees them as its own parts. Reparenting parts inside an instance isn't recorded (it shows as
  the prefab's structure after a reload). The Sandbox's 16 coins and 3 slimes are instances of
  `Prefabs/Coin.prefab` and `Prefabs/Slime.prefab`; `Main.scene` went from 1320 to 730 lines.
* The player loads scenes with the project's asset database, so instances expand there too.

## D-038 The Project Hub (2026-11-29, M2 step 12)

Mockup 02, drawn by the editor itself (one app, one window): `EditorApp` shows the Hub instead of the editor UI
(`editor/app/ProjectHub.cpp`).
* **When it shows.** A plain launch opens the Hub. `--project <folder>` opens that project directly, and
  `--hub` forces the Hub. Scripted runs, screenshots and the sample tools still open the Sandbox, so their
  output doesn't depend on the user's recent list. To come back: File > Project Hub or the top bar's project
  menu (which also lists recent projects); unsaved scene changes are asked about first.
* **Recent projects:** a text file in the user settings folder (`recent-projects.txt`:
  `<unix seconds><tab><folder>`), most recent first, no duplicates (`assets::RecentProjects`). Scripted runs
  don't touch it.
  * The table shows a thumbnail (`<project>/thumbnail.png`, else the first letter), name, path (`~`, middle
    ellipsis), targets, engine version and "opened" time.
  * You can search and sort by last opened or name. The ⋮ menu has Open, Show in Finder and Remove from
    List. Missing folders are marked.
* **Project file:** `project.ayana` gains `engine_version` and `targets` (`assets::saveProject`). A project
  last saved by an older engine is flagged "· update" in amber (`statusWarning`). Opening it upgrades the
  file (only the version is written: there are no format migrations yet).
* **Templates:** only real ones.
  * 2D Platformer: the Sandbox.
  * 3D Showcase: the Sandbox, starting in `Showcase3D.scene`.
  * Empty Project: 2D (an orthographic camera) or 3D (a camera and a light), chosen in the New Project
    dialog.

  The mockup's Top-Down RPG / Third-Person / First-Person cards aren't shown until those templates exist.
  Templates are copied with `assets::copyProjectFolder` (hidden files skipped; the new name and engine
  version written). Card images are player screenshots in `editor/assets/templates/` (the Sandbox has the same
  `thumbnail.png`). In development builds templates come from the source tree (`AYANA_DEFAULT_PROJECT`,
  `AYANA_EDITOR_TEMPLATES`); packaging them is M5.
* **New Project dialog:** template, 2D / 3D for the empty one, name, location (default `~/Ayana Projects`, Browse
  uses a new native folder picker, `Platform::showOpenFolderDialog`), the resulting path, and validation (no
  invalid characters, no existing non-empty folder).
* **Sidebar:**
  * Projects and Templates are pages; Learn opens `docs/`; Asset Store and Engine Versions are shown disabled
    ("not available yet").
  * The console card keeps generic wording and a disabled "Verify account" (M5): no platform names in this
    repo, in line with the console rule.
  * The user block shows the OS user name's initials and "Local profile" (there are no accounts).
* **Icons:** history, graduation cap, shopping bag, arrow right and package were added to `Icons.h`. Their
  codepoints were read from the bundled Lucide font's `cmap` and `post` tables (checked against the existing
  `box` and `folder` ones).
* **Thumbnails** are uploaded once per file (reloaded when the file changes) as `RGBA8Unorm`: UI images are
  sampled as stored, like the asset previews.
* Verified: `--debug-hub <folder>` creates an empty 2D, an empty 3D and a 3D Showcase project, opens each
  (start scene, entities, 2D/3D camera) and refuses a second project in the same folder; Hub screenshots in
  both themes.

## D-039 The command palette (2026-11-29, M2 step 13)

Mockup 03 / STYLE.md section 6 (`editor/app/CommandPalette.cpp`).
* **Opening it:** Cmd/Ctrl K (Edit > Search), clicking the top bar's search field (text typed there carries
  over) or, in the narrow top bar, the search icon.
* **What it searches** (built when needed, nothing to register):
  * **Commands:** every enabled action in the menu model (`m_menus`), so anything added to a menu is in the
    palette with its shortcut. The detail is the menu path ("View › Layout"), which is searched too.
  * **Scene objects:** shown with their parent path; running one selects it and frames it.
  * **Assets:** scenes and prefabs open; the rest is selected in the Assets panel, which is brought forward.
  * **Docs:** the Markdown files in `docs/` and the README (titles from the first heading); they open in the
    system viewer.
* **Matching:** `ayana::fuzzyMatch` (core, unit-tested) is an in-order subsequence match, case-insensitive.
  Its score favours prefixes, word starts (camel case too), consecutive runs and shorter texts, and it
  returns the matched positions, which the rows draw in semibold. Commands run from the palette rank
  higher (the footer shows the recent ones).
* **Filters:** the chips All, > Commands, @ Scene objects, # Assets and ? Docs. A leading `>` `@` `#` `?` in
  the query selects the filter too, and Tab / Shift+Tab cycles. "All" shows the best five per group; a
  filter shows up to 40.
* **Keys:** ↑ ↓ (wrapping) and Enter; hovering moves the active row and a click runs it. Esc or a click on
  the dimmed editor closes it.
* **Look:**
  * The card is 620 px wide, 86 px from the top, with a 50 px search row, the filter chips, group headers,
    36 px rows and 24 px icon tiles (accent tile for Play, "LUA" for scripts).
  * The active row has a 2 px accent bar, matched letters are bold, shortcuts are drawn as keycaps, and the
    footer shows key hints and the recent commands.
  * The palette is one full-screen window: the dim (the `shadow` token: .6 dark, .22 light), a large soft
    shadow and the card. A separate dim window ended up behind docked panels.
* The mockup's "Play on Device · <console devkit>" row isn't there: device targets are M5 and console names
  stay out of this repo; "Play From Camera" arrives with step 15.

## D-040 Preferences and the Dark Gray theme (2026-11-29, M2 step 14)

Mockup 08 (`editor/app/Preferences.{h,cpp}`).
* **The page:** File > Preferences (Ctrl+,) or, on macOS, Ayana > Settings (⌘,), and the command palette.
  Like the mockup it fills the window: a sidebar with the ten pages and a search, the page on the right, a
  Done button in the title strip. Esc clears the search, then closes. Changes apply at once.
* **Storage:** per user, as `key=value` lines in `<settings>/editor-settings.txt` (the file that already held
  `theme=` and `layout=`; old files still load). Unknown keys are ignored. Scripted runs (`--default-layout`,
  screenshots) ignore the file and use the defaults; `--pref key=value` overrides one setting and
  `--preferences <page>` opens the page, for screenshots.
* **Dark Gray** is a third theme next to Dark and Light (the user asked for it): Dark's text, accent and status
  colors on charcoal surfaces a step lighter. Its tokens are in STYLE.md. **Match system** follows the OS
  (`SDL_GetSystemTheme`, checked again when the window regains focus) and picks Dark or Light.
* **Accent presets:** Violet (STYLE.md), Blue, Teal, Orange, Graphite. Link text, selection tint, logo crossbar
  and folder icons are derived from the accent (formulas in STYLE.md), so there is one value per preset.
* **Interface scale (75–200%)** is done in the ImGui backend: ImGui gets a display `1/scale` of the window in
  points and a framebuffer scale `scale` times larger, and queued mouse positions are divided by the scale.
  Everything, including the many hand-placed sizes in our panels, grows without touching them, and fonts are
  rasterized at the final pixel size, so text stays sharp. Native title-bar coordinates (drag regions,
  traffic-light inset) are converted. The slider applies on release.
* **Density:** Compact (STYLE.md) or Comfortable (+4 pt rows, inputs, fields and menu rows, +2 pt tabs).
* **Code font:** JetBrains Mono at 10–16 pt (Console, script fields, the Lua prompt); Console rows grow with it.
* **Tint while playing** turns the amber window frame and top-bar tint on or off; the banner stays.
* **Reduce motion** stops the text cursor blinking; the editor has no other animations yet.
* **Other pages:** startup (Project Hub or the last project) and autosave (open scene, only with unsaved
  changes and a file, never in Play); Scene View grid and snap steps (shared with the Scene toolbar, so those
  persist now too); Keyboard Shortcuts lists every menu command (editing them comes later); script and image
  editor commands for opening assets (`{file}` is the path; empty uses the system default); Git status in the
  status bar; graphics backend and GPU validation at next launch (`--rhi` and `AYANA_RHI` still win); about
  10 fps while the window isn't focused (not while playing).
* The mockup's "Scripting (C#, C++, Lua)" page is "Scripting (Lua)" until C# and C++ arrive in M3.

## D-041 Collision layers (2026-11-29, M2 step 15)

* **16 layers**, an index on `EntityInfo::layer` (0 = Default), so every object has exactly one and it
  saves with the scene (old scenes load as Default). The Inspector's Layer dropdown lists the named layers.
* **The project owns names and the matrix** (`project.ayana`: `layer.N = Name`, `collides.N = 0xMASK`, written
  only when not the default), because they're game rules shared by every scene. File > Project Settings
  edits both; unnamed layers are hidden from the matrix and the dropdown.
* **The matrix is symmetric** (one triangle of checkboxes): Box2D v3 only lets two shapes touch when each
  one's mask has the other's category, so a one-sided entry would do nothing. Loading a hand-edited file
  keeps a pair colliding only if both sides say so.
* **Physics:** each shape's `category` is its entity's layer bit and its `mask` the layer's row
  (`ShapeDef::category/mask`, `PhysicsSystem2D::start(..., layers)`); tilemap collision uses the tilemap's
  layer. Sensors follow the same rules. Raycasts still hit every layer (a layer mask for `physics.raycast`
  can come later). Scripts can change `EntityInfo.layer`, but a running body keeps its filter until the next Play.
* Changes apply on the next Play; the editor and the player read the matrix from the project.

## D-042 Floating windows: dialogs restyled, floating panels unchanged (2026-11-29, M2 step 15)

* **Dialogs** (Project Settings, New Project, Save / Manage Layouts, Rename / Delete Asset, Unsaved Changes) go
  through `ui::beginDialog()`: a `bg.panel` card with a `border.control` outline and the dialog radius, our own
  title row (semibold, with a close button; Unsaved Changes has none, its buttons decide), the `shadow` token
  as the dim, and STYLE.md's large soft shadow. ImGui's title bar stays off: its colors are cleared for the
  dock headers, so dialog titles used to draw over nothing.
* **Undocked panels keep the card look without a shadow:** STYLE.md says "Panels have no shadow", and a
  floating panel is still a panel (card fill, outline and the tab-style header, as before).
* The shadow is drawn in four bands around the card so it never darkens the card itself (ImGui can't put
  draw commands under a window's own background).

## D-043 The AI layer is editor-only (2026-11-29, M3-B planning, from the project owner)

* Ayana Assist, the code editor's AI actions and Flow's AI editing (M3-B) live in editor modules only. The
  planned home is `editor/assist/`, plus the code editor and Flow editor panels.
* `ayana-player` and the engine libraries never link them, and CMake enforces it the same way it keeps editor
  code out of the runtime (ARCHITECTURE.md). Games never contain AI code, provider SDKs, keys or prompts.
* What the AI produces is ordinary project data: scenes, prefabs, scripts and Flow graphs, plus the Luau that
  Flow compiles to. A shipped game can't tell whether a person or the AI made it.

**Would change if:** never, for shipped games. A runtime AI feature would be a separate, opt-in engine
module with its own decision.

## D-044 The AI never edits silently: Proposals (2026-11-29, M3-B planning, from the project owner)

* Every change the AI wants to make is a **Proposal**: a list of operations (create / delete / modify an
  object, set a field, edit text as a diff, edit a Flow graph). You see it as a card with a preview, then
  **accept or reject** it. Nothing changes before you accept.
* An accepted Proposal applies as **one named undo step** ("Assist: Create Crate"), so one Ctrl+Z undoes all
  of it. This needs the grouped steps from M3 readiness item c, on top of today's diff-based undo (D-036).
* Proposals only use the same commands as the UI (`EditorCommands`, asset ops, the code editor's buffers).
  The AI has no other way to change the project, and there is no hidden code generation.
* Proposals that touch files outside the scene (scripts, assets, project settings) also have to be
  undoable. Today's undo covers the scene only (see the M3 readiness audit), so M3 extends it first.

## D-045 Flow compiles to Luau; no Flow interpreter ships (2026-11-29, M3-B planning, from the project owner)

* A Flow graph is a text asset with a stable Guid (`.flow` + `.meta`, D-034) that diffs and merges.
* The editor compiles each graph to **readable Luau**: named locals, one function per event, comments that
  name the nodes. The output is a generated file the editor regenerates (never edited by hand) and shows in
  a split view. A **source map** links each Luau line back to its node, so errors, breakpoints and the
  "pulsing wires" while playing point at nodes.
* The player runs only the generated Luau through the existing `ScriptSystem`. **No Flow interpreter ships**,
  so Flow costs nothing at runtime and its behavior matches hand-written Lua exactly.
* Flow nodes come from the reflection manifest (M3 readiness item a), so new engine API appears in Flow
  without node code.

## D-046 AI providers and data consent (2026-11-29, M3-B planning, from the project owner)

* **`IAIProvider`** is the one interface Assist uses (requests, streamed replies, tool calls). It has three
  implementations:
  * **Cloud:** you bring your own API key, and the editor stores it in the OS keychain, never in project
    or settings files.
  * **Local:** a model running on your machine (later).
  * **Mock:** scripted replies, used by tests, CI and every M3-B definition of done. No network involved.
* **Consent:** no project data (scene contents, scripts, asset names, console output) is sent anywhere until
  you explicitly opt in. Opting in is per project and can be withdrawn in Preferences. Without it, the cloud
  provider can't be used.
* **Open before B1** (plan first):
  * Which cloud providers to support.
  * The HTTP / TLS client: the OS APIs on macOS and Windows; on Linux a permissive library such as libcurl,
    whose curl license is MIT-style.
  * The Linux keychain. The common library, libsecret, is **LGPL**, so it needs the owner's approval, or we
    talk to the Secret Service over D-Bus without it.

## D-047 The code editor is lightweight and engine-aware (2026-11-29, M3-B planning, from the project owner)

* The built-in code editor is for quick, engine-aware edits:
  * Highlighting and diagnostics (squiggles from the structured errors, readiness item e).
  * Completion and hover from the generated stubs and type definitions (items a and b).
  * Jumping to Console errors, and save that triggers hot reload.
  * AI actions ("Fix with AI", "Explain") that return diff Proposals (D-044).
* It is **not an IDE**. Heavy C# / C++ debugging, refactoring and project-wide navigation stay in external
  IDEs. Preferences > External Tools (D-040) and "Attach Debugger" (M3) hand off to them.
* Whether to use full language servers (C#, clangd) or the generated type definitions alone is decided in
  the B2 plan, with license checks for any server that ships with the editor.

## D-048 M3 readiness requirements for M3-B (2026-11-29, from the project owner)

The M3 roadmap section lists seven requirements (a to g) that M3 must meet so M3-B can build on them.
Interpretations made here:

* **The manifest and the runtime registry.** The manifest is JSON written by the same generator that
  writes today's C++ reflection tables (`tools/reflect`, D-032), so they can't disagree. The engine keeps
  using the compiled registry at runtime. The editor reads the JSON.
* **Lua bindings.** Lua component access stays registry-driven at runtime (D-035), with no generated Lua glue
  code. The new generated output is the Luau type definitions. The hand-written entity API in
  `ScriptSystem.cpp` (`position`, `apply_impulse`, ...) has to be described in the manifest too.
* **Attributes and functions.** `[Expose]` is the C# spelling of an attribute that C++ writes as
  `AYANA_FIELD(...)` / `AYANA_FUNCTION(...)`. Functions and doc comments are new in the generator, which skips
  member functions today.
* **Headless mode.** "Deterministic" means a fixed timestep for scripts, scene and physics; a seeded random
  generator; and a simulated `time()`. It does not mean identical results across CPUs or compilers.

## D-049 M3 plan and choices (2026-11-29, agreed with the project owner)

M3 ("C# and C++ hot reload") in 17 steps. The M3-B readiness work (D-048) comes first, because the rest
builds on it:
0. setup
1. structured diagnostics and clickable Console rows (e), plus the two hard-coded colors from the audit
2. the editor event bus (f)
3. grouped and file undo (c)
4. the reflection manifest (a)
5. the binding generator and generated stubs (b)
6. the headless playtest player (d)
7. .NET hosting
8. C# scripting
9. C# hot reload
10. the NativeAOT player
11. C++ modules
12. C++ hot reload
13. editor UI for scripts
14. the C# 2D platformer template
15. Attach Debugger
16. docs

* **.NET 11** (SDK `11.0.100`, MIT), pinned in `global.json`. It's the latest stable release (2026-11-10) and
  is supported to 2028-11-14, as long as .NET 10 LTS.
  * `rollForward: latestPatch` lets a machine with a newer 11.0.1xx patch build. CI installs exactly the
    pinned version (`actions/setup-dotnet` reads `global.json`).
  * Developers install it with Microsoft's `dotnet-install.sh` into `~/.dotnet`, with no system-wide
    install. The Linux Dockerfile installs the same version.
* **.NET is optional at build time.** `cmake/DotNet.cmake` finds `dotnet` (from `DOTNET_ROOT`, `~/.dotnet`,
  the standard locations or `PATH`) and the SDK's native hosting pack for the host's runtime identifier. It
  turns on `AYANA_ENABLE_DOTNET` when both are found. Without them the engine, editor and player build
  without C#.
* **One C ABI for native and managed scripts.**
  * A generated function table (`AyanaApi`) is the only way C# (`delegate* unmanaged` pointers) and C++
    gameplay modules call the engine.
  * Modules link no engine libraries, so nothing depends on symbols from the editor or the player. This
    also avoids duplicated statics and ECS template instances across library boundaries.
* **Script model:** behaviour classes per entity, like Lua (`Ayana.Behaviour` in C#, `ayana::Behaviour` in
  C++).
  * `CSharpScript` and `NativeScript` components reuse `ScriptProperty` (D-035) for values edited in the
    Inspector.
  * Script state lives in the script runtime. Modules don't define ECS component types in M3.
* **C# hot reload:**
  * The game assembly is loaded from bytes into a collectible `AssemblyLoadContext`.
  * On reload, fields are carried over by name. Static fields reset.
  * The editor builds with `dotnet build` in the background. If warm rebuilds are slow, compiling with
    Roslyn in the hosted process is the follow-up.
  * A Roslyn source generator lists the scripts and their fields, so JIT and NativeAOT share one code path
    with no runtime reflection.
* **NativeAOT** for the player: one shared library that exports `ayana_managed_init`. It is verified on
  macOS and in Linux CI; iOS and console packaging is M5.
* **C++ hot reload:**
  * The editor builds a project's `Source/` folder with CMake and a staged module SDK.
  * Each build is loaded under a unique file name.
  * State is carried over through reflection. Module types register as dynamic registry types and are
    removed before unloading.
* **Attach Debugger:** the editor writes IDE attach configurations. It never ships a debugger.

## D-050 Structured diagnostics (2026-11-29, M3 step 1, readiness item e)

* **`ayana::Diagnostic`** (`core/Diagnostic.h`) has these fields: `file`, `line`, `column` (1-based, 0 if
  unknown), `severity` (error / warning / info), `code` and `message`. A `LogEntry` can carry one, and the
  entry's text stays the original message.
  * `log::diagnostic(text, d)` logs a parsed record.
  * `log::scriptError(text)` logs a Luau error and attaches a Diagnostic when the error names a
    `.lua` / `.luau` file.
* **Parsers** live in core so the editor, the player's headless report (step 6) and the C# / C++ build
  steps can share them:
  * `parseLuaError`
  * `parseCompilerLine` handles MSBuild / C# `path(l,c): error CS0103: …`, MSVC `path(l): error C2065: …`,
    and clang / gcc `path:l:c: error: … [-Wflag]`, including Windows drive letters.
  * `parseCompilerOutput` also drops the duplicates that MSBuild repeats in its summary.
  * They use `std::regex`. It's slow, but it only runs over error output.
* **Console:**
  * A located row shows `CODE: message` with the location (`player.lua:12`) on the right. The location is
    muted, and accent-colored and underlined on hover.
  * The hovered row gets `bg.hover` and a hand cursor, and its tooltip holds the full original text plus
    where the click goes.
  * Clicking calls `EditorContext::openDiagnostic`. Asset paths resolve against the Assets folder, and
    absolute paths are used as they are.
  * The click opens the file in Preferences > External Tools > Script editor, which now takes `{line}` and
    `{col}` as well as `{file}` (e.g. `code -g {file}:{line}:{col}`). Without a command, the system opens
    the file, and the line is lost.
  * The built-in code editor (M3-B2, D-047) will take over the click.
* **Audit fix:** the tile brush preview's tint and outline were hard-coded white. They are now
  `viewport.brush.tint` / `viewport.brush.outline` tokens (Theme.cpp, STYLE.md), with the same values.
* `--debug-console` logs a Lua error, a C# compiler error and a plain message, then clicks the Lua row and
  logs what it opened. It then hovers the C# row for the screenshot.

## D-051 The editor event bus and the reload status (2026-11-29, M3 step 2, readiness item f)

* **`ayana::EventBus`** (`core/EventBus.h`) is header-only, so it can be tested without the editor. Events are
  plain structs keyed by their C++ type.
  * `publish()` delivers synchronously on the owner thread (the editor's main thread), in subscription
    order.
  * `post()` can be called from any thread. It queues the event for `dispatchQueued()`, which the editor
    calls once per frame right after polling platform events. C# and C++ builds will post from their
    threads.
  * `subscribe()` returns an RAII `Subscription` that may outlive the bus. Handlers may subscribe or
    unsubscribe during delivery; the change applies from the next publish.
* The editor owns one bus (`EditorContext::events`). Its events live in `editor/app/EditorEvents.h`; the
  first is `ScriptReloadEvent {state: Compiling | Reloaded | Failed, language, files, milliseconds,
  instances, diagnostics}`.
* **Lua reloads publish it.** When the asset scan reports changed `.lua` files, the editor:
  1. publishes Compiling;
  2. reloads the files in Play mode, or compiles them without running them in edit mode or when no
     object uses them (`ScriptSystem::checkSyntax`). Syntax errors therefore show up when you save, not
     at the next Play;
  3. publishes Reloaded or Failed, with the time taken and the diagnostics.
* `ScriptSystem::reload()` now returns a `ReloadResult`: how many objects run the file, and the errors from
  compiling, re-running the file or a first `on_start`. An error raised by several objects is reported
  once.
* **Status bar**, after the shader progress:
  * "Compiling player.lua…"
  * "player.lua reloaded · 2 ms" (`status.ok` check), shown for 6 s
  * "player.lua: 1 error" (`status.error`), kept until the next reload. Clicking it opens the first error
    (D-050).

  The tooltip opens above the bar. It lists the files and whether running objects were reloaded, or the
  errors.
* `--debug-reload` runs on a copy of a project, because it writes scripts. It goes through: a new script,
  a syntax error, a reload in Play mode, a broken and then a restored `player.lua`, then an error left in
  the status bar for the screenshot. It logs every event.

## D-052 Grouped undo steps and undoable file changes (2026-11-29, M3 step 3, readiness item c)

* **Steps.** `EditorCommands::beginStep(name)` / `endStep()` make everything in between one named undo step:
  scene edits, commands and file changes. Steps nest, and the outermost name wins.
  * An edit that was in progress before `beginStep` becomes its own step.
  * Frames that end inside a step don't commit it.
  * Undo and redo wait until the step is closed.
  * An Assist proposal (D-044) will apply inside one step.
* **File changes are part of a step.** A step holds its scene delta plus a list of file operations. There are
  only two kinds:
  * a **move** (`from` → `to`; a file's `.meta` sidecar moves with it);
  * a **text write** (`before` / `after`; `nullopt` means the file didn't exist). Writes to the same file
    within one step merge, so typing in a Project Settings field stays one step.

  Undo reverses the file operations (last first), then restores the scene, so the asset refresh can rewrite
  moved paths first. Redo runs them in the opposite order.
* **What's recorded:**

  | Change | Recorded as |
  |---|---|
  | Asset rename | a move |
  | Delete | a move into `<project>/Library/Deleted/` |
  | New Folder / New Scene / New Script, Import, Create Prefab | a creation, which is a move *out of* the staging folder (undo moves the new file into staging, redo brings it back). Import of several files is one step |
  | Apply Prefab | the prefab file's text before and after, in the same step as the instances' scene delta |
  | Project Settings | `project.ayana`'s text before and after (the editor re-reads the project on undo) |
* **Deletes are staged, not trashed right away.** The file and its `.meta` stay in `Library/Deleted` while
  the step can still be undone. When the history is dropped (closing or opening a project, quitting), the
  folder goes to the OS Trash; it's emptied the same way on open in case the editor crashed.
  `Library/.gitignore` (`*`) keeps the editor's per-machine folder out of version control.
* **No echo steps.** Files written by undo / redo are flagged for the asset refresh that follows. A
  restored prefab then only refreshes the prefab cache, instead of merging into the instances and creating
  an "Update instances" step that would clear the redo stack.
* **Limits:**
  * Changes made while playing aren't recorded, as before.
  * Writing over an asset outside the editor isn't recorded; it's not an editor change.
  * If a file was changed outside the editor in the meantime, an undo that can't move it logs an error and
    continues.
* **Tests:** `ayana_editor_tests` is a new test executable. It builds `EditorCommands.cpp` against a bare
  Dear ImGui context, with no window and no GPU, and covers steps, nesting, creations, deletes and purging,
  renames, merged writes, and mixed scene and file steps. `--debug-file-undo` runs on a copy of a project and
  covers rename, delete, Project Settings and Apply Prefab undo and redo in the real editor.
* **Bug found by that check (fixed in its own commit):** applying a prefab from an instance renamed the
  other instances that still had the prefab root's old name. An instance root's name now never follows the
  prefab, like its Transform.

## D-053 The reflection manifest and the script API header (2026-11-29, M3 step 4, readiness item a)

* **One manifest, a build output.** `ayana_reflect.py` now also writes one JSON part per module
  (`--out-json`). `ayana_manifest.py` merges the parts into `build/<preset>/ayana-manifest.json` with every
  build (the `ayana_manifest` target, built by default). Part of the manifest's text:
  `{"format": "ayana-manifest", "version": 1, "modules", "enums", "types", "functions"}`.
  * **Types:** name, qualified name, component or struct, display name, attributes, doc comment, and source
    `file:line` (relative to the repository).
  * **Fields:** the type, both as written and resolved, the default value as written, attributes and doc
    comment.
  * **Functions:** group and name attributes, parameters with types and defaults, the return type, and
    whether the first parameter is the API `Context`.
* **Types are resolved at merge time,** because only then is every module's enum and struct known. A
  spelling becomes a kind:
  * scalars: `bool`, `int` / `uint`, `float` / `double`, `string`;
  * math and IDs: `vec2/3/4`, `quat`, `guid`, `entity`;
  * references: `enum` / `struct` with a `ref`;
  * containers: `list` / `optional` with an `element`;
  * `context`, or `unknown`.

  The merge runs with `--strict`: a reflected field or API parameter whose type the bindings can't
  represent fails the build, pointing at its `file:line`.
* **C++ stays the source of truth.** The engine still uses the compiled registry at runtime (D-032). The
  manifest is generated from the same parse, for tools: the M3 binding generator, and later M3-B's AI
  tools, language-server stubs and Flow nodes. Game code's types join the project's own manifest at hot
  reload (steps 9 and 12).
* **Doc comments** are the comment lines directly above a declaration or its annotation, as `//` or `///`
  lines (or a `/* */` block); separator lines like `// ----` are dropped. Otherwise a comment trailing the
  declaration on its line is used. Enum values get theirs too.
* **Attributes keep their JSON types:** `Min = 0` is a number, a flag like `Color` is `true`, and
  `Asset = Texture` is a string.
* **`AYANA_FUNCTION(...)`** marks a free function for the manifest; it gets no C++ registration code.
  Attributes:
  * `Group`: the table or type it belongs to in scripts (`Entity`, `scene`, `input`, `physics`, `game`,
    `audio`, `global`);
  * `Name`;
  * `Property` (with `Setter` on the setter), or `Method`;
  * `Hidden`, `Tooltip`, `DisplayName`, `Category`.

  A first parameter of type `Context&` is recorded as `"context": true` and left out of the script
  parameters.
* **The script API header** is `engine/scripting/include/ayana/scripting/Api.h`. It has 44 functions, one
  for each thing the Lua bindings did: every Entity property and method, plus `scene`, `input`, `physics`,
  `game`, `audio`, `print` / `warn` / `time`. Each takes an `api::Context` (the scene, physics, input,
  audio, and a `Host` for what only the runtime can do: spawn, destroy, sounds, restart).
  * The logic moved there unchanged from `ScriptSystem.cpp`, whose Lua functions are now thin calls.
  * A failing call sets `ctx.fail(message)`, and the binding raises it as a script error, so error texts
    and behavior are unchanged; the scripting tests and `--debug-platformer` / `--debug-play` pass.
  * `api::RaycastHit` is a reflected struct (the scripting module now runs `ayana_reflect`).
  * `vec()` stays a Lua-only helper.
  * Component data (`self.SpriteRenderer.fps`) stays registry-driven (D-035, D-048), so it isn't in
    `Api.h`.
* **Tests:**
  * `reflect_generator` covers doc comments, field types and defaults, functions (with `[[nodiscard]]`,
    defaults, `(void)`, missing names) and the JSON part.
  * The new `manifest` ctest covers the merger and checks the built manifest: modules, no unknown kinds,
    Transform's field kinds, `entity_play`'s parameters and defaults, `physics_raycast` returning an
    optional `RaycastHit`, the seven API groups, and a doc comment on every getter, method and library
    function.

## D-054 Bindings generated from the manifest; the C ABI (2026-11-29, M3 step 5, readiness item b)

* **One generator:** `tools/bindgen/ayana_bindgen.py`. It reads `ayana-manifest.json` and writes six files
  under `build/<preset>/generated/bindings/`, all of them build outputs (the `ayana_bindings` target).
  Adding an `AYANA_FUNCTION` or a component field updates every language.

  | File | What |
  |---|---|
  | `c/include/ayana/ayana_api.h`, `c/AyanaApi.g.cpp` | **The C ABI:** `AyanaApi`, a table of function pointers (`version`, `size`, `take_error`, the 44 API functions, typed get / set accessors for every component field), filled by `scripting::cApi()` (`CApi.h`) |
  | `lua/LuaApi.g.cpp` | **The Lua bindings** of the API: Entity properties and methods, the library tables, globals |
  | `luau/ayana.d.luau` | **Luau type definitions:** Entity, every struct and component, the libraries |
  | `csharp/Ayana.Engine.g.cs` | **C# wrappers** over the table: `Entity` properties and methods, component structs, `Scene`, `Input`, `Physics`, `Game`, `Audio`, `Engine` |
  | `cpp/include/ayana/module/Api.g.h` | **C++ wrappers** for gameplay modules |
* **C ABI conventions** (`AYANA_API_VERSION 1`):
  * Every function takes an `AyanaContext*` first (an `api::Context`).
  * An entity is a `uint64_t`: `generation << 32 | index`, and `AYANA_NULL_ENTITY` means none.
  * Strings are `{data, size}` UTF-8. Strings passed in are borrowed for the call; returned strings and
    lists live in a per-thread ring until a later call reuses the slot.
  * Vectors are plain float structs and enums are their index.
  * Optional parameters are pointers (null means none). An optional result is `bool f(..., T* out)`.
  * A failure records a message (`take_error` returns it once) and the call returns a default value.
  * `size` lets newer engines append functions without breaking older callers.
* **Component accessors cover** bool, ints, floats, strings, vectors, quaternions, enums and entities.
  Lists, nested structs (e.g. `MeshRenderer.material`) and Guids stay Lua / registry-only for now; they're
  added when C# needs them.
* **Lua is now generated.** The hand-written API glue in `ScriptSystem.cpp` is gone: the metatables call
  `lua::entityIndex` / `entityNewIndex` / `registerApi`, generated from the manifest, through a small
  internal interface (`src/LuaGlue.h`). What stays hand-written:
  * component access by name (registry-driven, D-035);
  * `vec()`, `game.state`, entity equality and `tostring`;
  * `e:add()`, which returns the component in Lua (the `CustomLua` attribute).

  Two new attributes cover other Lua details: `Varargs` (`print(a, b)`) and `Alias = log`. Behavior is
  unchanged: the scripting tests, `--debug-platformer` and `--debug-play` give the same results.
* **Luau types:**
  * enum fields are unions of their names (`"Box" | "Circle" | "Capsule"`);
  * `vec2` / `vec3` are `vector`, `vec4` / quaternions are `{x, y, z, w}`;
  * entity references are `Entity?`;
  * properties without a setter are `read` (`id`, `parent`);
  * every component is an optional property of `Entity`;
  * doc comments become `---` comments.
* **`ayana-luau-check`** (`tools/luau-check`) type-checks scripts against the definitions with
  Luau.Analysis (MIT, the same pinned Luau; it isn't linked into the editor or the player). Its output
  lines are `file:line:col: error: …`, which the Console parses (D-050). The M3-B2 code editor will reuse
  this setup.
* **Build graph:** the scripting library compiles code generated from the manifest, and one of the
  manifest's inputs is the scripting module's reflection. The dependencies are therefore file-level only;
  target-level dependencies between the manifest and module targets would form a cycle.
* **Tests:**
  * `capi` drives the table against a real scene (names, positions, optional results and parameters,
    lists, component fields, enums, errors) and the C++ module wrappers on top of it.
  * `luau_definitions` checks the Sandbox scripts plus `tests/luau/typed_api.lua`, a strict, typed use of
    the whole API.
  * `luau_definitions_catch_errors`: `tests/luau/bad_api.lua` must report exactly its 5 mistakes.
  * `csharp_bindings` (when .NET is on) compiles `Ayana.Engine.g.cs` with warnings as errors, in a
    project the build configures into the build folder.

## D-055 Headless playtests (2026-11-29, M3 step 6, readiness item d)

* `ayana-player --headless` runs a scene without a window, GPU device or audio (`runtime/Headless.cpp`), so
  it works in CI on every platform, and later for M3-B's AI playtests. Options: `--project`, `--scene`,
  `--max-seconds N` (simulated time, default 10), `--seed S`, `--watch EXPR` (repeatable),
  `--hold KEY@START[-END]` (repeatable scripted input), and `--report json` (stdout) and / or
  `--report-file PATH`.
* **Deterministic** means the same options give a byte-identical report, on the same build. Results across
  CPUs or compilers are not promised. What makes it deterministic:
  * a fixed 1/60 s step for scripts, the scene and physics;
  * `time()` returns the simulated time (`api::Context::simulatedTime`, `ScriptSystem::setSimulatedTime`);
  * `math.random` is seeded (`ScriptSystem::seedRandom`), because Luau otherwise seeds it from the clock
    and a pointer;
  * input comes only from `--hold`, fed through `InputState` as key events;
  * there is no audio.

  A 2D game camera is sized as if for a 1280×720 window, so `game.view_size()` has a value.
  `game.restart()` reloads the scene, as in the player, and the report counts restarts.
* **Watches** are evaluated at the end. Three forms:
  * `Name.path` evaluates `scene.find("Name").path` in the Console Lua environment, so API properties and
    component fields work (`Player.position`, `Player.SpriteRenderer.fps`);
  * `Name.script.var` reads a top-level variable of the object's script environment;
  * `=expr` evaluates any Lua expression (`=game.state.score`).

  Values are JSON (`ScriptSystem::evaluateJson` / `scriptVariableJson`): numbers, booleans, strings,
  vectors as `[x, y, z]`, entities as `{"entity": name}`, tables as objects or arrays. A watch that fails is
  `{"error": …}`.
* **The report** (`"format": "ayana-playtest"`, version 1) has project, scene, seed, step, frames, seconds,
  exit reason, restarts, error and warning counts, the watches, and every log entry with its simulated
  time and its Diagnostic when located (D-050).
* **Exit codes:** 0 ran with no errors logged, 1 errors were logged, 2 the run couldn't start (no project
  or scene, bad options).
* **Output:** the log goes to stderr in this mode (`ConsoleLogSink::sendAllToStderr`), so stdout carries
  only the report.
* **Test:** the `playtest` ctest (no GPU) runs the Sandbox with scripted input twice and requires identical
  reports. It also checks the content (frames, movement, watches of each kind), that a different seed
  changes `math.random`, that a project whose script fails reports exit 1 with the error's file and line,
  and that bad options exit 2.
* A first version of that test jumped mid-run and the player "didn't move". That was the game, not the
  playtest: landing on a slime respawns the player. The test now jumps after the run.

## D-056 Hosting .NET (2026-11-29, M3 step 7)

* **Native host:** `engine/scripting/dotnet` builds `ayana_dotnet` (`dotnet::Host`), only when
  `AYANA_ENABLE_DOTNET` is on. It works in three steps:
  1. nethost's `get_hostfxr_path` finds hostfxr, from `DOTNET_ROOT` or the global install. If neither has
     one, it falls back to the .NET root of the SDK the build used (`AYANA_DOTNET_ROOT`), e.g. a per-user
     `~/.dotnet` (D-049).
  2. `hostfxr_initialize_for_runtime_config` starts .NET from `Ayana.Runtime.runtimeconfig.json`. The
     runtime is framework-dependent: the installed Microsoft.NETCore.App 11.
  3. `load_assembly_and_get_function_pointer` with `UNMANAGEDCALLERSONLY_METHOD` gives function pointers
     to static C# methods.

  nethost is the SDK pack's static library (MIT; `NETHOST_USE_AS_STATIC` and `advapi32` on Windows).
* **One runtime per process.** .NET can't be unloaded, so the first `start()` wins and later hosts for
  the same folder reuse it. Game code will be reloaded in collectible `AssemblyLoadContext`s (step 9), not
  by restarting .NET.
* **The managed code** lives in `managed/`, in two projects that share `Directory.Build.props`: net11.0,
  nullable on, unsafe allowed, warnings as errors, XML docs required.
  * `Ayana.Engine` compiles the generated `Ayana.Engine.g.cs` (D-054). It is what scripts will reference.
  * `Ayana.Runtime` holds the entry points (`Host.Initialize(AyanaApi*, context)` checks the table's
    version and size, then stores it) and `EnableDynamicLoading`, which writes the runtimeconfig.
* **CMake builds the managed code** with `dotnet build` (the `ayana_managed` target) into
  `build/<preset>/bin/managed`, next to the executables. It passes `AyanaObjDir`, so `obj/` stays in the
  build tree, and `AyanaBindingsDir`. It rebuilds when the C# sources or the generated bindings change.
* **Entry points** are `[UnmanagedCallersOnly]` and never let an exception escape, because that would end
  the process. They catch it and report it through the Console. Engine errors reach C# as a
  `ScriptException` (from `take_error`).
* **Test:** `dotnet_host` starts .NET, connects C# to a real scene through the C ABI, and calls
  `Host.Ping`. C# renames the entity through the API and prints through the Console ("Hello from C#: Crate
  (C#) at <1 2 0> (.NET 11.0.0)"). The test also checks that an engine error inside C# comes back as a
  caught `ScriptException`, that a second host reuses the runtime, and that a missing method is an error.
* **Not yet:** script classes, game assemblies and the editor / player integration (step 8), hot reload
  (step 9), NativeAOT (step 10).

## D-057 C# gameplay scripts (2026-11-29, M3 step 8)

* **Model:**
  * A C# script is a class deriving from `Ayana.Behaviour`, attached with the reflected `CSharpScript`
    component (`className`, `enabled`, `properties` overrides), like Lua's behaviour scripts (D-049).
  * Callbacks: `OnStart`, `OnUpdate`, trigger / collision enter / exit.
  * `Behaviour.Entity` is a `ref readonly` property: `Entity` is a struct, and this lets
    `Entity.Name = "x"` compile (a plain property would hit CS1612).
* **Script properties:** public fields of type float, double, int, bool, string, `Vector2` or `Vector3`
  (private fields with `[Expose]`; `[Hide]` excludes one). They map onto the existing `ScriptProperty`
  overrides (D-035), so the Inspector, prefab overrides, undo and scene files need no new code. The
  Inspector's property rows are now shared by Lua and C# (`drawPropertyOverrides`).
* **Runtime: C# rides on the Lua ScriptSystem.** `ScriptSystem::Listener` gets `scriptsStarted`, `update`,
  `spawned`, `destroying` and `physicsEvent`. `dotnet::CSharpScripts` implements it, so both languages
  share:
  * one frame order (C# after Lua for each callback);
  * one API context (also used by the C ABI);
  * one destroy queue, and spawned copies start their C# scripts too;
  * one set of physics events.
* **Managed side** (`Ayana.Runtime/GameScripts.cs`):
  * The game assembly is loaded from bytes, PDB included, into a collectible `AssemblyLoadContext`. That
    context resolves `Ayana.Engine` to the runtime's own copy: hostfxr loads component assemblies into an
    isolated context, so falling back to the default context failed with a `ReflectionTypeLoadException`.
  * It describes the classes as simple text lines and creates and runs the instances.
  * An exception is reported with the first stack frame that has a source file (`log_error_at`, a new
    `NoLua` API function) and pauses that script.
  * Errors before C# is connected to the engine go to stderr.
* **Discovery by reflection, for now.** The plan (D-049) put a Roslyn source generator here. Reflection is
  enough for JIT, and a generator needs a pinned `Microsoft.CodeAnalysis` package that matches the SDK's
  compiler. The generator moves to step 10, where NativeAOT needs trim-safe registration.
* **Building the game code** (`dotnet::buildGame`):
  * It writes `<project>/Library/Game/Game.csproj`, per machine and ignored by git (`Library/.gitignore`).
    The project compiles `Assets/**/*.cs` and references `Ayana.Engine.dll` (not copied), and it's
    rewritten only when its text changes.
  * It runs `dotnet build`, the build's SDK or the one on the PATH, and parses its output into
    Diagnostics (D-050).
  * Output: `Library/ScriptAssemblies/Game.dll`.
  * Times on this machine: about 1–2.5 s for a first build, under 0.4 s when nothing changed.
  * `gameAssemblyStale` compares the newest `.cs` (and `Ayana.Engine.dll`) with `Game.dll`.
* **The editor**
  * **When it builds:** on project open, when a `.cs` file changes, before Play, and from Run > Compile
    C# Scripts. Each build publishes `ScriptReloadEvent`s for the status bar ("C# scripts: 2 errors")
    and logs located errors.
  * **Play refuses to start** over compile errors (Unity does the same), with a message.
  * **After a failed build** it doesn't rebuild until a file changes.
  * **While playing**, `.cs` changes are built on Stop; hot reload is step 9.
  * **Inspector:** a class picker instead of the text field (`className` is `Hidden`), the C# badge, and
    the shared property rows.
  * **`.cs` files are Script assets** with `.meta` Guids (readiness item g). Every place that assumed
    Script meant Lua now checks the extension: the Lua reload, the Lua Script picker, the Assets panel
    tile ("C#" in `icon.csharp`), the palette, dropping a script on an object (which adds a C# Script for
    the file's class), and the external editor.
* **The player** loads `Game.dll` when the project has C# scripts (`runtime/CSharpGame.h`), in both the
  windowed and headless paths. It doesn't need the SDK. `--build-scripts` builds first when the SDK is
  there. Without .NET support built in, it runs the Lua scripts and warns.
* **Tests:**
  * `csharp_scripts` writes a project with `.cs` files, builds it, and checks:
    * the classes and properties ([Expose], [Hide]) and the Inspector overrides;
    * OnStart and OnUpdate (rotation and tag);
    * spawning and self-destroying from C#;
    * a NullReferenceException at its file and line, paused after the first;
    * a compile error parsed as CS1002 at its line.
  * `playtest_csharp` runs that project in the headless player and checks the overrides from the saved
    scene, the rotation and the tag.
  * `--debug-csharp` covers, in the editor: the build on open, Play with an override, a broken save →
    located errors and "Failed", and Play refused.

## D-058 C# hot reload (2026-11-29, M3 step 9)

* **Saving a `.cs` file builds in the background.** `std::async` runs `dotnet build`, and the editor checks
  every frame whether it has finished. A save during a build queues one more build. On the main thread,
  the result:
  * logs located errors;
  * publishes `ScriptReloadEvent`s (Compiling, then Reloaded or Failed, with the time);
  * then hot-reloads while playing, or reloads the classes for the Inspector otherwise.

  The synchronous build (project open, Play, Run > Compile C# Scripts) first waits for a background build
  in flight.
* **Hot reload** (`GameScripts.ReloadGame`, `CSharpScripts::reloadGame`):
  1. Load the new assembly. If that fails, nothing changes and the old code keeps running.
  2. Capture every instance's fields: the class's own fields, any visibility, except readonly and
     compiler-generated ones.
  3. Drop the instances and unload the old `AssemblyLoadContext`.
  4. Recreate each instance on the same object, with `Started` kept, so `OnStart` doesn't run again.
  5. Restore the fields by name.

  How fields carry over:
  * Values carry when the field's type is unchanged and comes from the framework, `System.Numerics` or
    `Ayana.Engine`. Those types are the same objects across reloads, unlike the game's own types.
  * The game's enums are matched by member name, else by value, so reordering an enum keeps the meaning.
  * References to the game's own classes, fields whose type changed, and new fields get the new code's
    initializer.
  * Static fields start over.
  * Scripts that paused on an exception run again.
  * Instances whose class is gone are dropped with a warning. Their object stays without the script until
    Stop.
* **A failed build while playing** leaves the last good build running. The errors are in the Console and
  the status bar.
* **Invariant culture.** `Host.Initialize` sets `CultureInfo` to invariant for scripts, so numbers format
  the same on every machine (headless reports, saves). A test caught "0,3" on a machine with a comma
  locale. Code that wants a locale passes one.
* **Measured on this machine:**
  * a background rebuild takes about 300–450 ms;
  * the swap itself takes about 2.5 ms;
  * the longest frame while building was 17 ms (vsync).

  An earlier "100 ms" reading was the frames right after Play starts, not the build.
* **Unloading is verified.** `GameScripts.OldContextsAlive` forces collections and counts the unloaded
  contexts still alive. The test requires 0 after a reload, i.e. nothing holds on to the old code.
* **Tests:**
  * The `csharp_scripts` hot reload case: v1 counts and has an enum, a static, a removed class and a class
    that throws. v2 changes the behaviour, adds a field, reorders the enum and fixes the throwing class.
    After the reload it checks the count, the enum by name, the new field's initializer, the statics, the
    fixed script running again, the dropped class, no second `OnStart`, and no old context alive.
  * `--debug-hotreload` in the editor: Play, save v2 while playing (built in the background, applied with
    the rotation continuing and the Speed override kept), then a broken save (the game keeps running v2).
    It also checks the longest frame while building.
* **Hot reload of C++ modules** is step 12.

## D-059 NativeAOT for the player (2026-11-29, M3 step 10)

* **One native library per game.** `dotnet::publishNativeGame` writes `<project>/Library/Native/AyanaGame.csproj`
  and runs `dotnet publish -c Release -r <rid>` with `PublishAot` and `NativeLib=Shared`. The project
  references `Ayana.Engine`, `Ayana.Runtime` and the project's `Game.dll`. The output is
  `Library/Native/<rid>/<lib>AyanaGame<ext>`: the .NET runtime, Ayana's managed assemblies and the game code
  in one file, with no .NET install needed to run it.
* **Exports.** The runtime's entry points carry `[UnmanagedCallersOnly(EntryPoint = "ayana_…")]`, which
  hostfxr ignores. `UnmanagedEntryPointsAssembly Include="Ayana.Runtime"` exports them from the native
  library. `GameScripts.LoadStaticGame` finds the compiled-in `Game` assembly, because NativeAOT can't load
  assemblies at runtime, so there is no hot reload there. `InvariantGlobalization` matches the scripts'
  invariant culture (D-058).
* **No source generator** (a change from D-049 / D-057). `TrimmerRootAssembly Include="Game"` keeps every
  script class, constructor and field through trimming, so the runtime's reflection-based discovery,
  creation and property assignment work unchanged under NativeAOT. Scripts are small, so the size cost is
  small; the test project's library is about 2 MB. This needs no Roslyn package pinned to the compiler.
  `IL2104` (the runtime's own trim notice) is suppressed in the publish project only. Revisit if a game's
  code becomes large enough for trimming to matter.
* **One `CSharpScripts`, two sources of functions.** It resolves its entry points either through hostfxr
  (`dotnet::Host`, JIT) or through `dlsym` / `GetProcAddress` on the native library (`NativeLibrary`).
  Connecting C# to the engine (`ayana_initialize` with the C ABI table) is the same call in both.
* **The player:** `--csharp auto|jit|aot`. Auto, the default, uses the native library when it's at least as
  new as `Game.dll` and the managed runtime, otherwise the hosted runtime. `--build-scripts` with `aot`
  publishes first when the library is stale.
* **Costs:**
  * The first publish took about 60 s on this machine, mostly downloading the ILCompiler package from
    NuGet once.
  * Later publishes take 3–5 s.
  * Under NativeAOT, an exception reports the script's class name instead of a file and line (no PDB at
    runtime).
* **Platforms:** verified on macOS here and on Linux in CI (which needs `zlib1g-dev` for the native link).
  Windows, iOS and consoles use the same entry points; packaging them is M5. The editor always uses the
  hosted runtime, for hot reload.
* **Test:** `playtest_csharp_aot` (not on Windows) runs the C# test project under the hosted runtime, then
  publishes it with NativeAOT and runs it again. The watched values must be identical, and the log must
  show the native library was used.

## D-060 C++ gameplay modules (2026-11-29, M3 step 11)

* **One protocol for C# and C++.** The C exports C# already speaks (`ayana_initialize`,
  `ayana_load_static_game`, `ayana_create`, `ayana_start_all`, `ayana_update_all`, `ayana_physics_event`,
  `ayana_entity_destroyed`, `ayana_destroy_all`, `ayana_instance_count`, `ayana_free_text`; D-057, D-059)
  are exactly what a C++ module exports.
  * The engine side moved out of `dotnet::CSharpScripts` into `scripting::BehaviourRuntime`. It is driven by
    a resolver (the method or export name to a function pointer) and a component reader (C# Script or C++
    Script), and is a `ScriptSystem::Listener`.
  * `CSharpScripts` is now a thin subclass (hostfxr or NativeAOT resolvers) with the same API.
  * `ScriptSystem` takes several listeners, so Lua, C# and C++ run in one game, in that order for each
    callback.
  * `NativeLibrary` moved to scripting too, and gained `close()` (C++ modules can be unloaded; NativeAOT
    libraries can't).
* **The module SDK** (`sdk/module/`, staged into `build/<preset>/sdk` with the generated `ayana_api.h` and
  `ayana/module/Api.g.h`):
  * `Module.h`: `Behaviour` (an `Entity` plus virtual callbacks), and `Property`, built from a member
    pointer of type float, double, int, bool, `std::string` or `Vec3`, otherwise a `static_assert`.
    `AYANA_BEHAVIOUR(Type, AYANA_PROPERTY(Type, field)...)` registers a class from a static initializer.
  * `ModuleMain.cpp`: the protocol exports, compiled into every module by `ayana_add_module`. On
    initialize it binds the API table and turns engine errors into `ScriptError` exceptions. A callback
    that throws pauses its script and is reported (`engine::error_at` without a file, which logs a plain
    error; `log_error_at` no longer prints a stray ": " for an empty file).
  * `AyanaModuleConfig.cmake`: `find_package(AyanaModule)`, then `ayana_add_module(Game)`. That globs
    `Source/**/*.cpp|h`, builds a shared library with hidden visibility, C++20 and warnings on, and puts it
    in `AYANA_MODULE_OUTPUT_DIR`.
* **Modules link no engine library** (D-049). They use the engine only through the C ABI table, so a
  module is a small library with no duplicated engine state, which also keeps reloading simple (step 12).
* **Building** (`scripting::buildNativeModule`): CMake configures `Source/` once into
  `Library/Build/Native`, using the engine build's own CMake, Ninja and C++ compiler
  (`AYANA_CMAKE_COMMAND` / `MAKE_PROGRAM` / `CXX_COMPILER`), in RelWithDebInfo, then `cmake --build`. The
  compiler output is parsed into Diagnostics, and the library lands in
  `Library/Modules/<lib>Game<ext>`. A first build takes about 1.5 s on this machine.
* **Loading** (`scripting::NativeModule`): the built library is copied to
  `Library/Modules/Loaded/Game-<pid>-<n><ext>` and loaded from there. The build can then replace the
  original, even on Windows, while a copy runs, which step 12's hot reload needs. Unloading destroys the
  instances, closes the library and deletes the copy. Copies left by earlier runs are removed on the next
  load.
* **Editor:**
  * `Source/` isn't an asset folder, so the twice-a-second rescan checks its newest write time.
  * A change starts a background build, but not again after a failed build until a file changes.
  * The module is built on project open and before Play; compile errors refuse Play.
  * Run > Build C++ Module.
  * `ScriptReloadEvent`s ("C++ module: 1 error"), located Console errors.
  * A build made while playing loads on Stop (until step 12).
  * The Inspector's C++ Script picker shares its code with the C# one (`drawScriptClass`) and has a C++
    badge.
  * Closing a project unloads its module.
* **Player:** `runtime/CppGame.h` loads the module when the project has `Source/`, windowed and headless.
  `--build-scripts` builds it first when it's stale.
* **Tests:**
  * `cpp_modules` (CMake + compiler, so it's not in the unit test binary) builds a project and checks:
    * classes and property defaults, and Inspector overrides;
    * onStart and onUpdate (rotation and tag), spawning and self-destroying;
    * an engine error and a C++ exception, each reported once and pausing its script;
    * a located compile error.
  * `playtest_cpp` runs that project in the headless player.
  * `--debug-cpp` covers, in the editor: build on open, Play, a broken edit built in the background with a
    located error, and Play refused.

## D-061 C++ hot reload (2026-11-29, M3 step 12)

* **State crosses as text, through registered fields.** C++ has no reflection of arbitrary members, and a
  rebuilt class may have a new layout, so objects can't move between builds. Two optional protocol exports
  carry the state instead:
  * `ayana_capture_state()` (old build) writes, per instance, its entity, started flag, class and every
    registered field;
  * `ayana_restore_state(text, &dropped)` (new build) recreates the instances, sets the fields and keeps
    `started`, so `onStart` doesn't run again.

  Registered fields are the Inspector's `AYANA_PROPERTY`s, plus a new `AYANA_STATE(Type, field)` (a
  `Property` with `inspector = false`) for state that should survive a reload without appearing in the
  Inspector. Unregistered members start from their initializers. Module statics start over, because it's
  a new library. Classes that are gone are dropped with a warning, and scripts that paused on an error run
  again.
* **The swap** (`NativeModule::reload`):
  1. Open the new build next to the running one, from its own unique copy (D-060). If it fails, nothing
     changes.
  2. Capture the old build's instances.
  3. Unload the old build: destroy its instances, `dlclose`, delete its copy.
  4. Attach the new build to the same `ScriptSystem` (its listener and API context) and restore.
* **The slow part runs off the main thread.** Opening a newly written library costs about 60–90 ms the
  first time macOS sees the file, presumably checking the new code, and about 0.6 ms after. In the editor
  the first swap took 370 ms on the main thread. `NativeModule::prepare()` (copy, `dlopen`, describe) now
  runs on the build thread right after a successful build, and the main thread only swaps: 0.5–1.2 ms.
* **The compiler runs at lower priority.** The background CMake build runs under `nice -n 10` on macOS
  and Linux, so the compiler yields to the running game. Measured while building and reloading: vsync
  frames (17 ms) in most runs; in about one run in three, a single 31–32 ms frame. Probably the
  background `dlopen` briefly holding the loader lock, but not investigated further. Fine for development
  hot reload.
* **Editor:** a C++ build that finishes while playing hot-reloads. The status bar shows "C++ module
  reloaded · N ms" with the instances kept, and the Console logs the build and swap times separately. A
  failed build leaves the game running the old one. The earlier load-on-Stop is gone.
* **Tests:**
  * The `cpp_modules` hot reload case: v1 has a counter, a float total, an overridden label, a static, a
    class that will be removed and a class that throws; v2 changes the logic and adds a state field.
    After the reload: the count, total and override are kept, the new field has its initializer, statics
    start over, `onStart` doesn't run again, the gone class is dropped (warned), the thrower runs its
    fix, and the old copy is deleted. A reload whose build is missing keeps the running one.
  * `--debug-cpp-hotreload` in the editor: Play, save a new `Spinner.cpp` while playing (applied with the
    speed override kept and the rotation continuing), then a broken save (the game keeps running). It
    also reports the longest frame while building.
* **Not covered:** a crash inside module code (a bad pointer) still takes the editor down. Isolating it
  would need a separate process. Breakpoints in reloaded code are step 15.

## D-062 Editor UI for C# and C++ scripts (2026-11-29, M3 step 13)

* **Templates** (`editor/app/ScriptTemplates.cpp`):
  * **C#:** a `Behaviour` with a `Speed` property, `OnStart` printing and an empty `OnUpdate`, in
    `Assets/Scripts/` or the Assets panel's current folder.
  * **C++:** a `Behaviour` with a `speed` property, registered with `AYANA_BEHAVIOUR`, in `Source/`.
    The first one also writes the project's `Source/CMakeLists.txt` (`find_package(AyanaModule)` +
    `ayana_add_module(Game)`).
* **Names** are the selected object's name as a PascalCase identifier ("Coin (1)" → `Coin1`), else
  `NewScript` / `NewBehaviour`, made unique with 2, 3, …. A C# file's class has the file's name, which the
  Hierarchy drop relies on (D-057).
* **Where:**
  * Create > Script > C# Script / C++ Behaviour, no longer placeholders (D-026), creates the file and
    attaches the component to the selected object.
  * The Assets menu has Create C# Script, Create C++ Behaviour and Show C++ Source.
  * The Assets panel's right-click menu has New C# Script and New C++ Behaviour.
  * An empty C# or C++ Script component has a "New Script" button in the Inspector, like Lua's.
* **Every creation is one undo step,** files included (`recordCreated`, D-052). Undoing the first C++
  Behaviour also removes the module's CMakeLists. When a project no longer has a module (deleted or undone),
  the rescan unloads it and clears the C++ class list.
* **A new script builds right away:** C# through the asset refresh, C++ through `startCppBuild`. The
  Inspector shows the class as "(not found)" for the second or so until the build lands.
* **Still for later:** Attach Debugger (step 15); Shader (Slang) and the other non-M3 placeholders.
* **Test:** `--debug-scripts-ui` on a copy of the Sandbox:
  * Create > Script > C# Script on Coin (1): the file, the component, the background build, the class.
  * Then C++ Behaviour: CMakeLists, `.cpp`, the background module build, the class.
  * One undo removes the whole C++ step.
  * Play runs the C# template ("Coin (1) started").

## D-063 The C# 2D platformer template (2026-11-29, M3 step 14)

* **The same game, in C#.** The Sandbox's six Lua scripts are ported to C# in `samples/PlatformerCS/Assets/Scripts`
  (`PlayerController`, `CoinPickup`, `Slime`, `Goal`, `CameraFollow`, `Hud`) with the same rules, tuning and
  frame order.
  * Lua's shared `game.state` becomes a static `GameState` class. `PlayerController.OnStart` resets the
    score, as Lua's new VM does on `game.restart()`.
  * Per-object tuning stays as public fields (`Speed`, `JumpSpeed`, `StompBounce`; the slimes' `Speed`).
* **A template overlay, not a copy.** The Sandbox's 800 KB of art and sound aren't duplicated.
  `samples/PlatformerCS` holds only:
  * the C# scripts;
  * the scene and prefabs, converted (each `LuaScript` block becomes a `CSharpScript` with the class name,
    generated by `tools/gen_platformer_cs.py`);
  * a `remove.txt` listing the Lua scripts;
  * a README.

  The Hub's "2D Platformer (C#)" template copies the Sandbox, then `assets::applyProjectOverlay` copies the
  overlay over it and deletes the listed paths with their `.meta`. Prefab and asset Guids stay the
  Sandbox's, so references hold.
* **`copyProjectFolder` no longer copies `Library/`.** It's a per-machine cache (D-052, D-057, D-060), and a
  template copy shouldn't carry another machine's builds.
* **Hub:** four templates. `--debug-hub` now looks templates up by name; adding one had silently shifted
  the 3D Showcase case onto the C# template. It also creates a C# platformer and checks: no `player.lua`,
  `PlayerController.cs` present, 23 objects with a C# Script, all six classes built.
* **Proof that it plays the same** (`platformer_cs` ctest, `tests/playtest/test_platformer_cs.py`):
  * It builds both projects the way the Hub does and plays them headless with the same input: run right
    with three jumps, which collects coins.
  * It compares the score (read from the HUD digits' sprite frames, which works in both languages), the
    coins left, the restarts and the player's position.
  * On this machine the Lua, C# (JIT) and C# (NativeAOT, not on Windows) runs agree exactly: score 3, 13
    coins left, position (8.2516, 0.4999).
  * The test takes the Lua scripts from git HEAD when it can, so local experiments with the sample (this
    working copy has `jump_speed = 15`) don't break the comparison.

## D-064 Attach Debugger and Wait for Debugger (2026-11-29, M3 step 15)

Ayana ships no debugger and no debug adapter. The user's IDE attaches to the process that runs the game code:
the editor in Play mode (C# runs in its hosted .NET runtime, C++ modules are loaded into it) or `ayana-player`.

* **Run > Attach Debugger (F5)** writes `<project>/.vscode/launch.json` with attach configurations for the
  editor's process id: `coreclr` for C# (VS Code's C# extension; also how Rider and Visual Studio attach),
  CodeLLDB's `lldb` for C++ on macOS and Linux, `cppvsdbg` on Windows, plus "pick a process" variants for
  the player. It copies the id to the clipboard and opens the project folder with the script editor's program
  from Preferences > External Tools. A launch.json that Ayana didn't write (no marker on its first line) is never
  changed: the configurations go to the Console instead.
* **Run > Wait for Debugger** makes Play set everything up (scene copy, physics, script instances' runtime)
  and hold before `OnStart` until a debugger is attached, so a breakpoint in `OnStart` is hit. The editor stays
  responsive; the play banner shows "Waiting for debugger" with the process id; Stop cancels; turning the
  option off starts the scripts without one.
* **Detection:** native debuggers through the OS (`P_TRACED` from `sysctl` on macOS, `TracerPid` on Linux,
  `IsDebuggerPresent` on Windows; `core/Debugger.h`), managed ones through `Debugger.IsAttached` via a new
  optional protocol entry point, `ayana_debugger_attached` (D-060). Either one ends the wait.
* **ayana-player --wait-for-debugger [--debugger-timeout S]** does the same for the player (and headless runs:
  the wait is wall-clock time before the first simulated frame, so reports stay deterministic). The first start
  only; `game.restart()` doesn't wait again.
* The C# game code is a Debug build with portable PDBs, loaded from bytes with its symbols (D-058), so
  breakpoints bind and rebind after a hot reload.
* Tested: `debugger_wait` (ctest: the timeout path everywhere; launched under lldb / gdb where installed, the
  wait ends at once) and `--debug-debugger` in the editor (on a C# project copy: the hold, launch.json, the
  release). Attaching lldb to a waiting player was checked by hand on macOS. Attaching VS Code's coreclr
  debugger was verified by the owner on 2026-11-30 (macOS): breakpoints in game scripts stop, and Wait for
  Debugger releases Play when it attaches.

## D-065 M3 close-out: the project manifest, the C# API reference, Open C# Project (2026-11-29, M3 step 16)

* **The project manifest** (readiness item a). The editor writes `<project>/Library/ayana-manifest.json` each
  time the C# game code or the C++ module loads or hot-reloads (and only when its text changes): the engine's
  manifest (embedded whole) plus a `scripts` list of the game code's classes with their properties, types and
  defaults, by language (`"format": "ayana-project-manifest"`, version 1). D-053 promised this; the M3 audit at
  close-out found it missing, so step 16 added it. Lua script properties aren't in it yet: they are declared by
  running the script, which the editor does only in Play mode.
* **The C# API reference** `docs/api/csharp.md` is generated by `tools/bindgen/ayana_apidocs.py` from the same
  manifest and model as the bindings, plus the doc comments in `Behaviour.cs`. It is committed, so it reads on
  GitHub, and the `csharp_api_docs` test fails with the command to regenerate it when the API or its comments
  change. IDEs get the same comments from `Ayana.Engine.xml` next to `Ayana.Engine.dll`.
* **No `Library/Api/` copy of the generated stubs** (planned in D-049). The C# project references
  `Ayana.Engine.dll` with its XML docs, and C++ modules build against the staged SDK headers, so IDEs already
  see the API; the Luau definitions stay a build output (`generated/bindings/luau/ayana.d.luau`) until M3-B's
  language server needs them in the project.
* **Assets > Open C# Project** writes `Library/Game/Game.csproj` and opens it with the script editor's program:
  the project folder for VS Code-style editors (`code`, `code-insiders`, `codium`, `cursor`), the `.csproj` for
  others (Rider, Visual Studio), the system's handler when no script editor is set.

## D-066 The FileSystem panel (2026-11-29, after M3)

The Assets panel shows the asset database, so C++ sources (`Source/`, a CMake project, not assets: D-060),
`project.ayana` and the editor's `Library/` were invisible in the editor; New C++ Behaviour seemed to create
nothing. The **FileSystem** panel (like Godot's FileSystem dock) shows the project folder as it is on disk.

* **A tree, read lazily:** a folder is listed when it's expanded and re-read once a second while shown, so a
  large `Library/` costs nothing until opened. Folders first, then files, case-insensitive. `Library/` is drawn
  faint (a per-machine cache). The filter searches every name below the root except `Library/` (capped at 400).
* **Hidden by default:** `.meta` sidecars, dotfiles and OS clutter; the header's eye shows them.
* **Icons** by type, all from theme tokens: the language label in its color for code (C#, C++, H, Lua, as the
  Assets tiles do), the Assets panel's icon and color for scenes, prefabs, audio, models and shaders, then
  images, build files (CMake, csproj), data (JSON, YAML), text, binaries and archives.
* **Opening:** scenes and prefabs under `Assets/` open in the editor; code, text and build files in the script
  editor from Preferences > External Tools; images in the image editor; everything else (or with no tool set)
  in the system's default app. The context menu adds Show in Finder / Explorer, Copy Path, Copy Relative Path.
* **Not a file manager (yet):** no rename, move, delete or drag and drop; those stay in the Assets panel, where
  they are undoable (D-052).
* **Layouts:** a tab next to Assets in every preset; saved layouts that predate it put it next to Assets too.
* **New C++ Behaviour** brings the panel forward with the new `Source/<Name>.cpp` selected.
* Checked by `--debug-filesystem` (on a project copy).

Also: `managed/Directory.Build.props` now excludes `obj/` and `bin/` from compilation. An IDE building the managed
projects writes them next to the sources, and the CMake build then compiled their generated assembly
attributes twice (CS0579).

## D-067 A solution at the project root; Open C# Project opens the folder (2026-11-30)

Open C# Project handed `Library/Game/Game.csproj` to the system when no script editor was set. macOS opened it in
the VS Code window already running (another workspace), and the C# extension asked to add a project that isn't
part of the workspace.

* **Every C# build also writes `<project>/<folder name>.sln`** (Visual Studio's classic format) referencing
  `Library/Game/Game.csproj`, like Unity's generated solution. Opening the project folder in VS Code (C# Dev
  Kit), Rider or Visual Studio loads the game code with no prompt. It is regenerated with the `.csproj`.
* **Open C# Project** opens the **project folder** with VS Code-style editors (`code`, `code-insiders`, `codium`,
  `cursor`; the window that has it open, else a new one) and the **solution** with other editors. With no script
  editor set it uses `code` when installed, else the system opens the `.sln`.

## D-068 One menu style for every menu and context menu (2026-11-30)

Menus were Dear ImGui's defaults (small rows in the UI font, ImGui's own highlight, checks and arrows); only
the in-window main menus had a little styling. Every menu now follows STYLE.md section 7 and mockup 04 through
`ui::beginPopup` / `beginPopupContextItem` / `beginPopupContextWindow` / `beginMenu` / `beginMenuBarMenu` /
`menuItem` / `menuSeparator` / `menuHeading` (`editor/app/Widgets.h`):

* a card with radius 6, 5px padding, a 1px border and a soft shadow; at least 180px wide;
* 26px rows, the label in Inter 13 (`text.secondary`), the shortcut right-aligned in JetBrains Mono
  (`text.muted`), a chevron for submenus, an accent check for checked items, disabled rows in `text.faint`;
* the highlight in `menu.highlight` with `menu.highlight.text` (dark: the neutral hover; light: near-black with
  white text), radius 4, inset from the card;
* separators as 1px hairlines inset 6px; section labels small, uppercase, `text.muted`.

They wrap ImGui's popups and menu items, which still do the hit-testing, keyboard navigation, hover-to-open
submenus and closing; ImGui's own drawing of the row is made invisible and the row is drawn on top. All call
sites use them (Hierarchy, Assets, FileSystem, Inspector, Scene view chips, top bar, Project Hub, Add Tab), so a
new menu gets the style by using `ui::`. Icon-button and panel-header tooltips no longer draw over an open menu.
`--debug-menus` opens the Hierarchy's context menu and a submenu for screenshots.

## D-069 Panel tabs: icon, title, close; 2px corners (2026-11-30, the owner's change)

Every dock tab is now [icon] [title] [×]:

* **Every tab shows its close button,** not only the selected one or the hovered one, and ImGui's close hit
  area is active on every tab (`TabCloseButtonMinWidthUnselected = -1`). Unselected tabs draw the × in
  `text.faint`, the selected one in `text.muted`; both brighten on hover.
* **No six-dot grip** before the icon, on docked tabs and floating windows' titles: the whole tab is the drag
  handle, as in other editors.
* **Tab corners are 2px** (`radiusTab`; STYLE.md had 6).
* All tabs use one width formula (`tabs::tabWidth`); the title's font decides the rest.
* Titles and dividers: superseded by D-070.

STYLE.md's tab rules are updated to match.

## D-070 Compact, VS Code-like panel headers (2026-11-30, the owner's change)

* **The header strip is 24px** (STYLE.md had 36), a third lower, and the tab fills it (24px; it was a 30px tab
  on the strip's bottom edge). Comfortable density no longer grows tabs.
* **Tab titles are 11.5px Inter SemiBold on every tab,** selected or not (the selected tab is told apart by its
  background, outline and brighter text); icons 13px, the close glyph 12px.
* **No dividers between tabs.**
* **Header actions** (view toggles, ⋮, maximize, close, the "+" add tab) are 20px buttons with 13px icons.

D-069's [icon] [title] [×] tabs, close buttons on every tab and 2px corners stay. Inter Bold, added for the
active tab in D-069, is removed again.

## D-071 The active tab runs into its panel (2026-11-30, the owner's change)

As in VS Code, the active tab is the panel content's own background (`bg.panel`, not `bg.tab.active`), spans
the whole header strip from the card's top edge, and covers the strip's bottom line, so tab and content read as
one surface; it keeps a 1px outline on its top and sides. Inactive tabs stay flat on `bg.tabstrip`.

## D-072 Tabs start at the panel's edge and touch (2026-11-30, the owner's change)

Dear ImGui starts a dock node's tab bar `FramePadding.x` in from its edge, and uses the same padding to place
each tab's close button. The dock chrome's tab frame padding is now 0 (`tabs::kFramePaddingX`): the first tab
starts at the panel's left edge (its top-left corner follows the card's rounded corner), and ImGui's close
button sits at the tab's right edge. Each drawn tab also covers the 4px ImGui leaves before the next tab, so
tabs touch like VS Code's and the × keeps a margin. `--debug-tabs` clicks the × drawn on an inactive tab and
checks that the panel closes (and logs the first tab's distance from the edge: 1pt, the border).

## D-073 Side panels' borders; a thin, neutral splitter (2026-11-30, the owner's change)

* **The Hierarchy and Inspector lost their card outline.** A window alone in a node of the main dock space has
  `DockIsActive == false` in Dear ImGui, and `Panel::begin` took that for "floating" and gave the window an
  opaque `bg.panel` background, which covered DockChrome's outline. A panel is now floating only when it isn't
  in a dock node, or is alone in a floating one.
* **The splitter between panels** is drawn like VS Code's sash: ImGui still hit-tests and resizes (its fills,
  `Separator*` around `DockSpace()` and `ResizeGrip*` in the dock chrome style, are transparent), and
  DockChrome draws a 3px rounded bar in the middle of the 6px gap, short of the cards' corners, only while it's
  hovered (`text.faint`) or dragged (`text.muted`): the theme's own neutral gray, never the accent. The
  splitter's ID is recomputed the way ImGui makes it; `--debug-tabs` checks that it matches ImGui's hovered ID.

## D-074 An Unreal-like Scene view toolbar (2026-11-30, the owner's change)

The Scene view had four wide chips (projection, pixels per unit, grid, snap), a stats card, a cell card and a
camera hint, most for settings rarely changed. They become one compact toolbar of pills, after Unreal's
viewport toolbar:

* **Left:** ☰ (view options: pixels per unit and pixel-perfect in 2D, the zoom and camera speed as headings,
  Frame Selected), **Projection ▾** (Perspective / Orthographic; they are the 3D and 2D views, so picking one
  switches the view), **Lit ▾** (3D), **Show ▾** (Grid, Colliders, and the overlays Stats and Cell Coordinates).
* **Right:** **snapping per transform**: move, and in 3D rotate and scale, each its own toggle (the icon) with
  its step (the value opens the steps). Snapping used to be one switch for all three; the gizmos now use the
  one for the transform being done, and Ctrl still inverts it while dragging. Preferences > Scene View has the
  three toggles.
* **Overlays are optional:** Stats is off by default (the frame rate moved to the status bar); Cell
  Coordinates shows only while a tile tool is active. The camera hint is gone (the owner's request).
* The toggles are per-user settings (`snap_rotate_on`, `snap_scale_on`, `show_colliders`, `show_stats`,
  `show_cell`), and the main View menu's "Gizmos" submenu is now "Show" with the same items.

## D-075 A compact Console (2026-11-30, the owner's change)

The Console's filter chips were 30px buttons with "N errors" labels, Clear a full button on its own line, rows
26px apart and the command line a boxed input. Now, closer to VS Code's panels: 20px filter pills with an icon and
the count (the label in the tooltip), a "Clear" text pill on the same row, 17px rows with no spacing between them,
and the command line on the panel background with only a hairline above it (mono, like the log).

## D-076 A compact Inspector (2026-11-30, the owner's change)

The Inspector draws with compact metrics (`compactMetrics()`, applied by a `ScopedMetrics` for its draw only):
22px inputs (27 elsewhere), 26px component headers, 22px rows, 12px UI text, 11px mono numbers, 14px checkboxes
and 4px between rows, with ImGui's frame padding, spacing and font pushed to match, so text inputs and combos
follow. Comfortable density adds 2px. Other panels and dialogs keep the standard metrics. The theme gained a
small metrics scope so other panels can opt in the same way.

## D-077 No "close panel" button in panel headers (2026-11-30, the owner's change)

Since D-069 every tab has its own ×, so the × at the right of the Console, Assets, FileSystem and Tile Palette
headers only repeated it. It's removed; the header keeps the panel's own actions (view toggles, refresh, ⋮, maximize).

## D-078 Compact Hierarchy and Assets panels (2026-11-30, the owner's change)

The Hierarchy and Assets panels draw with the same compact metrics as the Inspector (D-076): 22px rows, 12px
text, a 24px search field, 14px tree indents, and 68px asset tiles (84 before) with their name and type
captions placed from the font sizes.

## D-079 Every panel is compact (2026-11-30, the owner's change)

The compact metrics of D-076 / D-078 now apply to every panel's content, in one place: `EditorApp` draws each
panel inside a `ScopedMetrics(compactMetrics())` with the matching font, frame padding and item spacing pushed,
so new panels are compact without doing anything. The per-panel wrappers of the Inspector, Hierarchy and Assets
are gone. The dock chrome (tabs, headers), the Scene view toolbar, the top bar, the status bar and dialogs keep
their own sizes.

## D-080 Panel actions on the panel's first line; pill search boxes (2026-11-30, the owner's change)

A panel's actions moved from the right of its tab strip into the panel, like Unreal's Details panel: `Panel` draws
them as compact round icon buttons (`drawActions`, `actionsWidth`) and each panel places them on its first line:
FileSystem (show hidden, refresh) and Hierarchy (+ Create, ⋮ More) right of the filter; Assets (grid / list) after
Import on the search row; Tile Palette (tile size −/+) after the tileset bar; the Inspector's lock after the name
field and the copy button. The tab strip keeps only the tabs and the "LIVE" badge. Actions that did nothing yet
were dropped (the Scene view's maximize and ⋮, the Inspector's ⋮). Every search box (`ui::searchField`) is now
fully rounded.

## D-081 A new Default layout (2026-11-30, the owner's layout)

The built-in Default layout (also what Reset Layout applies while it is the current one) is now the owner's:
the Hierarchy (236pt) and the Inspector with History (314pt) run the full height on the left and right; the
viewport (Scene, Game, Animation) is in the middle with a 216pt strip under it: FileSystem / Assets / Tile Palette
(45%, FileSystem selected) next to Console / Profiler (Console selected). The FileSystem panel is created before
Assets, because ImGui orders a dock group's tabs by window creation. The other built-in layouts (2D, Animation,
Scripting, Profiling) are unchanged.

## D-082 A Visual Studio-like top bar center (2026-11-30, the owner's change)

The top bar's center group follows Visual Studio's standard toolbar, at the same 40px height: flat 28px icon
buttons in groups separated by hairlines: [Save · Undo · Redo] │ [Play · Pause · Step] │ [run target ▾] │
[Build & Run]. Play is no longer the violet primary button: it's flat, a filled green triangle and "Play", or a
filled red square and "Stop" while playing (one width for both). Save, Undo and Redo are new in the bar (the same
commands as the menus) and are faint when unavailable. The run target is a flat dropdown instead of a bordered
pill. The responsive levels (compact, menu button, narrow) are unchanged.

## D-083 A neutral default accent (2026-11-30, the owner's change)

Selection, outlines, checkboxes, active tools, the 3D|2D underline, progress, folder and prefab icons and the C#
glyph are neutral grays, tuned per theme (dark, dark gray, light), instead of violet. This is a new **Neutral**
accent preset and the default; Violet, Blue, Teal and Orange remain choices (Graphite is gone: Neutral covers it).
Where the accent colors an icon or text it uses `accent.text` (near-white or near-black), because the mid-gray
fill is too dim as a foreground. The logo keeps the brand violet (`logo.body`). The Rect tool's handles on the
viewport are white so they stay visible over any scene.

The accent preference moved to the key `accent_color`: the editor always wrote the old `accent` key, so its
`violet` (the old default) and `graphite` are ignored; a Blue, Teal or Orange chosen before is kept.

## D-084 Number fields that behave like an editor's, and undo that keeps up (2026-11-30)

* **The logo is neutral** (D-083 left it violet): light on dark themes, dark on light, whatever the accent.
* **Number fields:** one click types into the field with its value selected, dragging left or right changes it
  (`io.ConfigDragClickToInputText`), the cursor shows which (resize / text), a hover outlines the field and the
  one being edited is outlined in the accent. Tab moves to the next field, Enter commits, Escape cancels.
  (ImGui's default needed a double click to type, so a single click seemed to do nothing.)
* **Undo steps follow the fields.** A step used to end only when nothing was active, so typing X, Tab, typing Y
  made one step. It now also ends when focus moves to another widget; the widget that made an edit is last
  frame's active one, because a field applies its value on Tab when the next one is already active.
* **Undo keeps the selection.** A step stored the selection as of the previous edit, so selecting an object and
  editing it, then undoing, could deselect it. The stored selection now follows the selection while no edit is open.
* Checked by `--debug-inspector` (on a project copy): click, type, Tab, Enter, one undo, drag.

## D-085 A live status bar (2026-11-30, the owner's request)

The status bar's left side showed "Ready · Shaders 8/8" and a progress bar that was always full, because the
shader pipelines compile at startup. It now shows what's going on: the editor state with a play clock (counted
from the simulated time, so Pause and Step are honest), the script reload status, the newest Console message
(debug lines skipped; click opens the Console), the selection or object count, and an "Unsaved" dot that saves
on click. The shader line appears only if a pipeline fails. The pulse and flash follow "Reduce motion".

## D-086 Violet back, sparingly (2026-11-30, the owner's change)

All-neutral (D-083) read as flat and lifeless. Brand violet returns as a `brand` theme token in a few places: the
logo, a 2px line on the focused panel group's active tab (the viewport's when nothing has focus), the 3D | 2D
underline, checked checkboxes, the outline of the number field being edited, and the avatar. Selected rows,
hover, menus, buttons, folder and prefab icons stay neutral. A non-neutral accent preset replaces `brand`; the
logo stays violet.

## D-087 Emberwood, the basic version, as the default sample (2026-11-30, approved by the project owner)

The owner approved the Emberwood plan and asked for "only the basic" as the engine's default sample. What was
built uses only what the engine already does; nothing missing was faked in the game (emberwood-gaps.md stays open).

* **In:** the generated art, sounds and 48×32 village (Pillow, pinned, development only; no numpy was needed; a
  5×7 font drawn by the generator), eight-way movement, sword with aim assist, wolf AI (wander, chase, wind-up,
  lunge), health and respawn, the three-ember quest and shrine, a healing chest, HUD hearts and ember slots,
  banners as images, y-sorting, canopy fade, firelight glow sprites, sound and ambience, and a camera clamped to
  the map. 480×270 virtual resolution isn't there (G10): the camera shows 15 units tall, pixel-perfect.
* **Left out** until their engine gaps close: dialogue and NPCs, minimap, 2D lights, particles, hit-stop, input
  actions, bow, bombs, potions. The C# unit-test project and fixed-step gameplay (G7) were left for the full
  version.
* **Integration:** the Hub's "Top-Down RPG" template (when built with .NET), opened on the very first launch as a
  copy in `~/Ayana Projects/Emberwood`; scripted runs and `--project` are unaffected (tests keep the Sandbox as the
  default). CMake target `ayana-sample-emberwood`, ctest `emberwood`.
* The scripts live in `Assets/Scripts` (where the asset database and C# project look), not `Scripts/` as the brief
  had it.

## D-088 2D lighting, bloom and particles (2026-11-30, the owner approved the plan)

The owner found Emberwood's fire and look beginner-like and approved
[samples/emberwood-visuals-plan.md](samples/emberwood-visuals-plan.md): engine effects first, then new art.
These are general engine features; nothing is specific to Emberwood.

* **Light inside the sprite pass.** Lights are added into a half-resolution HDR buffer cleared to the camera's
  ambient color, and each sprite multiplies by it, unless emissive. A separate darkening layer would have broken
  draw order (a flame behind a tree) or darkened the HUD. An unlit view binds a 1×1 white texture, so existing
  projects render the same pixels (GPU test).
* **Ambient and bloom live on the 2D camera**, so the Scene view, which has its own camera, shows the game's
  night. Defaults: white ambient, bloom 0.
* **Bloom takes only what is brighter than white** (a down and up chain of five levels). Ordinary art can't
  bloom; sprites and particles opt in with Brightness above 1, and light that pushes a surface past white blooms.
* **Particles are CPU, deterministic and visual only.** Each emitter has a PCG32 generator seeded from its seed
  and start position. Live particles are not reflected: never saved, never an undo step. Every emitter previews
  in the editor outside Play (the plan said only the selected one; fires that vanish while editing were worse),
  and Play starts them from nothing.
* **Smooth light.** Stepped light was compared on Emberwood: it brought back visible rings, so there's no option
  for it.
* **Not done:** shadow casting (the rest of gap G1), non-point lights, normal maps, particle collisions, GPU
  particles, curves over a particle's life (color and size go from start to end).

## D-089 Emberwood's second art pass (2026-11-30, stage 2 of the approved plan)

The owner asked to continue through stage 2 without stopping at its approval gate. Gameplay is unchanged: the
same walkable area, spawn points, speeds and timings; collision boxes follow the new sizes of what stands on the
map.

* **The ground is one painted image** (768×512), not tiles: winding paths, irregular cobbles, an organic pond and
  soft shadows without repetition. The cost is that this sample no longer shows tile painting (the Sandbox does);
  its tilemap holds only the invisible collision layer.
* **Characters grew** (hero 32×32, wolves 48×32 pixels) with feet in the same places. The hero is placed pixel by
  pixel.
* **The art is split into modules** (`palette`, `ground`, `characters`, `scenery`, `fx`, `ui`), replacing
  `art.py`. The 36-color "Ember36" palette became a ramp per material.
* **Wolves show health bars** while fighting and flash bright red before lunging.
* **Editor fix found on the way:** startup reset the Scene view's 2D position after the opened scene had centered
  it on its camera, so the sample opened on an empty corner of the map.

## D-090 The active tab's line moves to the bottom, with a violet title (2026-11-30, the owner's change)

Like VS Code: the focused panel group's active tab has its 2px `brand` line along the bottom, not the top, and its
title is `brand`. The icon keeps its own color. "Active" is unchanged from D-086: the focused group's selected tab,
or the viewport's when nothing has focus; other groups' selected tabs stay neutral.

## D-091 Only what works is shown; the Assist panel arrives as a mock (2026-11-30, the owner's decision)

**Replaces D-026's "or is drawn disabled with a tooltip saying when it arrives":** every visible control works.
Something is greyed out only when it can't be used right now. Hidden until built (each comes back with its
feature; the list is in [milestones/polish-plan.md](milestones/polish-plan.md)): 21 menu items and the whole Build
menu; the Animation and Profiler panels and their layout presets; the top bar's build and account buttons and the
run target's menu (it's a label now); the Hub's Asset Store, Engine Versions and console-modules card; the 3D
view's Lit menu. A saved layout naming a removed preset falls back to Default.

* **Create** gained **2D Light** and **Particle Emitter 2D** (one undo step each; the emitter starts with visible
  warm sparks).
* **Assist is a mock.** Scripted replies and proposal cards to settle the design before M3-B. It calls nothing,
  sends nothing and can't change the project: the panel gets no scene, asset or command access for that, and
  Accept only changes the card. It says so on screen. This respects D-043 to D-046: editor-only, nothing silent.
* **Fixed on the way:** only a hand-kept list of `--debug-*` flags counted as automated runs, so `--debug-live`
  wrote to the user's recent projects. Now every `--debug-*` flag does.

## D-092 A game's mistakes must not take the process down (2026-11-30, polish phase 2.1)

Scripting's break-it pass ([milestones/scripting-design.md](milestones/scripting-design.md)) found ordinary
mistakes that crashed or froze the engine, and so the editor with unsaved work. Each now has a test.

* **The Box2D wrapper (`World2D`) accepts any value:** sizes are clamped to a tiny minimum, non-finite values are
  ignored or replaced. It's the one door to Box2D, whose assertions end the process. `PhysicsSystem2D` warns,
  naming the object, and skips objects whose transform isn't finite. A parent scaled to zero no longer writes NaN
  into its children.
* **The script API refuses non-finite numbers** with an error at the script's line. Component fields written
  directly aren't checked; physics' own guard covers them.
* **Spawn limits:** 32 nested, and 1,000 nested spawns a frame. Far above real use.
* **C# runs under a per-Play `SynchronizationContext`** that runs continuations at the start of the next update
  and drops them when the scripts go. The generated bridge checks the thread on every engine call.
* **Errors point at the game's code:** engine and runtime frames are skipped (before, an error from an engine
  call pointed into generated source). A static constructor's line is read from the textual stack, the only place
  .NET keeps it.
* **Still fatal:** C# endless loops and stack overflows, and C++ memory errors. Step 2.2's recovery copy limits
  the damage.

## D-093 A recovery copy of unsaved work (2026-11-30, approved with the scripting design)

Some script mistakes can't be caught in-process (C# endless loops and stack overflows, C++ memory errors), so the
editor limits what they cost.

* **On by default and separate from Autosave** (which stays off and overwrites the scene file; this never does).
* **When:** as Play starts (before game code builds, loads or runs), before a C++ module loads or reloads, and
  every 60 s while there are unsaved edits. Never during Play. Removed once nothing is unsaved, or on a normal
  close.
* **Telling a dead session from a running editor:** each session holds an exclusive lock on its own lock file
  (`flock` / a handle without sharing), which the system releases however the process ends. Process ids are
  reused, so they weren't used. The lock isn't inherited by child processes: .NET build servers outlive the
  editor.
* **Safety:** copies are written aside and renamed over the old one; a truncated or unreadable copy is renamed to
  `*.unreadable` and never deleted; restoring first re-saves it as the new session's copy.
* **Not covered:** the last minute of edits if the editor itself crashes while editing, and anything but the open
  scene.

## D-094 The script lifecycle (2026-11-30, approved with the scripting design; polish 2.3)

* **Callbacks:** enable, start, update, fixed update, late update, disable, destroy (plus triggers and
  collisions), the same in Lua, C# and C++.
* **One mechanism, `sync`,** at the start of each frame's scripts: it makes instances match the scene. That's
  what fixes scripts on objects activated during Play, and scripts added during Play, which never ran. It also
  handles disabling, removal and a changed file or class. Changes take effect at the next sync, not mid-callback;
  spawned copies still start at once.
* **Frame order:** update, then the physics steps (each after a fixed update), physics events, late update. Update
  stays before physics, so existing games behave as before; late update is after physics, so cameras see final
  positions.
* **No callbacks at Stop.** The running game is simply thrown away.
* **Physics follows `active`** (`PhysicsSystem2D::syncActive`). Before, deactivating an object left its body
  colliding, though the docs said inactive objects don't collide, and activating one gave it no body.
* **C++ hot reload** carries each script's on / off state, and the engine's record of what exists, into the new
  build. The module protocol gained `set_enabled`, `fixed_update_all` and `late_update_all`: modules are rebuilt
  against the new SDK.
* **Headless and the player** now advance sprite clocks and particles after physics, as the editor does.

## D-095 The Scripts list (2026-11-30, approved with the scripting design; polish 2.4)

* **One `Scripts` component** holds an ordered list. An entry has a permanent id, a language, the script (a Lua
  asset or a class name), enabled, and property values. It replaces `LuaScript`, `CSharpScript` and
  `NativeScript`.
* **Data first.** 2.4 adds the data, files, merging and conversion, and nothing uses them yet: the editor and
  runtimes still run the three old components. The component is hidden, and its new attribute `NoScript` keeps it
  out of the script bindings. 2.5 switches over and starts converting projects.
* **Prefab instances merge by entry id and property name.** Prefab overrides are otherwise per field, and the
  list is one field: one changed value would have frozen the whole list. A scene file stores an instance's
  `changed`, `added`, `removed` and `order`. Loading a scene and updating live instances run the same code.
* **Order:** an instance follows the prefab's order until you move an entry on it. Then it keeps its own, and a
  script the prefab adds later goes after the one it follows in the prefab.
* **A script the prefab removes** goes from instances that didn't change it, and stays on those that did, as
  components do. So that a scene file can rebuild it, each changed entry also records which script it is.
* **No component and an empty list mean the same** on a prefab instance, so removing all of an instance's scripts
  doesn't stop it getting scripts the prefab adds later.
* **Old components convert with fixed ids**, one per language. A converted prefab therefore still matches its
  instances, and overrides saved for the old components (even partial ones) apply to the converted entries.

## D-096 Running the Scripts list (2026-11-30, approved with the scripting design; polish 2.5)

* **One scheduler.** `ScriptSystem` keeps the one record of the scripts that exist and calls them in one order:
  objects in Hierarchy order, each object's list from the top, languages mixed. It takes the place of the
  separate record each language kept, and of the three passes (all Lua, all C#, all C++).
* **Backends take handles.** C# and C++ modules are told which scripts to make and call, by a handle that stays
  through a hot reload. `ayana_run` takes a run of neighbouring handles, so a list that mixes languages costs a
  call per change of language, not per script. Modules are rebuilt against the new SDK.
* **A new order applies at the next sync** (the start of the next frame's scripts) and restarts nothing. A
  spawned copy's scripts run after the existing ones until then.
* **The old components are converted when a file loads** and exist only for that. They and `Scripts` are out of
  the script bindings (`NoScript`), so `Entity.CSharpScript`, `self.LuaScript` and `add("LuaScript")` are gone;
  2.6 adds the functions that replace them.
* **Inspector:** a card per script after the components. With several objects selected, a change goes to the
  script with the same id, else to the same script by position (the second `Health` to the second).
* **"Keep Values After Play"** on a card keeps the object's whole list, as it does for a component.
* **Found while testing the cards:** the editor's checkbox didn't mark an edit, so an object's and a component's
  on / off boxes and boolean fields made no undo step of their own; they were folded into the next one. Fixed.

## D-097 Scripts finding each other (2026-11-30, approved with the scripting design; polish 2.6)

* **Each language finds its own scripts.** Lua gets a script's environment (its top-level variables and
  functions); C# and C++ get the object, by class, base class or interface. Calls between languages aren't
  included.
* **Found means on the list.** A lookup also finds a script that hasn't been made yet (switched off, on an
  inactive object, added this frame). It's made on the spot, switched off, and enabled and started in its turn.
  The alternative, returning nothing, would make a pooled or not-yet-active object look as if it had no script.
* **Adding** is immediate, as `spawn` is, with the same limits on nesting.
* **Removing** disables at once; destroying waits until the current callbacks are done. A C++ script can
  therefore remove itself without deleting the object whose code is running.
* **The engine calls** (`entity_script_handle`, `entity_add_script`, `entity_remove_script`) are in the C ABI
  only. What scripts call is hand-written per language, since each returns that language's own script object.
* **C# hot reload** now carries fields that refer to a script: they point at its new object. Without this, a
  `GetScript` result cached in `OnStart` (which a reload doesn't run again) would silently turn null. Collections
  of scripts aren't carried. **C++** pointers can't be carried, so the guide says not to keep them.

## D-098 Garbage-free text and limits (2026-11-30, approved with the scripting design; polish 2.7: S11, S12)

* **Text from C#** is encoded into a 256-byte stack buffer, or a pooled one for longer strings. The scheduler's
  calls into C# make no closures either (D-096 had added one per call, and `GameThread` had one per frame). A
  test measures zero bytes, both for the calls and for a whole frame of C# scripts. Text the engine **returns**
  (`Name`, `Tag`) is a new C# string each time: that can't be avoided.
* **Lua memory: 512 MB for all scripts**, enforced by the VM's allocator **only while script code runs**. Refused
  during the engine's own Lua work, an allocation would abort the process. The script that hits the limit loses
  its environment at the end of the phase (freeing it mid-call could free a running thread). Until then the
  others get a sixteenth more, so they aren't failed for its sake.
* **Restart loops:** a restart requested within a run's first two updates counts; the eleventh in a row is
  refused, and so is any later one in that run. Counting only quick restarts leaves "retry" and "next level"
  restarts alone, however many there are.
* **Repeats collapse only back to back**, so the order of messages never changes. The cost: two messages that
  alternate don't collapse. It's done in the Console's ring buffer and the headless report; the terminal keeps
  every line.

## D-099 Samples on the Scripts list (2026-11-30, polish 2.8)

* **Samples are saved in the new form**, so opening and saving one doesn't rewrite it. Old-form loading stays
  tested with literal old files. `--upgrade-project` now resaves prefabs too (before the scenes).
* **Emberwood and the C# platformer share state through scripts**, found with `GetScript`, instead of statics.
  This replaces the static `GameState` of D-063.
  The Lua Sandbox keeps `game.state`, which survives a reload and suits a few shared numbers.
* **Found by hot-reloading the samples during Play**, which no earlier check did:
  * An auto-property (`{ get; set; }`) lost its value in a C# hot reload, because its field is generated by the
    compiler and all such fields were skipped. It's carried now.
  * `readonly` collections filled in `OnStart` came back empty: Emberwood's HUD and banners, and the platformer's
    HUD. Skipping `readonly` fields is deliberate (new code can change what they hold), so the samples changed,
    and the guide says what starts over. Before this step, Emberwood's camera and wolves also stopped after a
    reload, without an error, because the statics they used were reset.
* **A panel header's badge** ("LIVE VALUES") was drawn over the Assist tab during Play. It now fits the room
  after the tabs: the whole text, its first word, or a dot.

## D-100 Game UI: design approved; Inter is the default game font (2026-11-30, approved by the project owner)

* **The UI Designer design and its three mockups are approved** as drawn (docs/design/ui-designer.md), with the
  five delivery stages there.
* **Inter (SIL OFL 1.1) is the default font of game UI**, an exception to D-003 asked of the owner, who chose "the
  best approach". The reasons: text works in a new project with no setup, it looks the same on every platform,
  and installed system fonts mostly may not be shipped inside a game. The rules:
  * The same Inter file the editor uses. A new project gets it in `Assets/Fonts/` with `Inter-OFL.txt`, and a
    packaged game carries both. The license allows bundling and selling the game; it forbids selling the font
    by itself and reusing its reserved name for a modified font. Ayana doesn't modify it.
  * It's an asset like any other: replaceable, and removable when a project uses its own fonts.
  * Other fonts keep the picker's rules: their embedding setting is shown, and the user confirms their right to
    ship them.

## D-101 Fonts and text (2026-11-30, polish 3.1)

* **stb_truetype**, part of the already pinned stb: `.ttf`, `.otf` and the first face of a `.ttc`. A new asset
  type, Font. Text sizes are em sizes in pixels, as in CSS.
* **Layout** is CPU-only and tested without a GPU: lines, word wrap (a word longer than the line breaks between
  characters), left / center / right and top / middle / bottom alignment, line spacing, kerning from the font's
  `kern` table, UTF-8 with bad bytes as U+FFFD. A missing character draws the font's own "missing" glyph.
* **Glyphs are rasterized at whole-pixel sizes** into 512×512 atlas pages when first used, white with the coverage
  as alpha, so text goes through the sprite pipeline. The RHI can't update a texture, so a page that gains glyphs
  is made again and the old texture is destroyed a few frames later, once the GPU can't be using it.
* **Not done:** shaping (ligatures, Arabic, Indic scripts), GPOS kerning (`kern` only), variable-font styles,
  color emoji, as the design says.
* **The default font** is `Fonts/Inter-Regular.ttf` when a project has it, else its first font.

## D-102 Game UI in the game (2026-11-30, polish 3.2)

* **UI elements are scene objects** with UI components: UI Canvas (the root: resolution, scale mode, order), UI
  Rect (anchors, pivot, position, size), UI Image and UI Text. So the Hierarchy, Inspector, undo, prefabs, scene
  files and every script language work on UI with no code of their own: `scene.find("Score").UiText.text = "12"`.
  An element's Transform means nothing, and the Inspector doesn't show it.
* **Canvas units, top-left origin, y down**, as on a screen. A unit is one pixel at the canvas's resolution;
  Scale with Screen interpolates between the width's and height's scale in log space (Unity's "match"), Whole
  Steps rounds that down for crisp pixel art, Constant Pixels uses 1.
* **Anchors as in Unity**: at one point, `position` and `size` place the element; apart on an axis, it stretches
  and `size` is the difference. 0, 0 is the parent's top-left.
* **Drawn last, over the final image**, after tonemapping and bloom, so UI isn't lit, tinted or blurred. It uses
  the sprite shader with a fragment entry that writes sRGB, through one alpha-blended pipeline in the output
  format. Quads that share a texture and clip are one draw call.
* **Colors are sRGB as picked**, made linear for drawing, so a UI color looks like its swatch.
* **Images:** simple, 9-slice (borders in the image's pixels, scaled by Pixel Scale), tiled, and filled in four
  directions; a sprite sheet's cell; a plain rectangle without a texture (Create > UI > Panel).
* **Text:** wrapped and aligned in its rectangle, an optional drop shadow, laid out at the canvas's scale in whole
  pixels so it stays sharp at any screen size.
* **Headless runs lay UI out every frame** (`--screen WxH`, 1920×1080 by default), so watches can read element
  rectangles and clicks (3.7) can find elements.

## D-103 Fonts in projects; the font picker (2026-11-30, polish 3.3)

* **Inter and its license** are in the Sandbox and Emberwood samples (so the templates copied from them) and in
  every new empty project (`Assets/Fonts`), from the copy embedded in the editor (D-100).
* **The picker** (mockup 10) has three tabs: the project's fonts, the ones installed on this computer, and files
  chosen with the system's file dialog. The mockup's drop area is a button for now: the platform layer has no file
  drops yet. Search, Serif / Sans / Monospace / Display filters (from the fonts' own `OS/2` class and `post`
  table; most fonts don't say, and show under All only), previews drawn in each font, the styles of a family,
  the file, and its embedding setting.
* **Installed fonts are found by reading only headers and three small tables**, on a background thread, so the
  System tab doesn't freeze while it looks. On this Mac that's the system, library and user font folders; on
  Windows the Windows and per-user Fonts folders; on Linux `/usr/share/fonts`, `/usr/local/share/fonts` and the
  user's.
* **Adding a font from outside the project needs the user's confirmation**, every time, with a warning that a
  font installed on a computer usually isn't theirs to ship and that the file's setting isn't a license. A file
  whose setting forbids embedding can't be added.
* **One face of a collection becomes a file of its own** (its tables copied out), because stb_truetype reads only a
  collection's first face. The new file is named after the family and style, `Assets/Fonts/AvenirNext-DemiBold.ttf`.
* **Copying the file and setting the font are one undo step.** A project without fonts gets an "Add Inter" button.
* The Pixel filter in the mockup isn't there: fonts don't record it.

## D-104 UI documents (2026-11-30, polish 3.4)

* **A UI document (`.ui`) is a prefab whose root is a canvas.** It's a scene file holding one tree, so it's saved,
  loaded, placed, overridden, applied, reverted and updated by the prefab code (D-037) with no code of its own.
  `assets::isPrefabLike` lets every place that handled prefabs take documents too.
* **The canvas is the document's root**, not a component pointing at a document: placing a document in a scene
  makes a canvas; several placed documents are stacked by their canvases' order (a HUD under a pause menu).
* **Documents nest:** a document placed inside another is an element there, because a canvas under UI is laid out
  by its rect. New documents' roots are stretched over their parent, so a nested one fills where it's put.
* **Where they come from:** Assets > New UI Document (in a `UI` folder of its own when made from a canvas), and
  the Hierarchy's "Save as UI Document" on a canvas, which is Create Prefab for canvases.

## D-105 The UI Designer (2026-11-30, polish 3.5)

* **A panel next to Scene and Game** (mockup 09), in the default layout and added to older saved layouts. It shows
  one canvas, the selection's or else the scene's first, rendered at a chosen resolution (the canvas's own, or a
  phone, a TV, portrait, 4:3, pixel art) over the game camera's view when the scene has a 2D camera. A UI document
  opens in it with its canvas selected.
* **Mouse and keys:** click selects the topmost element (Ctrl or Cmd adds); drag moves the selection; eight handles
  resize (Alt: from the center); the arrow keys nudge by 1 canvas unit, with Shift by 8. Moves and resizes snap the
  edge being dragged to 8 canvas units (a toolbar toggle). A drag is one undo step.
* **Anchor presets** (Top Left … Stretch All) in the Inspector keep the element where it is: its position and size
  are worked out again for the new anchors. The pivot moves to the anchor.
* **Elements are added from the designer's toolbar** under the selected element. The mockup's Add Element panel and
  UI Elements tree are left out: the toolbar and the Hierarchy do the same without another panel to dock, and
  each control joins the toolbar when it's built.
* **Layout runs twice a frame when both views are open**: the designer's at its size, then the game's last, so
  scripts and headless runs read the game's rectangles.

## D-106 Rows, columns and grids (2026-11-30, polish 3.6)

* **A UI Layout component places its element's children** in Hierarchy order: a row, a column, or a grid of fixed
  cells. Their anchors and positions aren't used then; their sizes are. Inactive children take no room. This is
  what a HUD's hearts, a menu's buttons and an inventory need, and it's one component, not three.
* **Along the row or column**, children go at the start, the center or the end, or Stretch gives them equal shares;
  **across it**, the same four choices, Stretch filling the row's height or the column's width. Spacing and padding
  in canvas units.
* **Fit Content** gives the container its content's size on the axes its anchors don't stretch (a panel behind a
  row of hearts that grows with them). Content isn't measured from text: a text's rect size is its size.
* **In the designer,** an element a layout places can be selected and resized, and the status line says so; a drag
  doesn't move it.
* Create > UI and the designer's toolbar make Row, Column and Grid containers with Fit Content on.

## D-107 Buttons and the pointer (2026-11-30, polish 3.7)

* **UI Button** shows five looks, Normal, Hover, Pressed, Focused and Disabled, as a tint of the element's own UI
  Image or as another picture for it. Turning the component off is Disabled: shown greyed and not pressable.
* **Hit-testing:** the topmost element under the pointer that has an image or a button stops it; the nearest button
  from there up the Hierarchy takes it, so a button's label or icon is part of the button. A click is a release
  over the button the press began on; pressing it gives the button the keyboard focus (3.8).
* **The game doesn't see what the UI takes:** a press on any UI that stops the pointer, and the button held after
  it, clear the mouse buttons from the input scripts read (`InputState::consumeMouse`). A press on empty space is
  the game's. The order each frame is layout, UI input, then scripts.
* **Where the pointer comes from:** the player's window (points to pixels), the editor's Game view during Play
  (relative to the view, in its pixels), and in headless runs `--click NAME@T` (an element's center) or
  `--click X,Y@T` (screen pixels), at the screen `--screen` sets (1920×1080 by default).

## D-108 Keyboard and gamepad navigation; events to scripts (2026-11-30, polish 3.8)

* **Focus comes from the keyboard and gamepad only:** Tab, a direction or the D-pad with nothing focused takes the
  topmost canvas's first button, and a canvas's First Selected is focused the first time the canvas shows (a menu
  opening). **The mouse ends focus**, so Space or Enter in the game can't press a button the mouse used before.
  A HUD without First Selected never takes the arrow keys from the game until Tab is pressed.
* **Moving:** arrows, the D-pad or the left stick go to the nearest button that way (sideways distance counts
  double); UI Navigation names a neighbour instead, or Skip leaves an element out. Tab and Shift+Tab go through
  the buttons in draw order, around. **Enter, Space or the gamepad's south button press it.**
* **While something has focus, those keys and the gamepad are the UI's**: scripts don't see them.
* **On Click** names an object (none: the button's) and a method. Every script on that object that has the method
  runs it, whatever the language: Lua `function name(self, sender)`, C# a public `void Name()` or
  `Name(Entity sender)`, C++ one registered with `AYANA_METHOD(Type, name)`. The name is written as in the script.
  Nobody having it is a warning, once. Events are delivered at the start of the next update, after new scripts
  are made, so a menu that just appeared can take them.
* **`AYANA_BEHAVIOUR` takes properties and methods in any order.** The C protocol gained an optional
  `ayana_call`; modules built before it run, without UI calls.

## D-109 Progress bars, toggles and sliders (2026-11-30, polish 3.9)

* **Toggle and Slider are behaviours on a UI Button.** The button on the same element gives them hover, press,
  focus, navigation and their look (Tint or Images), so there's one focus system. Create > UI makes them complete:
  a Toggle is a row with a Box, a Checkmark and a Label; a Slider and a Progress Bar a track with a Fill (and a
  Handle).
* **Values show through other elements, worked out each frame, never written to them.** A Fill that is a Filled
  image is cut to the fraction; any other fill is shortened along the direction, so a Sliced bar keeps its ends.
  A Handle is centred on the value. An off toggle's Checkmark is hidden with what it holds (not drawn, not hit).
  The scene keeps what the user set, so the designer, undo and saving see no changes they didn't make.
* **Toggles** flip on a click, Enter or the south button. Toggles with the same **Group** object are radio
  buttons: turning one on turns the others off, and clicking the one that's on keeps it on.
* **Sliders** follow the pointer while pressed (even off the track), and the arrows along their direction step
  them while focused (Step; 0 is a tenth of the range, 1 with Whole Numbers). The arrows across still move the
  focus. Min above Max is allowed (a reversed range).
* **On Value Changed** names a target and method like On Click (D-108), with the same signature: the handler
  reads the value from the sender (`sender.UiSlider.value`, `sender.UiToggle.isOn`). It runs when the user
  changes the value, not when a script sets it. A toggle's click also runs its button's On Click, first.
* The UI Designer's add chips become one **Add** menu when they don't fit beside the zoom controls.

## D-110 Scroll views (2026-11-30, polish 3.10)

* **A UI Scroll View moves its Content element** by `scroll` (canvas units from the content's top-left) on the axes
  it allows. The content's size is whatever layout gives it, usually a Column with Fit Content, so adding items
  needs no settings. A scroll past the end shows the end; the field keeps what was set (no edits behind the user's
  back), and `maxScroll` says how far it goes.
* **Everything under a scroll view is clipped to it**, nested ones to the overlap. Quads entirely out of view
  aren't drawn, and hit-testing ignores what's clipped away, as does picking in the UI Designer.
* **Scrolling:** the wheel (Wheel Speed canvas units a notch) over the view; dragging, which starts after 8 pixels
  and then cancels the press, so a button pressed to drag never clicks (a slider inside keeps its own drag);
  the gamepad's right stick; and **Follow Focus**, which scrolls so the keyboard or gamepad focus is in view with
  an 8-unit margin. A UI that took the wheel takes it from the game.
* **No scrollbars yet.** A Slider or Progress Bar driven from a script can stand in; built-in bars can come with
  the next round of controls.

## D-111 Text input (2026-11-30, polish 3.10)

* **A UI Text Input is one line of text** with a placeholder, a character limit and a password mode (dots; never
  copied). Like Toggle and Slider (D-109) it uses the UI Button on its element for hover, focus and look, and its
  Text element (a UI Text) for the font, size, color and vertical alignment. The text is always left-aligned and
  doesn't wrap; it scrolls to keep the caret in view, clipped to the Text element.
* **Editing starts** with a click (the caret goes where it was clicked; dragging or Shift+click selects) or with
  Enter, Space or the south button on the focused field (the caret at the end). **It ends** with Enter or the south
  button (On Submit), Escape, Tab (which moves the focus on) or a press elsewhere. On Value Changed runs on each
  change the user makes.
* **While a field is edited, every key and the typed text are the UI's** (`UiFrame::typing`): the game sees none,
  and the arrows, Enter and Space edit instead of navigating. Keys: arrows, Home / End (and Up / Down, Cmd+arrows),
  Backspace / Delete, Alt (macOS) or Ctrl for words, Shift to select, Cmd or Ctrl with A, C, X and V.
* **Typed text comes from the platform** as TextInput events, which arrive only while the window's text input is
  on (`Window::setTextInput`): the player turns it on while a field is edited; the editor also leaves it to ImGui's
  own fields. Key repeat is read as `keyTyped`. The OS input method (accents, CJK) works through the same events;
  showing its window at the caret is for later.
* The caret is placed with `render::caretStops`, which matches layoutText's advances and kerning. Positions are in
  characters (code points), not bytes. Not yet: multi-line fields, undo inside a field, and an on-screen keyboard
  for gamepads.

## D-112 Emberwood's game UI (2026-11-30, polish 3.11)

* **Emberwood's HUD, banners, prompts and menus are game UI**, built by the asset generator (`build_ui`) like the
  rest of the scene. Canvases are 480 × 270 in Whole Steps, so the pixel art stays crisp (4× at 1080p); the words
  are Inter. The pre-drawn banner images and their 5×7 pixel font are gone.
* **Title screen:** Start has the focus, so Enter, Space, the gamepad or a click start the game. Until then the
  hero and the wolves wait (`GameManager.Playing`). GameManager's Show Title turns it off.
* **Escape pauses** with a menu (Resume, Start Over). Emberwood pauses its own scripts; the engine has no time
  scale yet, so fires and fireflies keep moving behind the menu, which suits a night scene.
* **Messages:** banners (the opening, falling) at the top, prompts (the chest, the shrine, all embers found) at the
  bottom; the win opens an end menu with Play Again. GameManager writes the text into UI Text elements.
* **Layout fix found here:** a layout now sizes a child that fits its content by that content, recursively (a
  column of rows that fit), instead of by the child's stored size.
* **A canvas offers its First Selected again each time it shows**, so a menu opened twice gets the focus both
  times.

## D-113 The UI workspace (2026-11-30, polish 3.13)

* **The UI Designer has its own workspace** (mockup 09), as Godot switches between its 2D, 3D and script screens:
  while the UI Designer's tab shows, the editor uses the built-in **UI** layout (UI Elements over Add Element on
  the left, the designer, Assets and the Console under it, the Inspector on the right). Choosing Scene or Game
  brings back the layout from before. Each keeps the changes made to it during the session. The other presets keep
  the two panels behind the Hierarchy, closed; a layout saved before they existed doesn't open them.
* **UI Elements** is the Hierarchy in a UI mode: the scene's canvases as roots, only UI elements under them, each
  row with its kind on the right ("Canvas", "Row", "Button", ...) or "hidden". Selecting, renaming, dragging to
  reorder, copy and paste and the context menu are the Hierarchy's, so they behave the same.
* **Add Element** shows the twelve kinds as tiles. A click adds one under the selected element (else the canvas);
  a drag drops it onto the UI Elements tree (inside the row's element) or the designer's canvas (inside the panel
  or layout under the pointer, centred where it was dropped, snapped). One undo step either way.
* **The designer's toolbar is the drawn one:** the document (the open `.ui` file or the canvas; its menu lists the
  scene's canvases and the project's UI documents), the preview resolution, the scale mode (now changeable there),
  Snap 8, Safe area, zoom and **Preview**.
* **Preview** makes the UI live in the designer without Play: clicks, Tab and the arrows, typing, dragging sliders
  and scrolling work; scripts don't run, and the status line says which method an event would call. Stopping
  (or Esc) puts back every value the UI changed, so a preview never edits the document or leaves an undo step.

## D-114 The Inspector for UI elements (2026-11-30, polish 3.14)

* **A UI element's Inspector is the UI's** (mockups 09 and 11): a type badge next to its name ("Text", "Button"),
  no Tag or Layer (they're for gameplay objects), and section names without "UI " (Rect, Image, Text, Button).
  The Add Component menu keeps the full names.
* **Rect:** the Anchor row has an icon showing the anchors; a click opens the 4×4 **preset popover** (the last row
  and column stretch). A preset keeps the element where it is and its pivot; **Shift** also sets the pivot,
  **Alt** also puts it there: against the anchor as the preset's pivot would place it (whatever its own pivot), or
  filling the parent on a stretched axis. The name list sets anchors and pivot as before. Position, Size and
  Pivot come first; the raw anchor values show only when no preset matches.
* **Image:** "Sprite" and "Draw As". Each mode shows only its fields (Filled: fill and direction; Sliced:
  pixel scale and the borders; Tiled: pixel scale). A sliced image shows its borders as dashed lines over a
  thumbnail; **Edit...** opens the 9-slice editor: the image large on a checkerboard, the four borders dragged or
  typed (image pixels), applied to every selected image as one undo step per change.

## D-115 Text as drawn (2026-11-30, polish 3.15)

* **New on UI Text:** Letter Spacing (canvas units after each character; layoutText and the caret follow it),
  **Overflow** (Visible, Clip at the rectangle, or Ellipsis: the longest start that fits, ending in "…"),
  **Auto-fit** (the largest whole-pixel size down to Min Size at which the text fits), an **Outline** (color and
  width, drawn as eight copies around each glyph: simple and sharp at UI sizes) and a **Shadow** switch. Shadows
  already in scenes keep showing (the switch defaults to on; a transparent shadow color still means none).
* **The Text section is laid out as drawn** (mockup 09): the text full width, Font with the font picker's button
  under it, **Style** (the project's other fonts of the same family: Inter Regular, SemiBold, ...), Size with
  Auto-fit, Color, Align and Vertical as buttons, Wrap with Overflow, Letter and Line spacing, then **Outline** and
  **Shadow** as sections with switches. Turning the shadow on gives it a visible color.
* **Script access** closes a UI element's Inspector: the C# and Lua lines that reach its main value (a text's
  text, a bar's value, a toggle's state ...), with a copy button.
* A text input's own text is never shortened or shrunk (the field scrolls instead).

## D-116 Button states as drawn; navigation in the editor (2026-11-30, polish 3.16)

* **Each button state has a look, a text color, a scale and a sound** (mockup 11). Text color multiplies the color
  of every text on the button; the scale grows or shrinks the button and everything on it from its centre, easing
  to the new state's scale over **Scale Time** (0.08 s by default); Hover, Pressed and Focused can each play a
  sound when the button enters them (through the game's audio, like scripts' sounds). Defaults change nothing, so
  existing buttons look the same.
* **The Inspector's Button section** shows Transition, then tabs for Normal, Hover, Pressed, Focused and Disabled,
  each with Tint (or Image), Text color, Scale "over" the time, and Sound.
* **The UI Designer's State preview** (toolbar) draws every button in one state, so each look can be judged
  without hovering or pressing; Live is the default.
* **Navigation:** a Navigation section for buttons (and the controls built on them): **Automatic** (the nearest
  each way), **Explicit** (Up, Down, Left, Right named) or **Skip**, and **First focus** (the canvas's first
  selected element). Selecting a button draws the **navigation arrows** on the canvas: curved ones for Down,
  straight ones for Right along a row, for the selected element's siblings (one menu) or, on a crowded canvas,
  only the selected element's own. The arrow color is a theme token (`uiNavArrow`).
* **Fit Content fix found here:** a row or column whose children stretch across it no longer fits its cross axis
  to them (it collapsed Emberwood's pause menu to nothing: the playtest now checks the button's width).

## D-117 Events as drawn (2026-11-30, polish 3.17)

* **Seven events:** Click, Hover (the pointer comes over), Press, Release (let go after pressing, anywhere), Focus
  (the keyboard or gamepad comes to it), Value Changed and Submit. Buttons keep On Click, toggles, sliders and
  text inputs On Value Changed, text inputs On Submit; **UI Events** (a component the Inspector adds with
  "+ Add event") holds any number of further handlers, each an event kind and a call. Hover, Press, Release and
  Focus are only produced for elements that listen for them, so a plain button adds nothing to the queue.
* **One resolution for everyone** (`uiCallsFor`): an event's calls are the element's own slot, then its handlers
  of that kind, in order; a call without a target goes to the element. Scripts, the UI Designer's Preview and the
  warnings all use it.
* **The Events section** (mockup 11) lists the element's calls as "Target · Script.Method" pickers. The picker
  shows the methods the element's own scripts have first, then every other object's, filtered as you type, read
  from the script files (Lua `function name(self, ...)`, C# `public void Name()` or `Name(Entity sender)`, C++
  `AYANA_METHOD(Type, name)` in `Source/`), cached until a file changes, so a method appears as soon as it's saved.
  A name can also be typed. x clears a slot or removes a handler. The raw call fields and the UI Events component
  aren't shown elsewhere for UI elements.

## D-118 UI assets and components (2026-11-30, polish 3.18)

* **The Assets panel has a UI view** in the UI workspace (mockup 09): UI documents and components, then fonts
  (by family and style: "Inter Regular"), then images (with their size), in one grid, filtered as you type, with
  **+ UI Document** and **Add Font...** (the font picker, which copies the font into the project). **All files**
  goes back to the folders, and **UI assets** returns.
* **UI components:** any UI element can be made reusable with **Save as UI Component** (the UI Elements or
  Hierarchy context menu). It's wrapped in a small canvas that takes its place (its rectangle, in a layout too),
  the element sits in it at its own size, and the wrapper is saved as `UI/<name>.ui`: one undo step. In another UI
  a component is laid out like any element (a canvas inside a UI is an element, D-104), shown as "Component" in
  the tree; on its own it opens in the designer at its own size. Whole canvases are still saved as UI documents.
* **Placing them:** drag a `.ui` from the Assets panel onto the designer's canvas (inside the panel or layout under
  the pointer, centred where it was dropped) or onto a row of the UI Elements tree. They're prefab instances:
  overrides stay, changes to the file reach every copy.
* **`UI` for C# scripts** (`managed/Ayana.Engine/UI.cs`): `UI.Find`, typed getters (`UI.Text`, `UI.Image`,
  `UI.Button`, `UI.ProgressBar`, `UI.Slider`, `UI.Toggle`, `UI.TextInput`), `UI.SetText`, `UI.Show` and `UI.Hide`,
  over `Scene.Find`. Emberwood uses it; Script access shows it.

## D-119 Designer polish after the review (2026-12-01, polish 3.20)

* **Explicit navigation is saved** (`UiNavigation::explicitOnly`): an element switched to Explicit reads as Explicit
  after reopening even before a neighbour is named, and a direction without a named neighbour goes nowhere (no
  fallback to the nearest), which is what "explicit" promises. Old scenes behave as before.
* **Distance guides** (mockup 09): the selected element shows lines and numbers (canvas units) to its parent's
  edges on the sides its anchors pin it to, both sides when it stretches; none for elements a layout places.
* **The Assets panel's UI view says how images are used** in the open scene: "9-slice" (drawn sliced), "N frames"
  (a sprite sheet, UI or sprite), else the size. Fonts other than the bundled Inter say "Font · imported".
* **Font row as drawn:** "Aa Inter" (the project's fonts by family and style) with **Fonts...** beside it.
* Checked: typing in a field or dragging a number is one undo step (an edit lasts while its widget is active,
  D-084); nothing to change.

## D-120 The UI helper in every language (2026-12-01, polish 3.21)

* **A `ui` group in the script API** (Api.h): `find`, `set_text`, `text`, `show`, `hide`, `set_value`, `value`,
  `set_frame`, by element name. Lua and C++ get it from the generated bindings (`ui.set_text`,
  `ayana::module::ui::set_text`); C# keeps its hand-written `UI` class (D-118), which gains `GetText`, `Value`,
  `SetValue` and `SetFrame` so the three match. A new `NoCSharp` flag keeps the generator from making a second
  C# class for the group.
* Text setters and getters work on UI Texts and text inputs; values on progress bars, sliders (clamped as the
  slider says) and toggles (non-zero is on). Setters return false when there's no such element.

## D-121 Scrollbars (2026-12-01, polish 3.22)

* **A UI Scrollbar** is a track element (with a UI Button, for the presses) linked to a Scroll View, and a Handle
  the layout places along the track: its length is the visible part of the content (at least Min Handle Size), its
  position the scroll. Dragging the handle scrolls by the same proportion; pressing the track centres the handle
  there and keeps dragging. It never starts a scroll view drag.
* **Auto Hide** (on by default) hides the scrollbar, with its handle, while the view has nothing to scroll: not
  drawn, not hit, like an off toggle's checkmark.
* Scrollbars are left out of keyboard and gamepad navigation: the view already scrolls by the right stick and to
  follow the focus (D-110), and a stop that does nothing on Enter would only slow menus down.
* Create > UI > Scroll View now includes a vertical scrollbar (its content leaves room for it); Create > UI >
  Scrollbar adds one to the selected scroll view.

## D-122 Undo inside a text field (2026-12-02, polish 3.23)

* **Cmd/Ctrl+Z undoes, Cmd/Ctrl+Shift+Z or Ctrl+Y redoes** while a game's text input is being edited (the editor's
  own undo is off in Play, so they don't collide). Each field keeps its own history (transient: not saved, up to
  100 steps).
* **Steps are words:** typed letters group until a space or punctuation follows them; deleting groups with
  deleting; a paste, a cut, typing over a selection, or moving the caret starts a new step. A new edit drops what
  could be redone. Undo and redo raise On Value Changed when they change the text.

## D-123 Multi-line text inputs (2026-12-02, polish 3.24)

* **UI Text Input gains Multiline:** Enter inserts a line break, Cmd/Ctrl+Enter or the gamepad's south button
  submits (so a gamepad can still finish), Up / Down move a line keeping the column (a remembered x, as text
  editors do), Home / End go to the line's ends and Cmd+Up / Down or Ctrl+Home / End to the text's. Typed and
  pasted line breaks are kept; one-line fields still drop them. Password fields stay one line.
* **The layout gives every caret position** (`TextLayout::carets`: x and line for each code point and the end),
  from the same pass that breaks and wraps the lines, so clicks, the caret, the selection and Up / Down always agree
  with what's drawn. Moves that need it (Up, Down, the line's ends, clicks) wait for the field's next draw, as
  clicks already did (D-111).
* The text is drawn from the top, left-aligned, wrapping as its UI Text says, and scrolls vertically to keep the
  caret's line in view (`scroll` is vertical for a multi-line field). The selection is a rectangle per line.

## D-124 UI animation: tweens (2026-12-02, polish 3.25)

* **A UI Tween** holds tracks (Move, Scale, Fade, Color), each with from and to, duration, delay, an easing (Linear,
  In, Out, In-Out cubic; Back, Bounce, Elastic) and a loop (Once, Loop, Ping-Pong). Its tracks play together; it
  starts **On Show** (each time the element becomes visible), **On Event** (one of its UI events: a tween trigger
  counts as listening, so Hover and Press are produced for it) or **By Script** (`ui.play`, `ui.reverse`,
  `ui.stop`; `UI.Play` ... in C#).
* **Drawn, not laid out:** a tween transforms the element's quads and its children's at draw time (move, scale
  from its centre, alpha, tint), nearest tween first, after a button's state scale. Layout, hit-testing and the
  scene's values are untouched: clicks go to where the element is, and nothing animated is ever saved.
* **As designed until it plays:** a track not yet played has no effect, so editing shows the layout; a finished
  Once track holds its end. Tweens advance in `updateUiInput` (the game, headless runs and the designer's Preview,
  which restores them when it stops), not while editing.
* No rotation yet: UI quads are axis-aligned. Emberwood's menus, banners and prompts use tweens to appear.

## D-125 The on-screen keyboard (2026-12-02, polish 3.26)

* **An on-screen keyboard is ordinary UI**: a root with a **UI Keyboard** and buttons with a **UI Keyboard Key**
  (Character with its text, Backspace, Space, Shift, Enter, Done). Create > UI > On-Screen Keyboard builds a full
  one (digits, letters, punctuation, Shift, Space, Backspace, Done), sized to the canvas's resolution and hidden; it
  can be restyled, rearranged or trimmed like any UI, and kept in a UI document.
* **It's for gamepads only:** it shows when the gamepad's south button starts editing a focused text input (the
  scene's first enabled keyboard is used), with its first key focused. Mouse and keyboard users never see it.
* **While it's open,** the gamepad works the keys (navigation isn't taken by the field, and the south button
  presses keys instead of submitting); key presses edit the field as typing would (undo included). Shift is
  one-shot, and character keys show capitals while it's on (drawn, not written). Done submits; East or Escape
  cancels; either way it hides and the focus returns to the field. A press on the keyboard doesn't end editing.

## D-126 UI in the world (2026-12-02, polish 3.27)

* **A canvas's Render Mode can be World:** laid out at its own resolution and drawn as sprites at its object's
  place (centred on it, following it as a child), sized by Pixels Per Unit (canvas units per world unit), sorted
  with the scene's sprites by its Order, and lit by the 2D lights only when Lit is on. Text and images are laid out
  at twice the canvas units, so small world text stays sharp. Making them sprites reuses the 2D pass's sorting,
  lighting, bloom and batching, with no new render path.
* **Where it shows:** the Game view and the player (with the rest of the UI), and the Scene view (`drawWorldUi`,
  world canvases only). The UI Designer draws a world canvas flat, like a screen one, so it's edited the same way.
* **Input:** the pointer reaches world canvases through the game's 2D camera (`UiInput::world`), so buttons and
  toggles on them can be clicked. They're not keyboard or gamepad stops, and clipping, scroll views and dragging
  controls are for screen canvases (their pointer maths is the screen's).
* Emberwood's wolves carry their health bars as world canvases (a progress bar), replacing the sprite sheet.

## D-127 The designer's selection, Figma-like (2026-12-02)

* At the owner's request the UI Designer's hover and selection look like a design tool's: one blue (`uiSelection`)
  for the hover outline (only the element under the pointer: the faint outlines on every element are gone), the
  selection outline, the handles' borders (white `uiHandleFill` squares, 7 px, still grabbed in a larger area), the
  distance guides and labels, and a size label under the selection. New theme tokens, light and dark.

## D-128 The UI Elements panel's eye and lock, and revealing the selection (2026-12-03)

* **The owner asked** for an eye and a lock on each UI element, and for the tree to open down to an element
  clicked on the canvas.
* **The eye is a designer view, not the game's visibility.** Elements a game shows later (menus, banners) are
  inactive in the scene. Toggling their Active flag to edit them risked saving a menu that is open from the start.
  The eye shows an inactive element, or hides an active one, in the designer only. The game, the player and the
  Game view keep the real flags; in the tree, "hidden" still describes the game.
* **How the eye works:** a small editor-only component, `UiEditorFlags {show, hide, locked}`, marked Hidden and
  NoScript. It exists only on elements that have a flag set, so scene files and diffs don't change otherwise.
  While the designer lays out, draws and previews its canvas, a scoped `UiDesignerView` swaps in the flags the
  eye shows, then restores the game's. The restore leaves a flag alone if something else changed it in the
  meantime, such as a previewed button. Undo snapshots and the Game view never see the swap. During Play the eye
  isn't applied.
* **Lock:** an element is locked when it or any element above it is. A locked element:
  * isn't picked on the canvas; clicks go through, as in design tools;
  * isn't moved, resized, nudged or dragged in the tree;
  * is read-only in the Inspector, with an Unlock button.

  It can still be selected in the tree, renamed from the context menu and deleted, as in Figma.
* **Saved, not per-user:** both are saved with the scene and undoable, like Figma's hide and lock, so the whole
  team sees the same view. Unity keeps scene visibility per user; that can come later if shared state gets in the
  way.
* **Revealing the selection:** when the selection changes, the Hierarchy and UI Elements panels expand the new
  selection's parents and scroll its row into view. This happens once per change, so collapsing a parent
  afterwards sticks.

## D-129 The physics phase's scope and defaults (2026-12-12)

* **Findings and design:** [milestones/physics-design.md](milestones/physics-design.md). The owner approved it
  with the three recommendations below.
* **Rays and overlap checks skip triggers by default.** Rays are used for ground checks, line of sight and aiming,
  where a coin or a zone isn't solid (Unity's default too). A script that wants triggers asks for them. This fixes
  the mid-air jump in both sample platformers without changing their scripts.
* **Interpolation is on by default.** Physics steps at 60 Hz. On 120 and 144 Hz screens, objects drawn at each
  step's pose stutter. Drawn poses are blended between the last two steps. Scripts reading `position` see the
  drawn value, at most one step behind; rays, overlaps and collisions use the body. A per-body switch turns it off
  for pixel-exact sprites.
* **One-way platforms are in this phase; joints and polygon colliders are not.** One-way platforms are a
  platformer staple and small (a switch on Collider 2D). Joints and polygon colliders each need their own Scene
  view editing tools to be usable. They are listed under "Not in this milestone" in the polish plan.

## D-130 Rays and overlap checks that do what they say (2026-12-12, polish 4.1)

* **Findings F1, F2 and F10** in [milestones/physics-design.md](milestones/physics-design.md).
* **Flat parameters, not an options table.** `physics.raycast(from, to, ignore?, layers?, triggers?)`, and
  the same three last parameters on `physics.overlap_circle` and `physics.overlap_box`. The binding generator
  can't pass structs as parameters yet. Flat parameters bind to Lua, C# (named arguments:
  `Physics.Raycast(a, b, ignore: Entity)`) and C++ with nothing new, and the old `raycast(from, to)` calls still
  work.
* **`layers` is a bit mask**, as in Unity, built with `physics.layer("Ground")` from the project's layer names and
  added together. -1 (the default) is every layer. A query sees a shape by its layer alone, whatever that layer
  collides with: queries use a category bit (63) that no shape has and every shape accepts, so contacts don't
  change.
* **Triggers are skipped by default** (D-129), and a ray still skips the shape it starts in, as before.
* **Overlap results are sorted nearest first** by the objects' positions, with ties broken by id, so they're the
  same on every run (headless playtests are deterministic, D-055). Each object appears once, even with several
  bodies (tilemaps).

## D-131 Physics follows changes made during Play (2026-12-12, polish 4.2)

* **Findings F3, F4 and F5** in [milestones/physics-design.md](milestones/physics-design.md).
* **Compare, don't notify.** Once a frame, before stepping (`PhysicsSystem2D::syncActive`), each object's
  Rigidbody 2D, Collider 2D, layer, world scale and pose are compared with what its bodies were built from. That
  catches every writer (the Inspector, scripts writing component fields, undo, gizmos, a moving parent) without
  each one having to say so. Emberwood has 59 bodies, so the cost is a few dozen small comparisons a frame.
* **The least change that does it:**
  * body type, gravity scale, damping and fixed rotation, friction, bounciness, density and layer are changed
    **in place**, so contacts carry on and scripts get no stray collision events;
  * a new size or offset gives the same body new shapes, keeping its pose and velocity;
  * adding or removing a body or collider, switching one on or off, a new scale, shape or trigger flag rebuilds
    the object's bodies and keeps its velocity.
* **Poses:** an object moved by anything but physics has its bodies moved to match, including static colliders
  (a wall dragged during Play) and colliders under a moving parent. Physics remembers the poses it writes, so its
  own moves don't count.
* **Moving a body wakes it** (F5). Box2D doesn't wake a teleported body, so a respawned player who had stood still
  stayed in the air.

## D-132 Gravity is a project setting (2026-12-12, polish 4.3)

* **Finding F9** in [milestones/physics-design.md](milestones/physics-design.md): gravity was (0, -20) in the code,
  in four places.
* **Saved in project.ayana** as `gravity = x y`, written only when it isn't the default, so existing projects and
  their files don't change. A value that isn't two numbers logs a warning and falls back to (0, -20).
* **One settings struct:** `scene::PhysicsSettings2D::from(project)` gives the editor, the player and the headless
  player the same gravity, collision layers and layer names, so they can't drift apart again.
* **Project Settings > Physics** has X and Y fields and a Default button. Like every project setting, a change is
  one undo step (D-052). During Play it applies at once, and so does undoing it.
* **Scripts:** `physics.gravity()` and `physics.set_gravity(v)`, as functions because the binding generator's
  properties belong to entities. A change lasts until Play stops or the game restarts. Changing gravity wakes every
  body, or resting ones wouldn't feel it.

## D-133 Interpolation: smooth motion between physics steps (2026-12-12, polish 4.4)

* **Finding F8** in [milestones/physics-design.md](milestones/physics-design.md); on by default (D-129).
* **How:** before each step, every moving body's pose is kept. After the frame's steps, its object is drawn at the
  blend of that pose and the body's, by how far time is into the next step (`World2D::stepFraction`). The
  shortest way round for rotation. At 120, 144 and 240 Hz every frame now moves by the same amount; before, most
  frames didn't move at all.
* **What reads what:** fixed updates and the physics steps start from the bodies' real poses (they are written back
  first). `OnUpdate` and `OnLateUpdate` read the blended pose, at most one step (1/60 s) behind the body, which is
  what's on screen, so cameras following the player are smooth too. Rays, overlaps and collisions always use the
  bodies.
* **Teleports aren't blended:** moving a body from a script (or the Inspector) resets its kept pose, so a respawn
  doesn't slide across the level.
* **Switches:** `RigidBody2D.interpolate` (on) per body, off for pixel-art objects that must land on exact step
  positions. The headless player turns it off for the whole world, because its reports and playtests read the
  bodies' own positions, so they're unchanged.
* **Scene files:** Rigidbody 2D gains an `interpolate` field. Files without it load with it on.

## D-134 Fast objects, moving platforms and one-way platforms (2026-12-12, polish 4.5)

* **Findings F6 and F7** in [milestones/physics-design.md](milestones/physics-design.md), and one-way platforms
  (D-129).
* **Continuous** (`RigidBody2D.continuous`, off) is Box2D's bullet flag: continuous collision against moving
  bodies too, for small fast objects. Off by default because it costs more; static walls already stop everything.
* **Kinematic bodies moved by setting their pose glide there** instead of teleporting. The target is applied before
  the next step with `b2Body_SetTargetTransform`, spread over that frame's remaining steps so the speed stays even
  at any frame rate (and kept for later on a frame with no step). The body stops once there. Box2D then moves it
  by velocity, so friction carries riders. A move of more than 5 units in one frame is still a teleport, which
  would otherwise fling everything the platform touches at that speed. A script-driven platform isn't blended
  (D-133): it already moves every frame, and a blend would put it behind where the script reads it from.
* **One way** (`Collider2D.oneWay`, off): a Box2D pre-solve callback cancels a contact unless the other shape is on
  the platform's up side (within about 45 degrees of its up direction, which turns with the object) and isn't
  already more than 0.05 units inside it, which means it's passing through from below or the side. The
  continuous-collision callback applies the same side test. A one-way shape is marked through its Box2D user
  data, and only one-way shapes ask for pre-solve events, so other contacts cost nothing extra.
* **Scene files:** the two new fields load as off from files without them.

## D-135 Colliders in the Scene and Game views (2026-12-12, polish 4.6)

* **Finding F11** in [milestones/physics-design.md](milestones/physics-design.md).
* **Outlines.** Show > Colliders (on by default) outlines every collider in the 2D Scene view: faint, with the
  selection's bright and thicker. Triggers use the trigger color (`iconCamera`), solid colliders `axisY`, both theme
  tokens, as before. A one-way platform (D-134) also shows an arrow pointing the way things pass through. With
  Show > Colliders off, the selection's colliders are still outlined, because editing a collider you can't see
  is guesswork.
* **The Game view** gets the same outlines with View > Show > Colliders in Game View (off by default, a saved
  preference). It is off by default because the Game view should look like the game, and on when debugging what
  physics sees, during Play too. The outlines come from the scene's components, so a change during Play shows at
  once.
* **Edit Collider** is a seventh tool on the 2D tool strip, after the tile tools, rather than handles that are
  always on. With the Select tool, dragging a selected object moves it, and collider handles on top of the sprite
  would compete with that and with the Rect-style gizmo. A separate tool makes the drag mean one thing. It shows
  handles on the selected object's Collider 2D:
  * box edges and corners;
  * a capsule's width and height (edges only: its corners are round);
  * a circle's radius, at four points;
  * the middle, which moves the offset.
  As with the Rect tool, the opposite side stays put, Alt resizes around the middle, and snapping (Ctrl inverts)
  rounds to the move step. Clicking only selects in this tool, so an object can't be moved by mistake. With no
  collider selected, a chip says what the tool needs.
* **Units.** Handles work in the component's own units (`size`, `offset`, `radius`) through the object's turn and
  scale, so a drag on a scaled or rotated object edits the same numbers the Inspector shows. A circle's radius
  scales by the larger of the two scales, as physics makes it.
* **Undo.** A drag is one undo step, "Edit Collider", through `EditorCommands::markEdit` (one step while the
  viewport is held). The math (`editor/panels/ColliderEdit`) has no ImGui and is unit tested; `--debug-colliders`
  drags a real handle and checks undo and redo.

## D-136 The physics demonstration, riding platforms, and the step cost (2026-12-12, polish 4.7)

* **A separate scene.** The demonstration is `samples/Sandbox/Assets/Scenes/Physics.scene`, not more of
  Main.scene. Main is the platformer that the C# sample must play identically (D-063) and that the tutorials
  describe. The new scene reuses the platformer's player, coins, camera and HUD. It was written once by
  `makePhysicsDemo` (`--write-sample-scenes`); the file is the source of truth now, as for the other two.
* **Stations**, left to right:
  1. coins at foot height under a one-way plank;
  2. a kinematic platform moved by `position` over a pit;
  3. a trigger zone with its own gravity, around a ledge only reachable inside it;
  4. a Continuous ball fired at 40 units a second at a 0.2-unit wall moving up and down.
  New scripts: `mover.lua`, `gravity_zone.lua`, `launcher.lua`. `camera.lua`'s level edges became properties,
  with the old values as defaults.
* **Riding a platform with a scripted controller.** The demonstration found that the platformer's player didn't
  ride the moving platform. Its controller sets its horizontal velocity every frame, which cancels the friction
  that carries a physics-driven rider (D-134). The usual platformer answer is for the controller to add the
  velocity of what it stands on. For that, a gliding kinematic body now keeps its velocity until the next physics
  step, where it stops unless moved again; D-134 stopped it right after the frame's steps. Scripts therefore read
  its real speed in `on_update`, and it still never drifts, because no step runs while it keeps that velocity.
  At 144 Hz a step carries two or three frames' moves, so the speed reads 1.67 or 2.5 for 2 units a second. A
  rider that adds it moves exactly as far as the platform in the same step.
* **The samples' ground checks** (Sandbox `player.lua`, PlatformerCS `PlayerController.cs`, the 2D tutorial)
  pass the player as `ignore` instead of comparing the hit afterwards, and the controllers add the ground's
  velocity. Static ground reports zero. In Main, the player now also moves with a crate that is still sliding
  under its feet: the scripted 10-second run of the C# comparison (D-063) ends at x 10.74 instead of 10.31,
  the same in Lua, C# and NativeAOT.
* **Proof.** `tests/playtest/test_playtest.py` plays the demonstration headless:
  * the player runs over the coins (score 4), rides across the pit, gets gravity -6 in the zone, and reaches the
    ledge with a jump;
  * the ball, sampled at five moments, is never past the wall.
  The behaviour the phase found already right is now guarded by tests too: stacking, a kinematic body entering a
  trigger once, and sliding over a floor of separate boxes. The break-it probes are retired.
* **Step cost** (`physics benchmark` in tests/test_physics_scene.cpp, skipped by default, run in Release on an
  Apple M1). This is `syncActive` + `step` for one 60 Hz frame, without scripts:

  | Scene | Bodies | First second | Last second | p99 | Max |
  |---|---|---|---|---|---|
  | Emberwood's village (committed scene, 752 objects) | 66 | 0.10 ms | 0.10 ms | 0.12 ms | 0.15 ms |
  | 1,000 boxes dropped onto the ground | 1,001 | 0.9 ms | 1.45 ms | 1.55 ms | 1.65 ms |

  The boxes are still moving and piling up after 10 s (none asleep yet), which is the expensive case. Physics is
  far inside a 16.7 ms frame. In Debug, Emberwood costs about 3 ms, almost all of it the scene-side comparison of
  752 objects, which is worth remembering before shipping Debug builds of large scenes.

## D-137 The effects phase approved: scope and the owner's choices (2026-12-12, polish 5)

* **The findings and steps** are in [milestones/effects-design.md](milestones/effects-design.md): E1 to E14,
  steps 5.1 to 5.7.
* **The owner's answers** (each differs from the recommendation):
  1. **Polygon shadow casters in this phase**, with point editing in the Scene view (drag, add on an edge,
     delete). Polygon *colliders* stay deferred (D-129); only shadows were asked for.
  2. **Casters darken their far side.** The shadow map keeps each caster's nearest edge to the light, so the side
     of a house away from a lamp is in shadow.
  3. **Reflections from a second render** from a mirrored camera, not from the screen, so what is above the view
     is reflected too. It is kept affordable by rendering only the band the reflection can show, at half
     resolution, and by not drawing other water inside a reflection.
  4. **The Emberwood showcase is built on the committed `Village.scene`**, in a separate git worktree, so the
     owner's uncommitted rewrite in the main checkout isn't touched. The owner merges it afterwards.
* **Defaults:** shadows and reflections are off until switched on (Light 2D's Shadows, a new Water 2D), and the
  new particle settings default to today's behaviour, so existing projects look the same.

## D-138 Particle basics: local space, middle values, rotation, shapes, one-shots (2026-12-12, polish 5.1)

* **Findings E1 and E9 to E12** in [milestones/effects-design.md](milestones/effects-design.md).
* **Local space is the object's frame.** A local particle's position and velocity are stored unscaled and
  unturned, relative to the object. Drawing applies the object's current position, rotation and scale
  (`particlePose`), so live particles turn and scale with it. Gravity is turned and scaled into that frame each
  step, so it still pulls down in the world. World particles are born with the object's rotation and scale
  applied to their spawn offset and direction, then stay put. Every particle's drawn size follows the object's
  current scale. Before this, a turned or scaled emitter's effect bent and ignored its scale. Projects with
  rotated or scaled emitters will see the corrected look.
* **No reshuffling.** The new random draws (shape, start angle, spin) are made only when they vary, and the
  circle and ring draw the same two numbers the box does. An emitter that doesn't use the new settings gets
  exactly the particles it always did, which the existing determinism tests check.
* **Middle values** are off by default (`useMiddle`). When on, color and size go start → middle → end, with the
  middle at `middleAt` of the life. A middle at 0 or 1 doesn't divide by zero.
* **Rotation:** `startAngle` and `spin` ranges, in degrees, become radians on the particle. Align to Direction
  points the particle's *top* along its motion (atan2 − 90°), so a vertical streak texture works for rain and
  sparks.
* **Shapes:** Circle samples the disc uniformly (√u radius); Ring is the edge. Outward takes the direction from
  the middle to the birth point, plus the spread; a particle born at the very middle uses Direction.
* **One-shots:** `loop` (on by default), `duration`, and `whenDone`.
  * A one-shot emits only for the part of a step inside its duration. It is **finished** once its last particle
    is gone.
  * Prewarm applies only to looping emitters.
  * Disable and Destroy happen **only in Play**. The scene lists finished emitters during simulated updates, and
    the script system acts on them at the start of the next frame: Destroy goes through the same path as a
    script's `destroy()`, so scripts, physics and sounds let go first. The editor's preview never switches off
    or removes anything.
* **Scripts:** `restart_particles()` starts an emitter again (burst, duration, prewarm). It is named for what it
  restarts, because `restart` alone on an object would be unclear next to `game.restart()`. The design note
  said `restart()`.

## D-139 Particle editing: starting points, preview controls, the Max Particles hint (2026-12-12, polish 5.2)

* **Findings E5 to E8** in [milestones/effects-design.md](milestones/effects-design.md).
* **Starting points** live in the editor (`editor/app/ParticlePresets`), not the engine. They are starting values,
  not a runtime feature, and a game never needs them.
  * They use the plain particle square, so they work in any project.
  * Applying one resets every look and motion setting. It keeps the texture, sheet (columns, rows, frames), seed,
    order and on/off switch, so a project's own particle art survives Start From.
  * Every preset fits its Max Particles, which a test checks.
  * Explosion is a one-shot with When Done = Nothing. Destroy would remove a template the user placed in the scene
    the first time Play ran.
* **Create > Effects** names the object after the preset ("Fire", "Fire (1)"). The step is named "Create Fire",
  and Start From's is "Start From Rain".
* **Pause** is an editor flag (`particlesPaused`): `Scene::update` gets a `particles` switch that holds every
  emitter in place.
  * It pauses all emitters, not just the selected one, so a scene of effects can be frozen and compared.
  * In Play it does nothing; Play's own Pause already stops everything.
  * Restart works in Play and edit mode.
* **The Max Particles hint** estimates rate × longest lifetime, plus the bursts that can be alive at once
  (⌈longest lifetime / interval⌉ for repeating bursts). A one-shot is capped at rate × duration + burst. It is an
  upper bound: a rate with a short average lifetime may fit in fewer.
* **The chip** sits in the Scene view's bottom-right corner, clear of the tool strip on the left and the Edit
  Collider hint at the bottom middle. Its count uses the mono font, like the snap values.
* **The gizmo** now draws the spawn shape (box, circle or ring), turned and scaled with the object, which matches
  where local particles start (D-138).
* **Checked by** `--debug-effects`: create, Start From, pause (no undo step), restart, undo and redo.

## D-140 Lights scale, bloom keeps its size, large maps are culled (2026-12-12, polish 5.3)

* **Findings E2 to E4** in [milestones/effects-design.md](milestones/effects-design.md).
* **Light 2D scales with its object:** the drawn radius is `radius` × the larger of the object's x and y scales,
  the rule circle colliders use. The Scene view's radius ring follows. A scaled light in an existing scene
  becomes larger; none of the samples scales one.
* **Bloom levels follow the view's height:** `bloomLevelsFor(h)` = round(log2(h / 22.5)), between 1 and 8. That is
  5 levels at 720 pixels, the size D-088 was tuned at, and one more for each doubling: 6 at 1440 and 7 at 2160.
  * The smallest level always has about the same share of the height, so the halo does too.
  * A GPU test renders the same picture at 360 and 720 pixels and compares the glow at the same places.
  * The steps are whole levels, so between sizes the reach can differ by up to a factor of √2. Fractional levels
    would need a blend between the last two levels; the test shows it isn't needed.
* **Tile culling:** `buildRenderWorld` takes an optional world rectangle and emits only the tiles inside it, plus a
  tile of margin. When the view has fewer cells than a layer, it looks up the view's cells instead of walking the
  layer.
  * The Scene view, the Game view, the UI Designer's backdrop and the player pass their camera's
    `visibleRect`. A 3D view and headless runs pass nothing.
  * Only tiles are culled. Sprites and particles are few, and their bounds need their textures. Step 5.6's
    reflection render will pass a rectangle that covers what the water reflects.
  * On a 300 × 200 three-layer map a 320 × 192 view emits about 900 of 180,000 tiles. A GPU test checks that the
    culled and unculled pictures are identical, pixel for pixel.
* **The sprite buffer grows:** the instance ring starts at 32,768 sprites a frame and doubles as needed, up to
  1,048,576. It logs each growth once.
  * A growth mid-frame makes a new ring and descriptor set. The old ones are destroyed through the device's
    deferred destruction, so draws already recorded this frame still read them.
  * A GPU test draws 50,001 sprites and checks that the last one appears.
* **Measured** on an Apple M1, Release, Metal, at 1280 × 720 with 2,000 sprites (`AYANA_BENCH=1`, the "benchmark:
  2D lights and bloom" GPU test):

  | Lights | Bloom off | Bloom on |
  |---|---|---|
  | 0 | 0.28 ms | 0.82 ms |
  | 1 | 0.23 ms | 0.87 ms |
  | 50 | 0.26 ms | 0.85 ms |
  | 300 | 0.43 ms | 1.00 ms |

  Lights are cheap: additive quads into a half-resolution buffer. Bloom costs about 0.55 ms at this size, and its
  extra levels at higher resolutions are smaller than the first, so they add little.

## D-141 2D shadows: Shadow Caster 2D, Casts Shadows tile layers, CPU shadow maps (2026-12-12, polish 5.4)

* **Finding E13** in [milestones/effects-design.md](milestones/effects-design.md), with the owner's choices of
  polygons and darkened far halves (D-137).
* **Data:**
  * `ShadowCaster2D` holds Use Collider (on by default) and a shape: Box, Circle, Capsule or Polygon, with size,
    radius, offset and `points`.
  * When added in the Inspector, Use Collider is on only if the object has a Collider 2D. The size and a starting
    polygon come from the sprite's frame.
  * `TileLayer::castsShadows` is off by default. Light 2D gains `shadows` (off), `softness` (0.4) and
    `shadowStrength` (1). Existing scenes look the same.
* **Outlines** are world-space closed polygons:
  * A box gives 4 corners.
  * A circle gives 24 points, its radius scaled by the larger axis, as colliders are.
  * A capsule gives two 9-point half circles.
  * A polygon is turned and scaled with the object.
  * A tile layer gives `mergeCells` rectangles, the ones physics uses.
* **Shadow rows:** each light with shadows, if its circle reaches the view, gets 720 directions. Each holds the
  distance, as a fraction of the radius, where light stops: **halfway between the first caster's nearest and
  farthest crossing** in that direction.
  * This is how "darken far half" works. The caster's near half is lit and its far half is dark, which shades the
    side of an object away from the light without hiding the side that faces it.
  * Each edge is walked only over the directions it covers, so the cost follows what is near the light.
  * Casters that contain the light are skipped.
  * A concave polygon uses its outermost crossings, which is good enough for the shapes people draw.
* **Rendering:** the rows go into an R32Float texture, 720 wide with a row per light, which grows by doubling.
  They are uploaded through a staging ring with one region per frame in flight, shared by every view rendered
  that frame.
  * The light shader reads its row with five taps. The tap spread is softness × the distance past the caster, so
    shadows are crisp at the caster and soft far away.
  * A strength below 1 mixes toward lit.
  * The light instance's unused `uvRect` carries the row, the softness and the strength, so instance data stays
    the same size.
* **CPU and GPU agree:** `shadowLight()` mirrors the shader's filter, for tests and tools.
* **Tests:**
  * CPU: box, polygon, circle and capsule distances, the far half, softness, a light inside a caster, tile layers,
    saving and loading.
  * GPU (Metal and Vulkan): lit in front of a box and on its near half, dark on its far half and behind it, lit
    beside it, and half dark at strength 0.5.
* **Not in this step:** editing caster shapes in the Scene view, and their outlines (5.5).

## D-142 Editing shadow shapes: Edit Shape, polygon points, caster outlines (2026-12-12, polish 5.5)

* **The Edit Collider tool becomes Edit Shape.** It edits the selected object's Collider 2D, or its Shadow Caster
  2D's own shape (Use Collider off).
  * A caster that uses its collider has no shape of its own, so it is edited as the collider.
  * With both, a Collider | Shadow switch at the bottom middle picks which. The choice stays while the tool does.
* **Box, Circle and Capsule casters** go through the collider handles, converted with `casterAsCollider` and
  `setCasterFromCollider`, so they share the edge, corner, radius and middle behaviour and snapping (D-135).
  Their handles are outlined in the new `gizmoShadow` token, so it's clear which shape is being edited.
* **Polygons:**
  * Drag a point. Drag the middle ring to move the offset. Both snap when snapping is on.
  * Double-click within 8 points of an edge to add a point there. While the mouse is near an edge, the edge
    thickens and the click belongs to the tool, so it doesn't pick another object.
  * The selected point is filled. **Delete** removes it while more than three remain.
  * Edit > Delete now runs `deleteCommand()`, which first offers the key to the active tool (`deleteInTool`).
    The tool clears it every frame and checks that the same object is still selected, so Delete never removes a
    point from something no longer being edited. With three points left, Delete does nothing; it doesn't delete
    the object.
  * The steps are named "Edit Shadow Shape" (a drag, one step while the mouse is held), "Add Shadow Point" and
    "Delete Shadow Point".
* **Outlines:** casters are outlined from `shadowOutline()`, the same outline the shadows use, in `gizmoShadow`, a
  light violet that is distinct from colliders' green and blue and from lights' yellow.
  * The selection's outlines always show. Every caster shows with **View > Show > Shadow Casters** (saved in
    preferences, off by default) or while Edit Shape is active.
  * The toggle is in the native View menu and the Scene view's Show pill.
* **A new caster** (Add Component) starts with Use Collider on only if the object has a collider. Its size and
  its starting polygon are the sprite's frame (D-141).
* **Checked by** `--debug-shadows`: drag a point, add a point, Delete it with the object kept, and three undos
  back to the triangle. The collider path still passes `--debug-colliders` unchanged.

## D-143 2D water reflections by a second, mirrored render (2026-12-12, polish 5.6)

* **Water 2D** is a new component (Rendering, the waves icon). Like every new component, nothing changes until one
  is added. Its fields:
  * Size and Offset; the top edge is the waterline;
  * Tint, with alpha as opacity;
  * Strength and Fade;
  * Ripple Size, Ripple Length and Ripple Speed;
  * Order.
* **The rectangle follows its object's position and scale, but not its rotation.** A tilted waterline would mean
  mirroring about a slanted line, and no 2D game in view needs that. The gizmo draws the rectangle the same way.
* **How (the owner's choice, D-137):**
  * Each visible surface renders the band above its waterline again into its own HDR target, from an orthographic
    camera mirrored about the waterline, so the target's top row is the waterline.
  * Lit scenes get their own half-size light buffer per reflection, so lights and shadows are right in the band.
    `LightTarget` now holds the main light buffer and one per reflection.
  * The target is half the band's on-screen size, clamped to 1–2048 pixels a side.
  * `water2d.slang` then draws the rectangle: it samples the target at depth / band, shifted sideways by the
    ripple, multiplied by the tint, and faded by Strength × (1 − depth × Fade).
* **The band** is the water's depth, or 1 / Fade when that is shorter, because past it nothing would show. Strong
  fade therefore renders less.
* **Above the view:** the scene widens the tile-culling rectangle (D-140) and the shadow-light test (D-141) to
  include each visible surface's band. Tiles and lit areas above the screen are then there to reflect.
* **No recursion:** reflection renders draw sprites only, never water. Particles are sprites, so they are
  reflected.
* **Order:** the water draws after the sprites with an order up to its own, then the rest draw. Sprites are split
  into groups only when water is in view; otherwise the sprite path is unchanged. A new Water 2D on a sprite takes
  that sprite's order, so it sits over its own water art.
* **The ripple** is `amplitude × sin(2π (depth / wavelength − speed × time))`. `render::waterRipple()` mirrors the
  shader, so tests check it on the CPU.
* **Gizmo:** the rectangle in a new `gizmoWater` token (light cyan), a 3 pt waterline, and dashed sides up to the
  band's top.
* **Checked by:**
  * `tests/gpu/test_water2d_gpu.cpp`, on Metal and Vulkan:
    * a mirrored red square, including one wholly above the view;
    * tint, fade, strength and order;
    * a ripple shift;
    * the scene gathering the surface scaled with its object, with Fade shortening the band;
  * `--debug-water`: one undo step "Add Pond", undo and redo.

## D-144 The effects demonstration; the particle presets move to the scene library (2026-12-12, polish 5.7)

* **The presets move from editor/app to engine/scene** (`ayana/scene/ParticlePresets.h`, namespace `ayana::scene`).
  * They are plain emitter settings with no editor code, and the sample scene generator needs them.
  * The editor's header forwards the names, so the editor code using them didn't change.
  * They add nothing to a shipped game unless a game calls them. They aren't AI and have no editor-only data, so
    D-043 doesn't apply.
* **Sandbox's `Scenes/Effects.scene`**, written by `--write-sample-scenes` from `makeEffectsDemo()`, walks past:
  * each preset;
  * a shadow-casting lamp, with crates, a moving box with its own caster, the player and a brick wall;
  * an explosion on E (`Scripts/burst.lua`, a one-shot with When Done: Nothing);
  * a reflecting pond under rain.
* **The other sample scenes aren't rewritten.** The writer would only give them new random ids, so only the new
  scene and its script are added.
* **Shadow-casting tiles are on their own layer** ("Walls"), not the ground. A whole ground that casts lets light
  into its near half and darkens the far half (D-141), which reads as lit dirt. A wall-sized caster looks right.
* **The explosion plays once as the scene starts.** Particle emitters have no "play on start" switch; adding one
  for a demo wasn't worth a new field. `restart_particles()` then plays it again on E.
* **Checked by** two headless playtests (tests/playtest, Effects):
  * after 3 s the looping presets have particles and the explosion is spent;
  * E replays it (more than 10 particles, `bursts` 1);
  * the moving box travels more than 3 units through the lamp's light.

## D-145 Water 2D for top-down ponds: Ellipse, Reflect From Order, coverage (2026-12-12, polish 5.7)

Emberwood's pond showed three things D-143 lacked: it's an oval painted into the ground image, and it's seen
from above.

* **Shape: Ellipse** draws only the oval inside the rectangle. The edge is smoothed over one pixel with `fwidth`.
  The gizmo draws the oval.
* **Reflect From Order** (default −1000, which reflects everything) leaves out sprites below it in the
  reflection render.
  * Seen from above, the band beyond a pond is ground. Mirroring it would paint grass into the water.
  * Side-view games keep the default, so their sky and hills are reflected.
* **Coverage:**
  * The reflection target is now cleared to transparent, not to the ambient-lit clear color.
  * The water blends it premultiplied (One, OneMinusSrcAlpha). Reflected sprites cover the water by their
    alpha, and additive glows, which leave alpha alone, add their light.
  * Where nothing is reflected, the water art underneath shows instead of a flat dark color.
  * A side-view scene whose sky sprite fills the band looks the same as before.
* **Checked by** GPU tests on Metal and Vulkan:
  * an ellipse's corner shows nothing, where a rectangle's does;
  * a ground sprite under Reflect From Order is left out, and the bar above it is still reflected;
  * a sprite under the water shows through where nothing is reflected, and is covered where something is.

## D-146 Sprite batches start at their first vertex: one uniform block per pass (2026-12-12, polish 5.7)

* **The finding:** Emberwood with Water 2D stopped on "uniform ring overflow".
  * Every sprite batch took its own 256-byte uniform block, only to carry its first sprite's index.
  * A Y-sorted scene changes texture almost every sprite, so it has hundreds of batches. A reflection draws them
    all again, and the 256 KB per-frame ring holds 1024 blocks.
* **The fix:**
  * The sprite shader pulls sprite `vertex / 6`, corner `vertex % 6`.
  * Each batch is drawn as `draw(6 × n, 1, 6 × first)`.
  * One uniform block serves the whole pass: the 2D and 3D sprites and the game UI.
* **Not growing the ring:** offsets handed out earlier in a frame point into the current buffer. Growing
  mid-frame would invalidate them, and growing only between frames would drop the first heavy frame.
* **The vertex index must include the first vertex:**
  * SPIR-V's raw `VertexIndex` does, so the shader uses `SV_VulkanVertexID` (Slang's plain `SV_VertexID`
    subtracts the base).
  * On Metal, Slang emits `[[vertex_id]]`, which counts from `vertexStart`.
  * The light pass still uses its one block per pass and the instance index.
* **Checked by** a GPU test, on Metal and Vulkan: 1500 alternating-texture batches under a reflection, two
  frames running. It stops on the assertion without the fix.

## D-147 The Emberwood showcase: shadows and a reflecting pond (2026-12-12, polish 5.7)

* **Built in the generator**, `tools/emberwood-assets/build.py`, which writes Village.scene, so the determinism
  check still holds.
  * It was made in a separate git worktree on branch `polish/effects-emberwood`, from the committed scene
    (D-137). The owner's uncommitted rewrite of the main checkout's Village.scene stayed untouched.
  * The owner merges the branch after their own changes. Their rewrite will need the same additions, which are
    small enough to copy: the `SHADOWS` light settings, `CASTER` / `trunk_caster`, and the Pond block.
* **Lights that cast:** the campfire, the six torches and the four lamps (softness 0.45, strength 1).
  * The window glows, the wolves' spirits, the hero's lantern and the shrine don't. They sit inside or on what
    would cast, or would make every step flicker.
* **Casters:**
  * From the box colliders at their feet (seen from above, a footprint shadows the ground beyond it): the houses,
    the well, fences, clutter, rocks, the chest, the hero and the wolves.
  * A circle at the trunk's foot for the 204 trees within two cells of the paths. The deep forest is never near
    a light.
  * The torches and lamps themselves don't cast, or each would shadow its own light.
  * The campfire's box contains its light, so it's skipped by D-141 in any case.
* **No tile walls:** Emberwood's ground is one painted image, with no tile walls to cast.
* **The pond** is a Water 2D (D-143, D-145):
  * an Ellipse 0.3 inside the painted shore;
  * order −19, over the painted water, with the glints moved to −18 so they sparkle on top;
  * Reflect From Order −4, which leaves out the ground and the blob shadows (−5);
  * Fade 0.18, Strength 0.6, a blue tint and slow ripples.
  * It mirrors the fence and the trees beyond it, and the hero when they stand on the north bank.
* **The finding it led to:** the reflection's second pass ran the uniform ring out (D-146), fixed in the renderer.
* **The look:** Emberwood's ambient is a bright night (0.55, 0.57, 0.8), so shadows take away only the light the
  fires add. They read as darker wedges behind props, not black. Changing the scene's mood is the owner's call.
* **Checked by** `tests/playtest/test_emberwood.py` on the branch (combat twice identical, the quest, the
  generator's bytes) and screenshots.

## D-148 Phase 6 targets: sanitizers on every push, every editor check in CI, 50,000 sprites at 60 fps (2026-12-12, polish 6)

* **The owner's answers** to the three questions in [stability-design.md](milestones/stability-design.md): do what
  is done elsewhere, and aim for what the industry considers excellent.
* **Sanitizers on every push:** a Linux job builds with AddressSanitizer and UndefinedBehaviorSanitizer and runs the
  tests. Godot does this on every push and pull request; LLVM and Chromium keep sanitizer builds running all the time.
  Nightly runs find a bug a day after it lands, when it's harder to trace to its change.
* **Every editor check in CI:** all `--debug-*` checks become pass/fail tests on Linux (lavapipe), each on its own
  copy of the project. Godot, Unity and Unreal run their editor tests in CI.
* **Large 2D scenes:** the usual measure is a bunnymark-style test (moving sprites, one or a few textures). Godot,
  Bevy and Unity draw tens of thousands at 60 fps on a laptop. The target, in Release on the M1:
  * **50,000 moving sprites at 60 fps in the player**, at the 99th percentile;
  * 20,000 while playing in the editor;
  * Emberwood under 16.6 ms at the 99th percentile in both.
  * These are checked by a `perf` test label, run by hand: frame times on shared CI machines vary too much to fail
    a build on.

## D-149 Damaged files, the three crashes, Lua compiled once per file (2026-12-12, polish 6.1)

* **The damaged-files test** (`damaged_files`): five sample files, 400 corrupted versions each, from a fixed seed.
  * Even rounds damage the text anywhere (bytes, cut or repeated ranges, stray brackets, keywords). Odd rounds only
    swap numbers for extremes (NaN, infinity, 1e30, the integer limits), so more versions load and reach the systems.
  * Each version is either refused with a message, or loads, saves, loads again and runs three frames.
  * `AYANA_FUZZ_ROUNDS` sets the count, for longer runs by hand.
* **S1, fonts:** `extractFontFace` wrote through a pointer into a buffer it had just grown. It now uses indexes.
* **S2, particles:** a huge Rate looped for ever, since `pending -= 1` doesn't change 1e30.
  * Pending is capped at the emitter's maximum plus one. Every normal rate gives the same particles as before,
    because anything beyond the maximum was already skipped.
  * An increment that isn't a number (an infinite rate over no time) counts as none.
* **S3, shadows:** an outline with a point that isn't finite is dropped, and a light whose position or radius isn't
  finite casts nothing. NaN angles have no direction, and converting them to an index was undefined.
* **Lua compiled once per file:** every copy of a spawned object compiled its script again.
  * The sanitizer build found it: 32 spawns inside one another overflowed its 8 MB stack.
  * The bytecode is cached by the script's text, so a reload that changes the file compiles again.
* **Stack sizes:** the normal Debug and Release builds pass the nested-spawn test with 512 KB of stack, half of
  Windows' 1 MB default. The sanitizer build needs about 16 MB. Its CI job raises the stack limit, as sanitizer jobs
  usually do (`ulimit -s`).
* **Checked by:**
  * each fix's test fails without it, under the sanitizers: the font test reports use after free, the shadow test
    undefined behaviour, and the particle test hangs;
  * the whole suite passes under AddressSanitizer and UndefinedBehaviorSanitizer.

## D-150 Fonts checked before stb_truetype reads them; more damaged-file tests (2026-12-12, polish 6.1)

* **The finding:** stb_truetype doesn't check ranges; its own notes say not to use it on untrusted fonts. A
  damaged copy of Inter crashed it on load, and a CFF (`.otf`) font is read with a 512 MB bound instead of its
  table's length. Users import fonts, so a truncated download could take the editor down.
* **The fix: a check, in `Font.cpp`, of everything stb reads,** done once at load:
  * the table directory, and the tables stb needs (`head`, `hhea`, `maxp`, `hmtx`, `loca`), each long enough for
    the glyph count;
  * an em size between 16 and 16384 units;
  * the character map stb picks, inside the `cmap` table. A format 4 map's search fields are rewritten to what its
    segment count implies, because stb follows them blindly;
  * every TrueType glyph within its own bytes, and composite glyphs at most 8 deep, with no cycles. A glyph that
    fails is drawn as nothing; the font still loads;
  * `kern` and the parts of `GPOS` stb reads. If they're bad, kerning is dropped and the font still loads;
  * CFF: stb's own init, copied with the table's real length, so its bounded buffers clamp every read.
    `STBTT_assert` no longer stops the program.
  * Glyph indexes past the font's count give glyph 0, and a glyph box over 8 ems draws nothing.
* **Not OTS or FreeType:** Chrome checks fonts with OTS, but it brings zlib and brotli, and FreeType's licence isn't
  on the D-003 list. HarfBuzz (MIT) is the likely path when text shaping comes; it parses fonts safely.
* **Installed fonts still load:** 368 of the 370 fonts on the development Mac load, and none has a glyph marked
  bad. The two refused (a bitmap-only font, and one with CFF2 outlines) were refused by stb before too.
  * A format 4 map is bounded by the `cmap` table, not its own 16-bit length field: large maps overflow that field,
    and fonts in use rely on the bytes past it (Diwan Thuluth).
  * The check adds about 0.15 s to loading a 50,000-glyph font in Debug.
* **More damaged-file tests** (`damaged_files`; the editor's in `editor_commands`):
  * images, fonts, glTF models and WAV sounds: cut short, bits flipped, size fields set to extremes;
  * `project.ayana` and `.meta` files;
  * editor layouts.
  * `AYANA_FUZZ_FONT` adds a font for longer runs by hand; a system CFF font ran 2,000 damaged copies clean.
* **Found by them and fixed:**
  * a layout file with NaN, infinite or negative split sizes was accepted, and deep nesting overflowed the stack.
    Sizes are now checked, and nesting stops at 32;
  * `ui_scale=nan` in the preferences passed through `std::clamp` (comparisons with NaN are false);
  * `project.ayana` lines that aren't `key = value` were skipped silently. Now one warning names the first one.
* **Checked by** the whole suite under AddressSanitizer and UndefinedBehaviorSanitizer. The layout test crashes
  without its fix.

## D-151 The sanitizer build: an option, presets and a CI job on every push (2026-12-12, polish 6.2)

* **`AYANA_SANITIZE`** (off by default) builds everything with AddressSanitizer and UndefinedBehaviorSanitizer,
  dependencies included, so a bad read inside Luau or stb is reported where it happens.
  * UBSan doesn't recover (`-fno-sanitize-recover=undefined`): a report fails the test.
  * MSVC is refused. Its ASan has no UBSan, and Windows CI already runs the plain tests.
* **Presets:** `macos-asan` and `linux-asan` (Debug). Their test presets set `ASAN_OPTIONS` and `UBSAN_OPTIONS`.
* **The CI job** (`sanitizers`, Linux) runs on every push and pull request, like the other jobs. It runs the unit
  tests, then the GPU and smoke tests on lavapipe under Xvfb.
  * It raises the stack limit (`ulimit -s unlimited`): with sanitizers, the nested-spawn test needs about 16 MB
    (D-149).
  * `tools/linux/build-and-test.sh` reproduces it in Docker with `AYANA_SANITIZE=1`.
* **Leak detection is off for now** (`detect_leaks=0`). macOS on Apple silicon doesn't support it. On Linux it's
  tried separately, once the job is green without it.
* **The first Linux run** found a signed overflow that macOS's run missed: a tile at the grid's last cell made
  `Shadows2D` compute `x1 + 1` in `int`. The edge is now computed in float, with a test.

## D-152 The status bar's frame rate and memory can be hidden (2026-12-12, polish 6)

The website wants clean editor screenshots, and the status bar always drew the editor's own fps and memory use.

* **A preference:** Preferences > Performance > *Show frame rate and memory*, saved as `status_stats` (on by
  default). Off hides both items; the Git item keeps its own `git_status` preference.
* **For screenshots**, pass `--pref status_stats=0` (and `--pref git_status=0`). Like every `--pref`, it isn't
  saved.
* Not a status-bar right-click menu: one more toggle beside the existing ones is enough for now.

## D-153 Editor checks that pass or fail (2026-12-12, polish 6.3)

The scripted editor runs (`ayana-editor --debug-…`) only logged what they saw, so a broken result passed unnoticed.

* **`check(condition, what)`** records each observation (`editor/app/checks/Checks.h`). The run fails when a
  check doesn't hold **or when anything logs an error**: the editor lists the failures and exits with code 1.
  * A script that provokes an error on purpose (a broken script, a damaged file) declares it first with
    `expectErrors(n)`.
  * A converted script calls `endCheck()` on its last step, so it quits by itself: no `--frames` needed.
* **One file per area** in `editor/app/checks/` (`LayoutChecks.cpp` first). `EditorApp.cpp` keeps the option
  parsing.
* **ctest:** `ayana_editor_check(<name> <project> [args])` in `tests/CMakeLists.txt` runs
  `tests/editor/run_check.py`, which copies the project to a temporary folder first, because checks save files.
  The tests are labelled `gpu` and `editor`, so Linux CI runs them under Xvfb.
* Scripts must not depend on the real mouse. Fullscreen Panel takes the panel under the pointer before the
  focused one, so `--debug-layouts` moves the pointer to the Console it focuses.
* The checks are converted area by area. Until a check is converted, it still only logs.
* With `--screenshot`, `endCheck()` lets the run go on to its frame count, so the picture is still taken on the
  frame the check's comment names.
* The 2D editing checks (`paint`, `lighting`, `effects`, `colliders`, `shadows`, `water`) are in `Edit2DChecks.cpp`
  and run at `--size 1440x900`. They replace `tests/editor/test_editor_checks.py` from the Windows branch, which
  matched their log lines with patterns. The checks now judge their own results, and a stray error fails them too.
* The scene editing checks (`edit`, `prefab`, `scene-io`, `file-undo`) are in `SceneEditChecks.cpp`. `scene-io`
  now saves into the project copy, not a shared file in the system temp folder, so parallel runs don't collide.
* The panel checks (`palette`, `tabs`, `inspector`, `menus`, `filesystem`, `assets`) are in `PanelChecks.cpp`.
* A check never stops at the Unsaved Changes dialog, like a run with `--frames`: nobody is there to answer it.
* **Every script that checks something is converted** (polish 6.3 end): 36 `editor_check_*` tests, labelled
  `editor`. The later ones were converted where they stood (`Debugging.cpp`, `CSharpScripts.cpp`, `CppModules.cpp`,
  ...): moving long mouse scripts between files only copies them.
* `allowErrors(true / false)` allows a compiler's errors, whose number differs between compilers, while a script
  breaks code on purpose. It returns how many came, so the script checks that the failure really reached the Console.
* `run_check.py` can add a file to the copy (`--add`), append to one (`--append`, the UI overlay's canvas), give a
  scratch folder (`{tmp}`, for the Hub), and run with no project (`-`). A run that checked nothing fails.
  `ayana_editor_check` takes `TEST`, `FIXTURES` (the generated C# and C++ test projects) and `ARGS`.
* Not checks, so not converted: `--debug-floating`, `--debug-chrome`, `--debug-topbar-level` and `--debug-live` only
  set the editor up for a screenshot, as do the `eye`, `menu`, `borders` and `keyboard` endings of
  `--debug-ui-inspector`. `--debug-recovery`'s stages crash on purpose and `editor_recovery` (`test_recovery.py`)
  checks them from outside.
* `click-search` posts its click through macOS's event queue and moves the real pointer, so it runs on macOS only
  and alone (`RUN_SERIAL`).
* Two scripts were changed to make them checkable: `--debug-console` checks after its click, because a check's log
  line would scroll the rows it aims at; `--debug-reload` records each reload and compares the whole sequence.

## D-154 File operations don't mark the open scene unsaved (2026-12-13, polish 6.3)

New Folder, Rename, Delete, New Scene and Project Settings are undo steps (D-052) that only change files. They used
to mark the open scene unsaved ("•"), so opening another scene after making a folder asked to save a scene nobody had
changed. Found by the converted `--debug-assets` check.

* A step with no scene change gives the scene's saved state back as it was before the step. Undoing or redoing it
  doesn't change that state either.
* Steps that change the scene and files together (Apply Prefab) still mark it unsaved.
* An edit that changes nothing and makes no step keeps the old behaviour (unsaved), so a change the scene diff
  can't see is never treated as saved.

## D-155 A copied or moved C++ project builds again (2026-12-13, polish 6.3)

`Library/` travels with a project that is copied or moved. Its C++ build folder (`Library/Build/Native`) was
configured by CMake for the old place, and every later build failed with Ninja's "build.ninja still dirty after 100
tries". Found by running the converted `--debug-cpp` check on a copy of a test project.

* Before a build, the build folder's `CMakeCache.txt` is read. If it was configured for another `Source/` folder, the
  build folder is removed and configured again here. The log says so.
* A unit test copies a built project to a new folder, changes it, and builds the copy.

## D-156 The layout on quit, and a settings folder of the editor's own (2026-12-13, polish 6.4)

Quitting in Fullscreen Panel kept the one-panel layout for every later start. The check for it (`--debug-quit-layout`)
found three more bugs, all in how a start from the saved layout (`editor-layout.ini`) picks its tabs:

* **Quitting in Fullscreen Panel or Focus Mode** ends the mode first, then lets the whole layout settle for a few
  frames the way View > Layout applies one, before ImGui writes the ini. Only when the layout is saved at all.
* **Focus Mode changed the selected tab.** Hiding the side areas changes the dock tree, and ImGui then selected the
  central area's last tab, the UI Designer. The tabs selected when the mode begins are selected again at both ends.
* **A start from the saved layout switched to the UI workspace.** On the first frame no tab has been laid out, so
  every panel still counts as its node's selected tab, the UI Designer included. The UI workspace now waits for the
  third frame.
* **A start from the saved layout selected Assist over the Inspector.** ImGui focuses each new window, so the last
  panel made keeps the focus, and its tab bar then selects it over the saved tab. Once the saved tabs are known
  (frame 2), they are focused again, the central one last.

To test this without the owner's own settings: `--settings-dir <dir>` / `AYANA_SETTINGS_DIR` puts the settings,
layouts and recent projects in that folder, and `--projects-dir <dir>` / `AYANA_PROJECTS_DIR` is where new projects
and the first-run Emberwood go instead of `~/Ayana Projects`. A scripted run with its own settings folder saves into
it, since it can't touch the user's settings. `editor_quit_layout` (`tests/editor/test_quit_layout.py`) starts the
editor three times per mode: once to write the settings, once to turn the mode on and quit, once to check.

## D-157 Speed and memory, measured by the apps themselves (2026-12-13, polish 6.5)

* **`--frame-stats FILE.json`** (player and editor) writes the mean, median, 99th percentile and worst frame time and
  the peak and final resident memory, from frame 31 on. Measured **without vsync**: the numbers are the work, not
  the display's rate. In a window on macOS the player is still held to the display's rate (120 Hz on the M1's
  display); the editor isn't.
* **The moving-sprites test** (`tools/perf/make_sprite_scene.py`) adds N coins to a copy of the Sandbox, all in
  view, each animated and spinning (a Rotator), at 0.4 scale: about 26 pixels across, a classic bunnymark sprite. At
  full size 50,000 of them measure the GPU's fill rate (50 ms a frame, the CPU waiting two thirds of it).
* **What it found**, all fixed:
  * `Scene::all()` rebuilt the hierarchy order on every call, about 20 times a frame. It's kept until the
    hierarchy changes, and still returned by value, so callers that change the scene while they iterate are safe.
  * Physics tracked every object, so every frame it described all 50,000 plain sprites (a world matrix and an
    `atan2` each). It tracks what has a collider, body or tilemap, as it already did for objects added later.
  * The game UI walked every object about 20 times a frame. It walks only the UI subtrees (`uiObjects()`).
  * **The 22 KB per sprite** measured in the design was memory malloc had freed but kept after reading the scene
    file (live data is about 1.4 KB per sprite). After a scene is opened the freed memory goes back to the system
    (`releaseFreedMemory()`): 50,000 sprites now end at 142 MB against 98 MB for the plain Sandbox, so less than
    1 KB each.
* **Budgets** (`perf_budgets`, label `perf`, registered with `-DAYANA_PERF_TESTS=ON`, for Release on the M1). Not
  in CI: shared runners can't hold a frame-time budget. Release, M1, 1440 x 900:

  | Case | Mean | p99 | Budget |
  |---|---|---|---|
  | Emberwood, player | 8.3 ms | 9.8 ms | p99 under 16.6 ms |
  | Emberwood, playing in the editor | 3.8 ms | 12.3 ms | p99 under 16.6 ms |
  | 20,000 moving sprites, playing in the editor | 11.6 ms | 14.5 ms | p99 under 16.6 ms |
  | 50,000 moving sprites, player | 15.4 ms | 31.4 ms | mean under 16.6 ms |

  The 50,000-sprite case averages 65 to 70 fps, but its worst frames still reach 25 to 35 ms, irregularly, and vary
  run to run; its budget is the mean until they're found. Before the fixes it ran at 59 ms (17 fps).
* **`--debug-long-session`**: six rounds of 100 edits (moves; sprites created and deleted), undo all, redo all, and
  two play / stop cycles; 600 edits and 12 cycles. It fails if the edits don't undo and redo exactly, or if memory
  keeps growing after the first round. Today it stays within 1 MB (110 MB in Debug). A 2 MB-a-round leak makes it
  fail.

## D-158 First run and window size, checked (2026-12-13, polish 6.6)

* **`editor_first_run`**: an empty settings folder (`--settings-dir`, D-156) and projects folder (`--projects-dir`)
  stand in for a new account. The first start copies Emberwood, builds its C# and opens the Village, with no errors,
  and remembers it as a recent project; the second start shows the Hub and copies nothing. It runs where .NET is,
  since the template is C#.
* **`--debug-resize`** sizes the window from 600 x 400 up to 3840 x 2160 points (4K pixels at 2x, and more). At each
  size the window is never below its minimum and has the size asked unless the screen holds it smaller, and every
  open panel lies inside it. `--debug-resize-shots DIR` saves a picture of each size. It runs at UI scale 1 and 2
  (`editor_check_resize`, `editor_check_resize_ui2`). The display's own scale can't be changed from a program; the
  UI scale goes through the same layout code.
* **What it found:** the window's minimum size ignored the UI scale. The minimum is worked out in UI units, which
  are `ui_scale` points each, so at UI scale 2 the window could be half the size its panels need, and their
  contents overlapped. It's now in points. And a minimum is never larger than the screen's usable area, so on a
  small screen at a large UI scale the window can still be placed, and the panels share what there is.
* At UI scale 2 on a 1512 x 982 laptop screen a few things still touch: the Scene view's Show and grid buttons, and
  the Inspector tab's close button on its title. The screen is simply too small for that much UI; at UI scale 1 the
  minimum window (1180 x 535) lays out cleanly.

## D-159 C++ hot reload on Linux; editor checks never hang silently; memory not judged under AddressSanitizer (2026-12-13, polish 6)

The C++ checks (`editor_check_cpp`, `editor_check_cpp-hotreload`) timed out on both Linux CI jobs from `0c8ab6c` on,
with nothing logged: `run_check.py` gave the editor 600 s and kept its output in a pipe, and ctest stopped it at 300 s.

* **The cause, found from the log this made visible:** saving a `.cpp` file never started a build on Linux. The editor
  compares the newest file in `Source/` with the time of its last build attempt, which started as
  `file_time_type{}`. libstdc++'s file clock counts from 2174, so that zero is later than any real file; libc++'s
  (macOS) counts from 1970, so it worked there. It starts at `file_time_type::min()` now. This was a real bug for
  Linux users, not just the test: C++ hot reload never fired after opening a project whose module was up to date.
* **`run_check.py`** writes the editor's output to a file, gives up after 270 s (before ctest's 300 s), stops the
  editor's whole process group and prints the last of its log. A file, not a pipe, so a build tool the editor started
  can't keep the runner waiting after the editor exits.
* **The C++ checks** give up after 150 s waiting for a build result, and say which result they waited for.
* **`long-session` under AddressSanitizer** reports memory but doesn't judge it: ASan keeps freed memory in quarantine,
  and the resident size moved by tens of MB between rounds with no trend (830, 810, 809, 780, 819, 814 MB).
* **`script-cards` clicks** wait up to 8 frames for their target. Under a heavily loaded machine a menu sometimes
  wasn't open yet on the frame the click aimed. `edit` showed the same kind of failure once in several full parallel
  runs on the M1; it is fixed-frame too and is left as it is until it fails again.

## D-160 Editor checks ignore the real mouse (2026-12-13, polish 6)

On a laptop screen the 1440x900 check window covers most of the display. A full `ctest` on Windows failed seven
click-driven checks (`edit`, `paint`, `inspector`, `console`, `platformer`, `script-cards`, `ui-designer`) while the
machine was in use, and all seven passed again with the mouse left alone.

* **While a scripted check runs** (any `--debug-*` flag), ImGui gets no real pointer input: the SDL mouse events,
  the window's mouse enter / leave and focus events, and the global pointer position the SDL backend polls each
  frame while the window has focus but not the pointer. Only the positions and clicks the scripts queue reach it.
  The platform layer still sees every event; only ImGui's input is filtered (`ImGuiBackend::setIgnoreRealMouse`).
* **Focus changes too:** losing focus makes ImGui release the held buttons, which would end a scripted drag.
* **`--debug-click-search`** keeps the real mouse: it posts its click through the OS on purpose.
* D-153's rule that scripts must not depend on the real mouse still holds; this makes the real mouse unable to
  interfere as well.
* **The `debugger` check on Windows** used `true {file}` as its stand-in script editor. Windows has no `true`, so
  `start` showed a "Windows cannot find 'true'" box and the editor waited on it until the check timed out (it only
  passed when someone closed the box). It uses `attrib {file}` there, which only prints the file's attributes.
  `run_check.py` ignores a temp folder it can't remove yet: the stand-in can still hold the inherited log for a
  moment after the editor exits.

## D-161 Tile cells from a missing or far mouse position (2026-12-13, polish 6)

With the real mouse ignored during checks (D-160), ImGui's mouse position stays "none" (-FLT_MAX) until a check moves
it, and the Scene view's tile tools turned it into a cell: a float far outside int's range, converted to int, which is
undefined (the sanitizer job's UBSan stopped on it in `editor_check_paint`). A user could reach it too, with the
pointer outside the window.

* The tile tools do nothing while there is no mouse position; a stroke in progress resumes when the pointer returns.
* Every world-to-cell conversion in the Scene view goes through `cellAt()`, which floors and keeps the result within
  ±1,000,000,000 (NaN gives the low end).

## D-162 Changes within one clock tick of the file system (2026-12-13)

On Windows a file's write time only moves on the system clock tick (about 15.6 ms). Two saves of a prefab within one
tick kept its write time, so the asset database didn't report the second one and `PrefabLibrary` kept the old
version: the `scene` test "prefabs: duplicate, revert, apply and update instances" failed about once in 60 runs, and
the editor's Apply Prefab could leave other instances on the previous version.

* **Racy files are hashed, as git does.** A file written within 2 s before a scan (longer than any file system's time
  step) may change again without its write time moving, so `AssetDatabase` keeps a hash of its content. The next
  `refresh()` compares hashes when time and size match, and reports a different content as Modified. A settled file
  isn't hashed, so a refresh still costs one directory scan.
* **`AssetInfo::revision`** counts the changes reported for a file. Caches compare it as well as `modified`:
  `PrefabLibrary` and the Inspector's Lua property cache. The other caches reload on the change reports.
* Nothing is asked of the code that writes files: external editors that save twice quickly are covered too.

## D-163 M3-B starts with Ayana MCP (B0) (2026-12-13, M3-B planning, from the project owner)

The owner asked for a layer that lets any outside AI agent (Claude Code, Codex, Grok, ...) act on the engine while
they build a game, and chose to start with it. Plan: [milestones/M3-B0-mcp-plan.md](milestones/M3-B0-mcp-plan.md).

* **B0, before B1:** an MCP server in the editor. The agent runs on your side with your own subscription, so the
  editor needs no API keys, HTTPS client or keychain; D-046's open questions stay with B1's built-in provider.
* **One core for every AI front end:** the tools, Proposals and undo steps in `editor/assist/` serve B0 and later
  B1's panel, B2's "Fix with AI" and B3's Flow editing.
* D-043 holds: editor-only, never in `ayana-player`, the engine libraries or a game.

**Would change if:** the owner wants B1's built-in provider first.

## D-164 How agents connect, and consent (2026-12-13, M3-B0 planning)

* **A stdio relay, `ayana-mcp`**, which agents start as a local MCP server, talks to the running editor over
  `127.0.0.1` with a random token, found in `<project>/Library/mcp.json` while the server is on. Every MCP client
  can start a program; few can reach a server inside another app otherwise.
* **Both protocol versions:** MCP 2026-07-28 (stateless, `server/discover`) and the `initialize` handshake of
  2025-11-25 back to 2025-03-26, which most agents released before it use. Tools only.
* **Off by default, per project** (Project Settings > AI). Turning it on is the project's opt-in to sending
  project data (D-046), to the model the agent uses. The first connection from each client asks to be allowed;
  a banner with Disconnect shows while one is connected; every call is logged.

## D-165 Agents' changes are Proposals, accepted by hand (2026-12-13, M3-B0 planning)

* `propose` takes a batch of operations, validated whole before the card shows, applied on Accept through
  `EditorCommands` between `beginStep` / `endStep`: one undo step named after the agent ("Claude Code: Create
  Crate"). Reject changes nothing. Cards wait while playing.
* **Strict (D-044):** no auto-accept in B0. A session-wide auto-accept would need a new decision.
* **Agents may still edit script files directly** with their own file tools, like any external editor; the editor
  hot-reloads them. Those edits aren't Proposals and aren't in the editor's undo, which the docs say. `propose`'s
  script edits (unified diffs) are the reviewed, undoable path.

## D-166 nlohmann/json for JSON (2026-12-13, M3-B0 planning)

MCP is JSON-RPC, and the project had no JSON parser (the manifest is written by hand and read by Python).
**nlohmann/json 3.12.0** (MIT, D-003), header-only, pinned in `cmake/Dependencies.cmake`, used by the editor and
`ayana-mcp` only. Chosen over yyjson for its plain C++ API; the messages are small, so speed doesn't matter here.

## D-167 Agents' consent is kept per machine, in Library (2026-12-14, M3-B0 step 4)

* **Project Settings > AI** turns Ayana MCP on for the project. The switch and the agents the user allowed live in
  `<project>/Library/ai.ayana`, not in `project.ayana`: Library is the editor's per-machine folder and isn't
  committed, so one person's opt-in to sending project data (D-046) never reaches a teammate who clones the repo.
  It also keeps the setting out of the engine's `assets::Project`, which the player reads (D-043).
* **Agents are known by their client name** (`clientInfo.name`, e.g. "claude-code"). The spec says not to trust it,
  and it isn't the lock: the token in `mcp.json` is. The name only records the user's answer to "Claude Code wants
  to work in this project". Allow is remembered (Project Settings lists them, with Forget); Deny lasts until the
  project closes.
* While an allowed agent is connected, a neutral strip under the top bar says so, with Disconnect (STYLE.md). The play
  banner takes its place during Play.
* The server answers whatever is still waiting (prompt, cards) before it stops: closing the project, turning AI off
  or quitting.

## D-168 Agents' run tools act without a card (2026-12-14, M3-B0 step 7)

* **`play`, `stop`, `screenshot` and `playtest` act at once** for an allowed agent, with no card: they change no
  project file and nothing in the undo history (Play mode's edits are discarded on Stop, as for the user). Every call
  is still logged. D-044 is about changes to the project, and those stay Proposals.
* **`playtest` runs `ayana-player --headless`** (D-055) as a separate process on the saved files, for at most 60
  simulated seconds, and answers with its JSON report and the log's last lines. With unsaved changes in the open
  scene the answer says the playtest didn't see them; the agent doesn't save for the user.
* Its options go to the player through the shell, so every string is limited to characters that are plain inside
  double quotes in sh and cmd (no `" % ! ^ $ \` \\` or control characters); Lua strings use single quotes.
* **`screenshot`** is the editor window as the user sees it, sent as MCP image content (and kept in
  `Library/Screenshots`). **`get_console`** and **`get_hot_reload`** are read tools; `get_console` leaves out the
  "Ayana MCP:" lines about the agents' own calls.
* Replies go out on a writer thread per connection, so the editor never waits on an agent that reads slowly; one
  that falls 64 MiB behind is disconnected.

## D-169 M3-G: gameplay scripting, in Lua, C# and C++ alike (2026-12-14, M3-G planning)

* A milestone for what a whole game needs from scripts: scene loading, saving, time, timers and events, full input,
  camera, tweens, music, and complete 2D physics, tilemaps, pathfinding and sprite animation. Plan:
  `docs/milestones/M3-G-gameplay-scripting-plan.md`.
* **Every part in all three languages.** New functions are `AYANA_FUNCTION`s, so the generator gives each language
  its binding (D-053, D-054); each step ships a parity test: the same logic in Lua, C# and C++, run headless, with
  identical reports. Names follow each language's conventions; behaviour is the same.
* **It runs next, then M3-B1** (the owner agreed, 2026-12-14): Assist, the code editor's AI actions and Flow all
  act through the script API and the manifest, so a fuller API makes them more useful.

## D-170 Callbacks across languages are tokens (2026-12-14, M3-G planning)

* The engine never holds a language's function. Registering a callback (timer, event, tween, scene loaded) returns
  a token; the engine keeps (language, script, token) and calls back through one protocol entry,
  `ayana_invoke(script, token, value)`. Each runtime maps the token to its function: a Lua reference, a C#
  delegate, a C++ `std::function`.
* Callbacks run in the scheduler's order (D-096), at the start of the update, before `on_update`, in the order
  they were raised. They belong to the script that registered them and go with it (destroy, scene unload).
* Values crossing languages are one `Value`: nil, bool, number, string, vector or entity. Structured data crosses as
  JSON text.
* Waiting is each language's own form on top of timers: Lua coroutines (`wait`), C# `async` / `await` on the game
  loop, C++ callbacks (C++20 coroutines later).

## D-171 Scene loading happens between frames; marked objects survive (2026-12-14, M3-G planning)

* `scene.load` swaps after the current frame, along the path `game.restart()` uses in the player and the editor's
  Play mode. `load_additive` / `unload` add and remove a scene's objects (each remembers its scene).
  `load_async` prepares in the background and activates at a frame boundary.
* `keep_on_load` (Unity's DontDestroyOnLoad) carries an object and its children into the next scene; `game.state`
  survives too. Scripts hear `on_scene_loaded`.
* In the editor a load during Play stays in the Play session: Stop restores the edited scene, as today.

## D-172 Save data: a key-value store and save files, per user (2026-12-14, M3-G planning)

* `save.set / get / has / delete / flush` (Values) and `save.write / read` (whole text files, usually JSON).
  Written atomically (a temporary file, then a rename).
* The player saves to the OS's per-user data folder under the project's name. The editor's Play mode uses
  `<project>/Library/SaveData`, so testing never touches a shipped game's saves; Run > Clear Save Data empties it.

## D-173 Input: raw devices, then named actions (2026-12-14, M3-G planning)

* Raw input covers every key, the mouse (pixels and world), wheel, several gamepads (buttons, sticks, triggers,
  rumble) and the cursor.
* Actions are named in Project Settings > Input and bound to keys, buttons and axes; scripts read actions, and
  `input.rebind` changes a binding at runtime and keeps it in save data. `input.axis("horizontal")` stays as a
  built-in action.

## D-174 M3-G's order (2026-12-14, M3-G planning)

Foundations (time, callbacks, timers, events, waiting), then a whole game (scenes, prefabs by path, saving), then
input, then feel (camera, tweens, audio, debug drawing), then systems (2D physics, tilemaps, pathfinding, sprite
animation, settings and localization). 3D gameplay stays in M4, networking and editor scripting later.

## D-175 Game time is in the `game` library; `time()` stays real time (2026-12-14, M3-G step 3)

The plan named them `time.delta`, `time.scale`, ... but Lua's `time` is already a function (`time()`, real seconds
since the game started), and a table can't be both without a metatable trick the Luau type definitions can't
describe. So game time joins the `game` library every language already has: `game.delta()`,
`game.unscaled_delta()`, `game.time()`, `game.frame()`, `game.time_scale()` / `game.set_time_scale(s)`,
`game.pause()` / `resume()` / `paused()` and `game.quit()` (C#: `Game.Delta()`, ...; C++: `game::delta()`, ...).

* `ScriptSystem::runFrame(realDt)` fixes the frame's scale when it starts (0 while paused) and runs the whole frame
  on the scaled `dt`: `on_update`, physics steps (fewer in slow motion, none while paused), `on_late_update`. It
  returns that `dt` for `Scene::update`, so particles and sprite animation follow. A scale or pause asked for during
  a frame applies from the next, so one frame never mixes two scales.
* **Paused is not stopped:** `on_update` still runs with `dt` 0 (unlike the editor's Pause button), so the game's
  own pause menu can read keys and resume. Game UI (tweens, buttons) and sounds don't follow game time: a pause
  menu animates while the game is paused.
* The scale is kept while paused, and `game.restart()` resets all of it (Unity keeps `timeScale` across loads, a
  common "the game is frozen after restart" bug). Whether `scene.load` (step 6) keeps it is decided there.
* `game.quit()` runs after the frame, like a restart, and wins over a restart asked for in the same frame. The
  player exits; in the editor, Play stops; a headless playtest ends with `"exit": "quit"` in its report.

## D-176 Timers and events: what D-170 became (2026-12-14, M3-G step 4)

D-170's token protocol, as built:

* **The engine keeps timers and handlers; each language keeps the function.** Five `Internal` functions (a new
  manifest attribute: in the C ABI only, no generated wrapper, docs or Luau entry) carry them: `timer_start`,
  `timer_cancel`, `events_on`, `events_off`, `events_emit`. Each language builds its own shape on them: Lua in
  ScriptSystem.cpp (`timer.after`, `events.on`, ...), C# in `Ayana.Engine/Callbacks.cs`, C++ in Module.h. The
  parity check requires each language's layer to call every Internal function.
* **Keys:** C# and C++ keep the function under the id the engine returns, which is unique for the whole run, so a
  rebuilt module's new functions can never be mistaken for the old build's. Lua passes its registry reference as a
  token, released by the engine. The engine calls back with `Backend::invokeCallback` (the protocol's
  `ayana_invoke(script, id, kind, number, x, y, z, entity, text, length, last)`), which answers ran, skipped (the
  script is paused after an error) or unknown (its code was reloaded: the engine drops it, with a warning).
* **The owner** is the script whose code is running: Lua by a key in its thread's globals (coroutines share
  them), C# by the runtime's current owner (also after an `await`), C++ by ModuleMain's current script. Outside a
  script, C# and C++ refuse; Lua's Console owns its own (until Stop). A script's timers and handlers go when it is
  destroyed or removed; a disabled script keeps them (like Unity's `Invoke`).
* **Events are delivered at once**, not at the next update as D-170 planned: `emit` calls every handler of the
  name, in the order they were added, before it returns how many ran. That is what a script expects ("coin
  collected" updates the score in the same frame), works across languages on the one game thread, and needs no
  queue of values. Handlers added during an emit wait for the next one; one removed during it isn't called. 32
  emits inside one another is an error (a handler emitting the event it handles).
* **Timers run on game time** at the start of the update, before `on_update`, earliest first and then in start
  order. A repeating timer fires at most once a frame; one that fell behind skips ahead rather than firing in a
  burst. A one-shot timer is forgotten before its call, so cancelling it from inside does nothing.
* **C# names its class `Timers`**: game projects use ImplicitUsings, which import `System.Threading.Timer`, and a
  class `Timer` would make every unqualified use ambiguous. Handles are `TimerHandle` and `EventSubscription`
  (`System.EventHandler` is taken too).
* A hot reload keeps no timers or handlers for C# and C++ (D-170 hoped to rebind C# delegates; their targets are
  the old code's objects, so they're dropped with a warning instead). Lua's survive a file reload: they hold the
  old functions, which still run.

## D-177 Waiting is built on the timers (2026-12-14, M3-G step 5)

* **Lua `run(fn, ...)`** makes a coroutine (a thread of the script's, so it shares its globals and owner) and
  resumes it at once. `wait(s)` and `wait_frames(n)` start a one-shot engine timer whose Lua token is the
  coroutine itself instead of a function, then yield; when the timer fires, the engine resumes the coroutine. So
  waiting needs no scheduler of its own: it has the timers' order (start of the update, before `on_update`),
  game time, pause, and lifetime (gone with its script; dropped while the script is paused after an error).
  `wait_until(fn)` is a Luau loop over `wait_frames(1)` that checks first. Only `run()`'s coroutines may wait (a
  weak table marks them), so a wait in `on_update`, the Console or a script's own coroutine is a clear error
  rather than a yield to the wrong place. Resuming keeps the 1 s call budget and the memory limit.
* **C#**: `Wait.Seconds / Frames / Until` return an awaitable whose awaiter schedules the continuation on the same
  engine timers (`Timers.Frames` is new), so `await` continues inside the timer's callback: same frame, same
  order as Lua, and the script owns it. No Task is involved: `Task.Delay` stays real time.
* **C++** gets `timer::frames(n, fn)` and `timer::until(condition, fn)`; waiting with C++20 coroutines is left for
  later (the plan said so).
* One new Internal function, `timer_frames`: a timer counted in updates rather than game time (frames still count
  while paused).

## D-178 Scenes load after the frame, in the same script system (2026-12-14, M3-G step 6)

* **`scene.load(path)` reads the file when the script asks** (through a loader the host gives
  `ScriptSystem::setSceneLoader`), so a missing or broken scene is an error at the call, in every language. The
  switch itself happens in `processRequests`, after the frame, like `game.restart()` (D-175): quit wins over
  restart, restart over scene requests (a restart goes back to the game's first scene). The last `scene.load` of
  a frame wins and drops requests queued before it.
* **The same ScriptSystem goes on.** Not-kept root objects go through the ordinary destroy path, so `on_destroy`
  runs and their timers, handlers and waiting code drop with them; the new scene's objects are copied in with
  `Scene::instantiate` (new Guids, script entry ids kept) and get physics bodies and audio sources like a spawn;
  `syncScripts` creates, enables and starts their scripts in Hierarchy order; then `on_scene_loaded(path)` runs on
  every started script that is on. Lua globals, `game.state`, game time, the time scale and pause, the frame
  count and Console timers carry on, which a fresh ScriptSystem would lose.
* **`keep_on_load` belongs to the root object**: setting it on a child marks its root, and the whole hierarchy
  stays. Unity only accepts roots; marking the root for the script is kinder than an error.
* **Additive scenes** are remembered by their root objects (root -> path, in the script system, not in the scene
  file). A copy spawned from such a root joins that scene. `scene.unload` of the main scene is an error;
  `scene.load` removes every added scene. `scene.is_loaded` counts a scene asked for this frame, so
  `load_additive` followed by `is_loaded` agrees with itself.
* **`on_scene_loaded`** is a new optional C protocol export, `ayana_scene_loaded(script, path, length)`; C#
  `Behaviour.OnSceneLoaded(string)`, C++ `Behaviour::onSceneLoaded(std::string_view)`. Modules built before it
  simply don't get the call.
* **Hosts** give the loader and a scene-changed handler: headless and the player recompute the game camera's view
  (the player also its 2D/3D choice); the editor loads into the Play copy, so Stop restores the edited scene as
  before.
* **`load_async` is deferred.** Scene files are text read in milliseconds for 2D games, and the asset database
  and prefab library aren't safe to use from another thread. It comes back with a loading-screen example when a
  game needs it.

## D-179 Prefabs by path, delayed destroy and pools (2026-12-14, M3-G step 7)

* **`scene.instantiate` reads prefabs through the scene loader** of D-178: a `.prefab` is a scene file with one
  root (D-037), so the hosts needed nothing new. Each prefab is read once per run and kept in the script system;
  copies come from that, so a gun firing every frame doesn't read a file each time. Prefab edits made during Play
  show at the next Play. Only `.prefab` paths are accepted: a whole scene goes through `scene.load_additive`, which
  tracks it.
* **Instantiate and spawn share one path** (place, physics bodies, sounds, then scripts made, enabled and started at
  once) and the same nesting limits. The copy's own name no longer counts against it, so a prefab's first copy is
  "Bullet", not "Bullet (1)"; a spawn's copy is still "X (1)" because its template is there.
* **`destroy(delay)`** keeps (game time, object) pairs checked with the timers at the start of the update, so a
  destroy after 2 s and a 2 s timer agree; they belong to nobody (a destroyed script's delayed destroys still
  happen, as in Unity). A negative or non-finite delay is an error.
* **`set_parent` keeps the world pose** (what dragging in the Hierarchy does) and refuses cycles with an error.
* **`entity.exists`** is new: pools and anything that keeps an object across frames need a way to ask. In Lua it is
  answered before the destroyed-entity check, so it's the one member a destroyed object still has.
* **The pool helper is written in each language** (a Luau prelude, `Pool.cs`, `Module.h`) on top of the API: get
  reuses a released object that still exists, else instantiates or spawns; release switches it off. Reactivation
  follows the usual rule (on_enable at the next sync), so reset code goes in `on_enable`.

## D-180 Save data: one store per run, written by the script system; JSON of its own (2026-12-14, M3-G step 8)

* **The store** (`SaveData`) is owned by the ScriptSystem, read when the host gives the folder
  (`setSaveFolder`) and written by `save.flush()` and at `shutdown()`, so quitting, Stop and `game.restart()` all
  keep what was set (a restart reads it back). `<folder>/values.json` holds the values, `<folder>/files/<name>` the
  save files; each write is a temporary file renamed over the old one. A `values.json` that can't be read is left
  as it is and never written over (an error says so), rather than losing a player's progress to a bad edit.
* **Values are the events' Value** (D-170) minus entities: booleans, numbers, strings and vectors, which every
  language already converts. `save.set` / `save.get` are written per language on Internal `save_*` functions; the
  rest is generated. Tables aren't values: Lua saves `json.encode(t)` or a file.
* **`remove`, not `delete`** (D-172 said delete): `delete` is a C++ keyword, and the three languages keep one name.
* **Where:** the player uses the per-user folder named after the project (unsafe characters become `_`); the editor's
  Play mode and headless playtests use `<project>/Library/SaveData`, so parity runs and tests start empty and never
  touch a shipped game's saves. `--save-dir` overrides both for the player. Run > Clear Save Data deletes that
  folder (only when not playing: the running game would write it again at Stop). Without a folder (the Console)
  values live in memory and files are an error.
* **JSON is the scripting module's own** small reader and writer (`src/Json.h`, used by the store and Lua's `json`):
  nlohmann/json stays editor-only (D-166), so the player links no JSON library. Lua's `json.encode` sorts object
  keys (the same text every run, so save files diff cleanly), writes an empty table as `[]`, refuses cycles,
  mixed tables and non-finite numbers; `json.decode` reports line and column, reads `null` as nil and nests up to
  200 deep. C# uses System.Text.Json and C++ any library, as the plan said.

## D-181 Raw input: pads by number, any pad by default, the cursor as a request (2026-12-14, M3-G step 9)

* **Pads are numbered 1 to 4** in the order they connect, and keep their number until they disconnect (a new pad
  takes the first free number). Scripts never see SDL's instance ids. Every pad function takes an optional pad;
  **nil means any pad** (a button down on any, the axis farthest from 0, the stick pushed farthest), so a
  one-player game never names one. A number outside 1 to 4 is an error; a number with no pad reads as nothing.
* **Sticks come two ways:** `pad_axis` is raw (y down, as SDL reports it); `pad_stick` is a vector with **y up**
  (world-up, like `input.axis`) and a radial dead zone of 0.2 rescaled to 0..1, so most games need no dead-zone
  code. The dead zone is fixed at 0.2, for actions too (D-182).
* **Mouse positions are screen pixels** from the top left (the Game view's in the editor), matching game UI
  (D-107), and `mouse_world` goes through the main 2D camera exactly as the renderer does (without one, the
  view size around the origin). `mouse_delta` is pixels too.
* **The cursor is a request, not a call:** scripts set `cursor_visible` / `cursor_locked` and the host applies
  them after the frame. The player hides the cursor and locks it with relative mouse mode; the editor hides it
  only over the Game view and **never locks it** (logged once per Play), so the editor is never captured by a
  game. *Changed:* the Game view locks it while it has focus, and Escape frees it (D-272). Each run starts visible and unlocked.
* **Rumble** goes through the host (`setRumbleHandler`) to `Platform::rumbleGamepad`; it returns false when no
  pad can, never an error.
* **Optional `int` parameters** are now supported by the bindings generator (`int? pad` in C#,
  `std::optional<int32_t>` in C++, nil in Lua).
* **Headless injection** grows with it: `--hold` takes `mouse_left`, `pad_a`, `pad2_b` and `pad_left_x=V`;
  `--mouse X,Y@T` and `--wheel [DX,]DY@T` are new. Pads named in holds connect at the start, in number order.

## D-182 Input actions: kinds, text bindings, rebinds in save data (2026-12-14, M3-G step 10)

* **Three kinds:** button, axis and vector. Reading one function per value type (`action_down` / `pressed` /
  `released` for any kind, `action_axis` for a float, `action_vector` for a vector) keeps C# and C++ typed; the
  plan's single `action_axis` that returned a vector for 2D would have needed two return types.
* **A binding is text** (`"space"`, `"pad_a"`, `"a/d"`, `"-pad_left_y"`, `"pad_left_stick"`, `"a/d/s/w"`): what
  project.ayana stores, what the editor edits, what `input.binding` returns and `input.rebind` takes. One grammar
  everywhere, checked by kind in one place (`platform/InputActions`). The input names moved there from the
  scripting API (`platform/InputNames`), so the editor and the headless player share them.
* **Several bindings read as the one pushed farthest**, not their sum, so a stick and a key held together don't add
  up. Four-key vectors are clamped to length 1 (diagonals aren't faster). Pad axes and sticks use D-181's dead zone.
  Gamepad controls read any pad; actions per player (pad 1, pad 2) are left for later.
* **Edges are kept per action:** ScriptSystem remembers what was down at the end of each frame
  (`InputActions::endFrame`), so `action_pressed` works for analog bindings too, and a rebind doesn't fire one.
* **Built-ins:** `horizontal`, `vertical` and `move` exist unless the project names them, and `input.axis` reads
  actions. That changes `input.axis` slightly: the stick now uses the rescaled dead zone and the farthest binding
  wins instead of the sum (the same for keys).
* **Rebinds live in save data** under reserved keys `@input.<action>` (only when they differ from the project's),
  so they last between runs, Run > Clear Save Data forgets them, and the editor's Play mode never touches a shipped
  game's. Scripts can't read or write `@` keys. ScriptSystem::setInputActions reads them back, so hosts call it
  after setSaveFolder.
* **Project Settings > Input** edits the project's actions as rows (name, kind, bindings separated by commas),
  checked as they're typed; changes go through the project file's undo step like the other settings (D-052) and
  apply on the next Play.
* **The bindings generator** gained optional string parameters in C# (`string? action = null`).

## D-183 Camera effects live on the scene; the fade lives with the scripts (2026-12-14, M3-G step 11)

* **Zoom, shake and the chosen camera are runtime fields on the Scene** (`Scene::CameraEffects`), applied inside
  `mainCamera2D` / `applyMainCamera`. Everything that asks the scene for its camera (the player, the editor's Game
  view, `mouse_world`, world-space UI) agrees without being told. They aren't saved, and the editor's Play copy
  takes them, so Stop drops them.
* **ScriptSystem writes zoom and the shake into the scene once a frame**, after `on_late_update`. `scene.load`
  replaces objects but keeps the Scene, so zoom and shake carry over; `set_main` is reset by a load because the
  object it named is gone.
* **The shake is deterministic** (sums of sines of game time, eased out by the square of what's left): headless
  playtests repeat, and pausing stops it. A new shake replaces the old one rather than adding up.
* **The fade is the script system's, not the scene's**, so it survives a load: fade out, load, fade in, with no
  flash. It runs on real (unscaled) time so a pause menu can fade. The host draws it last over the game and its UI
  (`ScriptSystem::drawScreenFade`, a quad in the texture cache's white texture). The color is given in sRGB (0 to 1)
  and drawn in linear like UI colors.
* **The fade's color is a `vec3`**, not a color type: no API function takes colors yet, and vectors already reach
  all three languages. `alpha` is its own parameter.
* 2D conversions only: `screen_to_world` / `world_to_screen` use the 2D camera (without one, the view size around
  the origin). 3D picking comes with M4.

## D-184 Tweens: one engine list, fields by path, the timers' callbacks (2026-12-14, M3-G step 12)

* **The engine runs every tween** (ScriptSystem's list, after the timers and before `on_update`), whatever language
  started it, so three languages move a field identically and a tween can't drift with a language's clock.
* **A field is a path** (`"position"`, `"scale.y"`, `"SpriteRenderer.color.a"`): the object's own position, rotation
  and scale through the same functions scripts use (so physics bodies follow), anything else through reflection
  (number and vector fields, or one part of a vector). One rule for every component, including future ones. A vec4
  given a vector keeps its w, so tweening a color doesn't touch its alpha.
* **`to` is each language's own** on an Internal `tween_start` (Lua's options table, C#'s named arguments, C++'s
  designated initializers), because a value that is a number or a vector and an optional callback don't fit one
  generated signature. `stop`, `finish`, `running` and `stop_all` are generated.
* **"When done" uses the timers' callback ids** (D-170): the same id space, the same C# and C++ maps, Lua's registry
  reference. The token tells the engine whether there's anything to call, so a tween without `on_done` never asks a
  language for a function it doesn't have.
* **`from` is read when the delay ends**, so chained tweens (`delay` = the previous one's length) start where the
  last one stopped. Two tweens on one field both write it; the later-started one wins each frame.
* **Lifetimes:** a tween ends quietly with its object (no `on_done`: the object it would act on is gone) and stops
  with the script that started it (like its timers). `finish` on a looping tween ends its current play.
* **Eases are the UI tweens' seven** (`scene::uiEase`), so a game has one set of names. `"linear"` is the default:
  explicit is easier to read in code than a curve picked for UI.

## D-185 Audio: groups in the engine, music with the scripts (2026-12-14, M3-G step 13)

* **Volume groups are the audio engine's** (`audio::Group`: Effects, Music, Voice): every voice is in one, and a
  group's volume scales its voices as they play. An Audio Source picks its group (`SoundGroup`, Effects by default);
  `audio.play` stays in Effects and `audio.play_in` names one.
* **"master" for scripts scales the three groups**, not the engine's master volume: the player and editor already
  use that one to mute scripted runs and `--mute`, and a game's slider mustn't undo it. ScriptSystem sets each group
  to its volume times the scripts' master; at shutdown (Stop, game.restart) every group goes back to full, so the
  editor's own sounds never play at a game's settings.
* **The music lives in the script system** (`Context::music`), not in a scene object, so it carries on across
  `scene.load` without `keep_on_load`, and playing the same track again does nothing, which is what a level's
  "play my music" needs. Another track crossfades: the old one fades out (and is stopped when silent) while the new
  one fades in, on real time.
* **What scripts set is kept in the Context too**, so it reads back the same with no audio device: headless
  playtests (and the parity test) see the volumes and the current track; a unit test with the engine's no-device
  mixer checks the sound itself.
* **Audio Source volume and pitch follow the component** while it plays (once a frame), so a script that turns
  `volume` down hears it. A `group` change applies the next time it plays.

## D-186 Debug drawing: world shapes, each view draws its own, off in release players (2026-12-14, M3-G step 14)

* **`draw`, not `debug`:** Luau has a standard `debug` library, and a global table can't be both.
* **Shapes are kept in world space** (`scene::DebugDraw`, owned by ScriptSystem) and every view draws them through
  its own camera: the player, the editor's Game view and its Scene view in 2D. Lines become rotated sprites from
  the white texture, sized so they're two screen points wide at that view's zoom, drawn above the scene's sprites and
  unlit; text is laid out in the default font at the projected point, as UI quads. No new renderer primitive was
  needed, and 3D views can follow in M4.
* **Lifetimes use real time**, cleared at the start of each frame: `seconds` 0 means "this frame" (Unity's
  `Debug.DrawLine` default), and a shape kept for seconds stays while the game is paused, when it's most useful.
* **Release players leave it out at run time, not compile time:** a release build starts with drawing off (calls
  return at once, `draw.enabled()` is false), `--debug-draw` turns it on, the editor and headless playtests always
  draw. Scripts never need `if` around their debug code, and one binary can still be checked.
* **A cap** (20,000 lines and texts) keeps a loop that draws without end from taking the memory; the oldest go.

## D-187 2D physics, complete: one Joint 2D, contacts by index, materials in Project Settings (2026-12-14, M3-G step 15)

* **One Joint 2D component with a Kind** (Hinge, Distance, Spring, Rope) rather than four components: one place in
  the Inspector, one set of script fields, and changing a door from a hinge to a spring is one field. Rope is
  Box2D's recipe (a spring of no stiffness held under its length by a limit); Spring and Distance are distance
  joints with and without the spring.
* **Joints follow their component like bodies do (D-131):** made once the bodies exist (a joint to an object that's
  off waits, with one warning), made again when a field changes or a body is rebuilt, removed when the component or
  object goes. Anchors are in each object's own space (its scale applies); to the world, the Connected Anchor is an
  offset from where the anchor starts. A broken joint switches its component off, which the Inspector shows and
  scripts can read; Break Force is read as it is now, so changing it breaks nothing by itself.
* **Contacts by index** (`contact_count`, `contact(i)`, `contact_with(other)`) and not a list: the C ABI carries
  lists of objects only, and these return a reflected struct (`Contact2D`) the generator already handles. They're
  read from Box2D's live contacts, sorted by the other object so scripts see a fixed order; the normal points the
  way this object is pushed. Collision callbacks keep their signatures in all three languages:
  `self:contact_with(other)` inside `on_collision_enter` gives the point.
* **Physics materials are named sets in Project Settings**, like collision layers and input actions, not a new
  asset type: three numbers don't need a file, an Inspector and a create menu each. A Collider 2D picks one by
  name (a combo of the project's, with Edit Materials...); an unknown name falls back to the collider's own values
  and the Inspector says so.
* **Forces act over the next step**, so they belong in `on_fixed_update`; impulses are immediate. Angular values
  are in degrees for scripts (like rotation), radians inside.
* Shape casts skip shapes they start inside, as raycasts do (D-129).

## D-188 Tilemaps from scripts: methods on the map, layers by name, colliders rebuilt once a frame (2026-12-14, M3-G step 16)

* **Methods on the tilemap's object** (`map:set_tile(...)`), not a `tilemap` library taking the object: it reads
  as what it does, and every language gets it from the generator as an object method.
* **Layers by name, the first by default:** names are what the Tile Palette and Inspector show; indices would
  change when layers are reordered. An unknown name is an error.
* **A tile is the tileset index** (row by row from the top left, -1 for none), as the scene file stores it; one
  outside the tileset is an error, so a typo doesn't paint invisible tiles.
* **Collision follows once a frame:** a change to a collision layer marks the map, and ScriptSystem rebuilds its
  bodies after `on_update`, before physics steps. A script that erases a hundred tiles costs one rebuild. Changes
  made in `on_fixed_update` or `on_late_update` follow at the next frame.
* **Guards:** a rectangle fill of more than a million cells is an error; flood fill stays within the layer's tiles
  plus one cell (empty space has no edge).
* Coordinates go through the map's world matrix, so a moved, turned or scaled map converts correctly.

## D-189 Pathfinding: A* on a tilemap's solid tiles, and objects that walk themselves (2026-12-14, M3-G step 17)

* **The grid is a Tilemap's collision layers:** a cell with a tile on any of them is solid. Levels already have
  them; a top-down game can add an invisible one. Coordinates go through the map's transform (D-188).
* **A* with an octile heuristic** (optimal with diagonals), ties broken by insertion order so every run finds the
  same path. Diagonal moves need both sides of the corner open: nothing squeezes between two touching solid cells.
  The search stays in a box (the solid tiles plus 8 cells, and both ends) with a node budget, so a goal walled off in
  open space returns "no way" instead of searching forever.
* **`path.find` is each language's own** (a Lua table, `Vector3[]?`, `std::vector<Vec3>`) on Internal `path_find` /
  `path_point`, because the C ABI carries lists of objects only. C#'s class is `Pathfinding`: game code imports
  System.IO, whose `Path` would clash.
* **The path-following helper is the engine's** (`walk_to`, `walking`, `stop_walking`), so it moves identically in
  every language: after the tweens, before `on_update`, on game time. A Rigidbody 2D walks by velocity, so walls
  and other bodies still stop it; anything else moves by position and lands exactly on each point. The last point
  is the target itself, not its cell's middle.

## D-190 Sprite animation: clip and animator assets as text, one Animator 2D, an Animator panel (2026-12-14, M3-G step 18)

* **Two small text assets**, `.anim` (a clip: a sheet's grid, frames as cells like `0-3 6`, fps, loop, events on
  frames) and `.animator` (parameters, states with a clip and a speed, a start, transitions with conditions). Text
  diffs and merges like scenes and the project file; the Animator panel writes them, and hand-editing is fine.
  A state's clip path is the rest of its line, so paths with spaces work.
* **Conditions are short text** (`speed > 0.1, grounded, !grounded, jump, end`): every one must hold. A trigger is a
  bool that the transition reading it clears; `end` waits for the clip to play through (at the state's speed).
  `Any` transitions are checked before the current state's, in file order, and only one is taken a frame.
* **The Animator 2D drives the Sprite Renderer** (its sheet, grid and frame, with the renderer's own clock off): the
  renderer stays the one thing that draws sprites. Animators move on after `on_late_update`, on game time, so they
  pause with the game; events reached since the last frame are delivered in order, through loops.
* **Events go to the object's own scripts** as a lifecycle callback (`on_animation_event`; C# `OnAnimationEvent`,
  C++ `onAnimationEvent`) through a new optional export (`ayana_animation_event`), as `on_scene_loaded` did (D-178):
  modules built before it still load. A cross-object event can use `events.emit` from the callback.
* **The Animator panel** (next to the Console, closed by default) edits what's selected: an animator or clip in
  Assets, else the selected object's Animator 2D. Each change writes the file as one named undo step through the
  editor's command history (`assetOps.writeText`); during Play the panel marks the state the selected object is in,
  and saved files are re-read by the running game. Rows, combos and dashed Add buttons follow STYLE.md; problems
  (unknown states, parameters, a missing start) show in the error color.
* The runtime state (state, time, parameter values) lives on the component, not saved, so the editor's Play copy
  and Stop handle it like any other Play change.

## D-191 Game settings as requests the host applies; strings as .strings files per language (2026-12-14, M3-G step 19)

* **Display settings are requests** (`display.set_fullscreen`, `set_resolution`, `set_vsync`,
  `set_frame_rate_cap`), like the cursor (D-181): scripts change a shared `DisplaySettings` and count a version;
  the player applies a new version after the frame (SDL fullscreen, borderless at the desktop's resolution; window
  size in points; the swapchain's vsync; a sleep for the cap) and reports what it shows the rest of the time. The
  editor notes them once and keeps its window; headless playtests record them. Nothing is saved automatically: a
  settings menu saves what it wants (D-180).
* **Vsync** is a swapchain switch: Vulkan remakes its swapchain with FIFO, or immediate / mailbox (whichever the
  surface offers) when off; Metal sets the layer's display sync.
* **Fullscreen is borderless desktop**, not an exclusive mode change: it switches instantly, never changes the
  monitor's mode, and is what most 2D games want. Exclusive modes can come with a display-mode list later.
* **Strings are one file per language** (`Localization/<code>.strings`, `key = string`, `\n` escapes), a new
  `Strings` asset type: translators get a plain file each, and diffs stay readable. The project's default
  language (`language` in project.ayana, Project Settings > General) is the fallback; a key missing there too shows
  as itself, so a gap is visible, never blank.
* **One process-wide table** (`scene::strings()`), loaded by each host from the project and read by scripts and UI
  drawing alike, so a UI Text's Key follows `text.set_language` with no extra work and the editor previews the
  default language. The script system puts back the language it started with when it stops, so Stop and
  game.restart begin as the game does.
* `text` is now a C++ namespace in game modules (`text::get`); the SDK's own helper of that name was renamed.


## D-192 The sample game is one project with a script folder per language (2026-12-15, M3-G sample game)

* **Meadow Dash** (samples/MeadowDash, docs/milestones/M3-G-sample-game-plan.md) is the M3-G "Done when" game. It
  has the parity cases' layout: `project/` (assets, scenes, settings) and `lua/`, `csharp/`, `cpp/` with the same
  scripts once per language. One set of scenes can't drift between three copies, and the parity harness
  (`run_parity.py`) plays it as it is: CTest runs every `samples/*/case.json` as `sample_<name>`.
* **Scenes come from a generator** (`tools/samples/gen_meadow_dash.py`): levels are text maps, one character a
  cell, and the scene files are written from them, with stable ids. The art, sounds and font are the Sandbox's,
  copied with their .meta files. The generated files are committed, so the editor and the tests don't need Python
  to read them.
* **UI methods are named per language.** On Click stores one method name, written as in the script (D-108).
  Rather than make every language use one spelling, a scene holds `{{method new_game}}`, which becomes `new_game`
  (Lua), `NewGame` (C#) or `newGame` (C++) when a project is made for a language.
* **The playtest is injected input**, not an autopilot: held keys, mouse clicks and a mouse position, timed to the
  levels. Its report lines start with `game: ` (`case.json` "prefix"), since they are the game's own prints.
  `case.json` "languages" lists the languages written so far, while the game is built a language at a time.
* **Opening it:** `tools/samples/export_sample.py SAMPLE LANGUAGE DIR` writes a project for one language with the
  harness's own `make_project`, so what you open is what the tests play. The editor check `--debug-sample` plays
  the Lua export from its menu.
* **Checks send keys at the start of a frame.** A check runs after the frame's update, and the next `beginFrame`
  cleared a key's one-frame edge before the game read it. Held keys still worked (scripts' actions compare down
  states), but game UI reads the edge, so Enter never pressed a button. The checks' key events now wait in a queue
  that the editor handles right after `beginFrame`.

## D-193 Scripts read game.state live: `game` is a mutable global for the Luau compiler (2026-12-15)

* **The bug:** Luau resolves chains of globals (`game.state.lives`) once, when a chunk is loaded into a sandboxed
  ("safe") environment, and keeps the result as a constant. A script started after a value was set in
  `game.state` read that value forever, so the sample game's second level never lost a life. Scripts loaded
  before the field existed saw nil at load, which isn't cached, so the first scene worked.
* **The fix:** scripts are compiled with `mutableGlobals = {"game"}`, which turns that optimisation off for
  `game.*` only. Library calls such as `game.frame()` are looked up each time, a negligible cost; `math.*` and the
  other frozen libraries keep their fast paths. The test "game.state is read live by scripts loaded after it was
  set" covers it.

## D-194 Copies point their entity references at the copied objects (2026-12-15, M3-G sample game)

* **The bug:** `Scene::copyTree` copied components as they were, so entity fields (a button's On Click target, a
  canvas's First Selected, a slider's Fill and Handle, a toggle's Checkmark, a joint's Connected To, UI
  Navigation) still held the ids of the objects they were copied from. A scene added with `scene.load_additive`
  or switched to with `scene.load`, a prefab copy and a duplicate all had UI that called the wrong object or none.
  The sample game's settings menu, added over the main menu, sent its clicks to the main menu.
* **The fix:** after copying, every reflected entity field (in components, in structs inside them, and in
  vectors) that names one of the copied objects is pointed at its copy. `Scene::instantiate` does this once for all
  the roots it copies, so references between a scene's top-level objects (a button calling the "Main Menu"
  object) follow too.
* **A reference outside the copied objects is left as it is:** a duplicated button still calls the same menu,
  and a pasted one the object it called when it was copied. The Hierarchy is skipped: copying sets it.

## D-195 Assist runs on B0's core: IAIProvider, AssistSession, the same tools and Proposals (2026-12-15, M3-B1 planning)

Plan: [milestones/M3-B1-assist-plan.md](milestones/M3-B1-assist-plan.md).

* **`IAIProvider`** (D-046) sends one request and streams the reply as events (text, tool call, done, error). It knows
  nothing about the editor. **`AssistSession`** runs the loop: tool calls go to B0's tools, `propose` becomes a card
  and waits for Accept or Reject, and the outcome goes back to the model. At most 20 rounds per request; **Stop**
  cancels.
* The network runs on a background thread; tools and Proposals run on the main thread, through a queue polled once
  a frame (as McpServer does).
* The mock provider returns scripted **tool calls**, so the "done when" exercises a real card, Accept and undo step
  without a network.

**Would change if:** a provider needs a shape the event stream can't carry.

## D-196 Two cloud providers, OpenAI (the default) and Anthropic, over plain HTTPS (2026-12-15, M3-B1 planning, from the project owner)

Settles D-046's first open question: the owner chose both, with OpenAI as the default.

* Neither vendor has an official C++ SDK, so each provider builds its requests and parses its streamed replies with
  nlohmann/json (D-166). Both stream every reply, turn B0's tools into the vendor's tool format, and check each tool
  call's input against its schema before it runs.
* **OpenAI:** the Responses API (`POST /v1/responses`) with function tools in strict mode; B0's schemas are converted
  (every property required, optional ones nullable, `additionalProperties: false`). **`gpt-6.2-sol` by default**
  (step 6, from OpenAI's model list in December 2026: "our go-to model for everyday work, from coding to powering
  agents at scale"), with `gpt-6.3-astra`, OpenAI's flagship at about four times the price, in Preferences.
  Reasoning effort `medium` by default, `high` as the other choice. Requests are stateless (`store: false`), and each
  round's output items (encrypted reasoning included) go back as they came. `propose` goes without strict mode: its
  `fields` take any component's values, which strict schemas can't express, and `parseProposal` checks it as before.
  The nulls strict mode adds for optional properties are taken out before a tool runs.
* **Anthropic:** the Messages API, `anthropic-version: 2026-10-21`. **`claude-opus-5-5` by default**, `claude-sonnet-5-5` and `claude-haiku-5-5` in Preferences. Adaptive thinking;
  effort set explicitly (`medium` by default, `high` as the other choice).
* Always streamed; B0's tools sent in their fixed order with `strict: true`; tool choice `auto` (Opus 5.5 rejects
  forced tool choice); a cache breakpoint after the tools and system prompt; server-side refusal fallbacks
  (`fallbacks: "default"`), with `stop_reason` checked before the reply is used. Step 7's details, and where it
  differs from this plan (`propose` without strict, no fallbacks on Haiku), are in D-202.

**Would change if:** the owner wants a third vendor, or a local model as the default.

## D-197 HTTPS through the OS, and libcurl on Linux; keys in the OS keychain (2026-12-15, M3-B1 planning)

Settles D-046's second and third open questions. The owner approved both, with the licenses named here.

* **HTTP:** `NSURLSession` on macOS, WinHTTP on Windows, the **system libcurl** on Linux (curl license, MIT-style),
  linked by the editor only and not added to `cmake/Dependencies.cmake`, like ALSA and X11.
* **Keys:** Keychain Services on macOS, the Credential Manager on Windows, and on Linux the Secret Service over D-Bus
  with **libdbus loaded at runtime** (as SDL does; AFL-2.1 or GPL-2.0, used under AFL), not libsecret (LGPL). With no
  Secret Service, the key comes from `OPENAI_API_KEY` or `ANTHROPIC_API_KEY`, which the editor reads and never stores.
* One key per provider.
* A key is never written to a project or settings file, and the key field never shows a stored key.

**Would change if:** a Linux distribution ships neither libcurl nor a Secret Service; then the environment only.

## D-198 Assist's consent sits with the agents', per project and per machine (2026-12-15, M3-B1 planning)

* "Let Assist send this project's data to the AI provider" (naming OpenAI or Anthropic) is a checkbox in Project Settings > AI, kept in
  `Library/ai.ayana` next to the agents' setting (D-167). Off by default. Without it the cloud provider can't run in
  that project; unchecking it ends a running conversation, and changing the provider asks again.
* The mock provider needs no consent: it sends nothing.
* The panel always says what's in use and where data goes ("<model> · sends project data to OpenAI").

**Would change if:** the owner wants consent per user instead of per project.

## D-199 Assist's run tools act without a card; the mock keeps its examples (2026-12-15, M3-B1 planning, the owner's answers)

* `play`, `stop`, `playtest` and `screenshot` act at once for Assist, as for agents (D-168): they change no project
  file and nothing in the undo history. Every call shows as a line in the conversation.
* The mock provider keeps D-091's other example answers as scripted replies, captioned as examples, so an empty panel
  still shows what Assist can do.

**Would change if:** the owner wants every Assist action behind a card.

## D-200 How an Assist conversation stays valid when a request ends early (2026-12-15, M3-B1 step 2)

* **Every tool call gets a result.** Both APIs reject a conversation with a call and no result, so Stop gives each
  unanswered call an error result ("The user stopped the request..."); a card waiting at that moment says the
  proposal is still shown.
* **A card decided after Stop** isn't sent at once: nothing is running. The outcome goes with the next request, as
  an "[Editor note]" text block before the user's words.
* **A reply stopped or failed before any text** gets a "[No reply: ...]" marker, so the turns keep alternating. A
  partial reply keeps its text and drops its tool calls.
* **A cut-off (max tokens) or refused reply** runs none of its tool calls: their input may be incomplete. The
  panel says it was cut off or declined.
* **Reject takes an optional note**, sent to the model with the result ("rejected: <your note>" in the plan).
* The mock provider lives in `editor/assist/` with its own copy of the example prompts; `app/AssistMock` goes when
  the panel moves onto the session (step 3).

**Would change if:** a provider needs a different shape (each provider maps these turns onto its own format).

## D-201 Assist's keys and consent land before their screens (2026-12-15, M3-B1 step 5)

* Step 5 adds the key store (`assist/Keys`: Keychain Services, the Credential Manager, the Secret Service over D-Bus
  with libdbus loaded at run time, and the environment variable as the fallback) and the consent setting
  (`assist-consent = <provider>` in `Library/ai.ayana`), each with tests.
* Their screens (Preferences > AI with the key field, the consent checkbox in Project Settings > AI) come with the
  first cloud provider in step 6. Before then they'd offer a key and a provider that nothing uses, and D-091 shows
  only what works.
* Linux: the Secret Service is used with the "plain" session algorithm, as libsecret does by default: the secret
  travels only over the local session bus. Items carry the attributes `application = ayana-editor`, `service` and
  `provider`, in the default collection; a locked keyring shows the service's own unlock prompt.
* macOS: a new build of the editor is a different program to the Keychain, so the first read after an update may
  ask for permission ("Always Allow" ends it).

**Would change if:** the owner wants the screens visible before a cloud provider works.

## D-202 How the Anthropic provider uses the Messages API (2026-12-15, M3-B1 step 7)

Fills in D-196's Anthropic line from Anthropic's docs for API version `2026-10-21`.

* **Models:** `claude-opus-5-5` (the default), `claude-sonnet-5-5` and `claude-haiku-5-5`, a table in
  `assist/Anthropic.cpp`. Effort is always sent (`medium` or `high`); thinking is adaptive and never disabled (Opus
  5.5 rejects that). No sampling parameters (a 400 on `2026-10-21`).
* **Strict tools where they fit.** Strict tool use takes a subset of JSON Schema and has per-request limits (20
  strict tools, 24 optional parameters, 16 unions). Every tool but `propose` is strict: its `fields` take any
  component's values, which no strict schema can say. Number and length bounds (`minimum`, `maxItems`, ...) aren't
  in the subset, so the strict copy says them in the property's description ("at least 1, at most 500") and the tool
  checks them when it runs, as it always has. Optional properties stay optional. If tools are added past a limit,
  the request sends the rest without strict, and a test fails first.
* **Caching:** a breakpoint on the system prompt (the tools come before it, so both are cached), and the top-level
  `cache_control`, which marks the end of the conversation, so each round reads the rounds before it.
* **Claude's reply goes back as it came** (`Turn::raw`): thinking blocks with their signatures, text, tool calls.
  The models check that a thinking block comes back with the same conversation before it, and the session's history
  only ever grows (D-200), so the request body is the same bytes each round (a test checks this). The history-check
  beta (`thinking-binding-controls`) isn't used. A stopped round's results and the next request are sent as one user
  message.
* **Progress updates:** Opus 5.5 and Sonnet 5.5 write the notes between tool calls as thinking blocks, which are
  empty by default. The provider asks for them (`thinking.display: "updates"`, beta
  `thinking-display-updates-2026-08-18`), and they show in the panel's reply as their own paragraph, so a long turn
  doesn't go quiet. Haiku 5.5 isn't documented as writing them, so it isn't asked.
* **Refusals:** Opus 5.5 and Sonnet 5.5 send `fallbacks: "default"` (beta `server-side-fallback-2026-07-01`), so a
  declined request is retried on Anthropic's recommended model in the same stream. Haiku 5.5 has no server-side
  fallback, so its refusals end as a refusal, and the panel says the model declined. After a fallback partway
  through a reply, the thinking and tool calls from before the switch don't run and aren't sent back. The `fallback`
  block stays where it was, as the API asks. Tool calls are held until the reply ends for this reason.
* **Tool input isn't streamed early** (`eager_input_streaming` stays off). The panel doesn't show a call's input as
  it arrives, and with it off the API checks each parameter before sending it.
* **Errors:** 401 points to Preferences > AI. 402 is a billing problem. 404 names the model the key can't use. 413
  says to clear the conversation. 429 gives `retry-after`. 529 and a mid-stream `overloaded_error` say to try again
  in a moment. A reply that runs past the context window says to clear the conversation.

**Would change if:** strict mode takes the bounds or open objects, Haiku gets a server-side fallback, or a
feature needs to change the history (then `thinking-binding-controls` with `drop_block`).

## D-203 An installed copy finds its files next to itself (2026-12-16, TODO 0.13)

* `cmake --install <build> --component ayana --prefix <folder>` writes `bin/` (the programs and `managed/`) and
  `share/ayana/` (samples, docs, template images, the C++ module SDK, the reflection manifest). The folder can be
  moved or copied to another machine.
* `share/ayana/` has the same layout as the source tree, so `resourceRoot()` (`core/Paths.h`) only swaps one root for
  the other. A development build has no `share/ayana` beside it, and keeps using the source and build folders.
* The build's `dotnet`, `cmake`, `ninja` and C++ compiler are used while they exist; elsewhere `findTool()` looks in
  PATH and the usual install folders (an app started from the desktop gets a short PATH).
* The `installed_copy` test plays a Lua, a C# and a C++ project from a moved copy. On macOS it does so with the
  source and build folders unreadable.
* Not included: an app bundle, signing or an installer. A finished game is packaged separately (TODO 0.14).

## D-204 Crash reports are local text files (2026-12-16, TODO 0.16)

* A crash or failed check in the editor or the player writes `crash-<date>-<process>.txt`: the program and version,
  what happened, the stack and the last 100 log lines. Windows also writes a minidump. Nothing is sent anywhere.
* **Where:** the editor's settings folder (`Crashes/`, Help > Show Crash Reports), the game's save folder for the
  player, `<project>/Library/Crashes` for headless runs, or `--crash-dir`. The folder is made only when needed.
* **A small handler of our own, not Crashpad.** Crashpad catches more (it watches from a second process), but it's a
  large Chromium build and a helper program to ship, for a report nobody uploads. Revisit it if reports are ever sent.
* The handler allocates nothing and takes no lock; `backtrace()` isn't promised to be safe in a handler, but works in
  practice once it has been called before, which installing does.
* The program still ends as it would have, so exit codes and the system's own reports don't change.
* After a crash the next editor start says so in the Console, once. Unsaved work is recovered separately (D-093).
* Release builds show exported names only until symbols are kept beside the package (TODO 0.14).

## D-301 Two themes: Dark gray and Light gray (2026-12-20)

**Choice:** The editor has two themes, **Dark gray** (the default) and **Light gray**. They replace Dark, Dark Gray
and Light. Dark gray is the old Dark Gray theme (D-040). Light gray is the old Light theme with gray surfaces
instead of near-white ones (`bg.panel` `#E1E1E5`, `bg.window` `#C9C9CF`). Its text and status hues are Light's.
Preferences > Appearance keeps **Match system**, which picks one of the two. The Hub has a theme button in its
title bar (the sun or moon), and View > Theme lists both.

**Why:** The owner asked for "only two main colors, dark gray and light gray". The near-black Dark theme and the
white Light theme are gone.

**Compatibility:** Settings files and `--theme` / the Console's `theme` still accept the old names: `dark` and
`gray` mean Dark gray, and `light` means Light gray. The new names are `dark-gray` and `light-gray`.

## D-300 The Project Hub redesign (2026-12-20)

**Choice:** The Hub follows the owner's mockups in `docs/design/mockups/hub/`. Its window is fixed at
920 x 600 points (times the UI scale) and can't be resized; the editor gets its own size back when a project opens.
The Projects page has a recent-projects card, a drop area and a status bar. The Templates page has a 3 x 2 grid of
cards. Both have a Search field, Open... and New Project. The old sidebar, Learn and profile are gone. Each row's ⋮
menu is the mockup's:
* **Open** (Enter)
* **Run** (Cmd/Ctrl+R): starts `ayana-player --project <folder>` as a separate process.
* **Rename**: edits the name in `project.ayana`. The folder keeps its name.
* **Duplicate** (Cmd/Ctrl+D): copies the folder beside it as "Name copy", without `Library/`, which is a cache.
* **Show in Finder / Explorer / File Manager**
* **Remove from list**: the files stay.

A project folder dropped anywhere on the Hub opens it.

**Colors:** The Hub has its own tokens (`HubColors` in `Theme.h`) because the mockups' grays aren't the editor's
panel grays. There is a dark set and a light set, chosen by the theme (D-301).

**New project page:** It replaces the old dialog. It has the name, the location (shown with `~`), and the scripting
language: C# | C++ | Lua, with C# the default. The owner removed Targets. The empty project adds a 2D | 3D choice,
which the mockup doesn't have, where Targets was. The language is saved as `scripting = csharp|cpp|lua` in
`project.ayana`. Nothing reads it yet; the Create > Script menu still lists every language.

**Open project page:** It replaces the file dialog behind Open.... It has a drop area with Browse folders..., a
Project folder field that checks for `project.ayana` as you type, and a list of the projects found one level down in
the projects folder and in the recent projects' parent folders. A folder dropped on this page fills the field instead
of opening at once.

**Tooltips:** The Hub draws its tooltips in its own colors and inside its own window. The editor's light-theme
tooltip could open as a separate window with a dark background, which made it unreadable.


## D-471 A line around what's selected, and no handles with the Select tool (2027-01-02)

Asked for by the project owner, as Blender and Unity have it.

* **What's selected has an orange line around it in the Scene view,** in 2D and 3D, with everything under it in the Hierarchy. Objects that touch
  in the picture share one line. It's seen through what's in front, so nothing selected is ever lost. Only the Scene view has it: the Game view, the
  player and thumbnails ask for none.
* **The Select tool shows no handles.** It used to show those of Move. Move, Rotate, Scale and Rect have theirs; W, E, R and T pick them. In 2D the
  Select tool still drags an object itself. Lining up corners with V is the Move tool's.
* **A collider's lines are 1pt now, also on what's selected:** a box on a box lay exactly on the orange line and hid it.
* **A dot marks the origin** with the Select tool, so that an object without a picture is still found. In 3D, lights and cameras have their icon
  instead, with an orange ring.
* **How:** the selected meshes are drawn once more with the shadows' pipelines, seen from the camera, into a depth buffer, which takes care of posed,
  cut-out and custom-shaded ones; sprites, tiles and shapes into a texture whose alpha counts. A last pass colors the pixels just outside. It comes
  after the tone curve, so the color is the token's, and nothing is made for it before something is selected.
* Without a line: particles, hair, fluids, foliage, water in 2D and pixel worlds. They have their dot and their own gizmos.

## D-470 The Scene view with Blender's mouse buttons, and a ball of axes (2027-01-02)

Asked for by the project owner, with pictures of Blender's.

* **Preferences > Scene View > Navigation: Ayana (as before, and the default) or Blender.** In Blender's the middle mouse turns the view around
  what's selected, with Shift it slides it, with Ctrl or Cmd it zooms (up comes closer). What a drag is, is decided when it starts.
* **Alt and the left button stand for the middle one there,** with the same Shift and Ctrl, as Blender's Emulate 3 Button Mouse: a Mac's
  trackpad has no middle button. The right button flies and opens the menu in both, and the wheel zooms in both.
* **In 2D** there is nothing to turn around: the middle mouse pans with or without Shift, and Ctrl or Cmd zooms.
* **The ball of axes is the same in both styles.** It replaces the three lines with letters. A click on an end looks from there, and again on
  the same one from the other side; a drag anywhere on it turns the view. The magnifier and the hand under it are for dragging.
  A click on the middle used to go back to perspective: a drag does now, and 5 on the number pad or the projection menu, as before.
* **Axes keep Ayana's names:** Y is up, where Blender has Z.
* A press alone no longer leaves a flat view: turning starts with the first movement.
* **Two fingers on a Mac's trackpad do what the middle mouse does,** with the same Shift, Ctrl and Cmd, and follow the fingers whatever the scroll
  direction is set to; a pinch zooms, in both styles. What they do is decided when they're put down, so a key let go of while the movement runs
  out changes nothing. SDL's wheel events don't say what turned, so on macOS Ayana looks at the system's own: fingers have phases, a wheel
  doesn't. A wheel still zooms. In Ayana's style two fingers zoom, as before. Windows and Linux don't tell the two apart: there, two
  fingers are a wheel.
* In 2D small steps of the zoom add up until they make a whole pixel; before, a trackpad's were each rounded away.
* Not taken over: Blender's own keys (G, R, S) and its other number pad keys.

## D-469 Nobody hangs on a corner in 2D (2027-01-01)

* **In the air, what's too steep to stand on stops a push as a wall does.** The Character Controller 2D turned the push along the surface. On a crate's corner that lifted as much as gravity pulled, so someone who jumped a little late
  and held the key stayed there. Found by making a game with Ayana, in which one jumps onto crates all the time.

## D-468 Terrains with eight layers, holes and caves (2027-01-01, TODO 9.16)

* **Caves are in the terrain's own file,** dug with a brush, in place of models that are placed in a hole: one drags in the Scene view and walks in. The file keeps, in blocks of 16 x 16 x 16 points and only near a cave, how far each point is outside it. Highland's
  file, with four more layers and a cave 50 units long, is 26 KB larger.
* **Only where a cave comes near is the ground made another way.** The rest stays a field of heights, with its simpler levels, and is as fast as before. By a cave, the hills and the cave's wall are found in tetrahedra, six to a cube. They're split as the
  ground's squares are, so in each both are flat, and each is cut by the other exactly: the hills keep their shape to the last point, the cave's mouth has a clean edge, and a test finds every edge of the surface shared by two triangles.
  Cutting the smaller of the two distances, as is usual, gave a mouth with teeth.
* **Physics has the same triangles:** Jolt's height field leaves those squares out, and a mesh beside it has the cave. Navigation, rays, the editor's brushes, `terrain_point` (the cave's floor, for a point inside it; none in a hole) and
  `terrain_layer` (the walls' layer) go by them too, and plants don't grow in an opening.
* **A hole** is for what a cave isn't: a well, or the place where a model of a dungeon begins. It's a mark on a point; the triangles at it are left out.
* **Cave walls show one layer** (Cave Walls, "Rock" unless chosen), with its pictures from three sides. Their uv says how far below the hills they are, and the sky's light fades with it: 5 units below, a little less than half is left.
* **Eight layers with a second shader** ("engine:Terrain Eight"), used only where more than four were painted. One shader for both made grounds with four layers about 15% of a frame slower. At each place the four with the most count.
  For it, a material's shader may now have 12 textures, 4 before; projects' own too.
* **Files from before are read as they are, and a ground without any of this is written as before,** byte for byte, so older Ayanas open it. One with it has a new mark ("AYTERR2"), and an older Ayana says that it's of a newer one.
* **Measured** on an Apple M5: four layers, no change (12.9 ms a frame in Highland at 2560 x 1440, before and after). Eight layers, a third kind of flower and the cave: 1.5 ms more. Another ground with eight layers and 53,000 triangles of cave: 0.15 ms more at 1920 x 1080.
  Each ball that the Cave brush digs takes 8 to 17 ms, 25 times a second at most.
* **The Cave brush goes further in when nothing moved.** A weak one on a steep hill takes slices thinner than the distance between the ground's points, which changed nothing, however long it was held.
* **Not while playing:** as before, a terrain can't be changed by scripts. FEATURES.md has it among what's left.

## D-467 World cells that are seen but not loaded (2027-01-01, TODO 9.15)

* **Far Distance in the World Streamer:** cells beyond Load Distance, up to this far, show their models and terrains. They aren't in the scene: no objects, scripts, bodies, lights, sounds or particles, and scripts can't find them. 0, and so off, unless a
  world asks for it.
* **Not a merged, simpler mesh for each cell,** as other engines build ahead of time: that's another file for each cell that gets old when the cell is edited, and another step before a build. Simpler levels (D-267), instancing and Far Pictures (D-464)
  already make what's far cheap to draw; what cost much was having all its objects. So only the objects' looks and places are kept.
* **Read on worker threads,** four at a time and the nearest first, so those that are about to be loaded don't wait. When a cell comes in, what stood for it goes in the same frame, and the other way round; a cell that was left is shown as it was left.
* **What's only a few pixels large is left out** (about 4 at 1440 lines, by the game camera's view). Characters are left out at any size: nobody moves them.
* **Measured** on an Apple M5, a world of 1,600 cells with 25 objects each, of which about 1,100 within 900 units: showing them takes 1.0 ms of processor time a frame more than only the 33 near ones, and 40 MB; loading them all takes 4.1 ms more, and 80 MB.
  All of them ran at the display's 120 frames a second.
* **The Expanse sample** shows its whole world this way, and has less fog, which hid the edge before.

## D-466 Far plants of a landscape are pictures (2027-01-01, TODO 9.15)

* **Far Pictures (D-464) holds for a Foliage's models too.** They had three simpler levels; a picture is now the last. The compute pass that finds the plants in view picks it by how large each plant is on the screen, so their number still costs the
  processor nothing. They use the same pictures as objects with that model and material.
* **Wind and what walks through lean the whole picture,** by as much as the crown of the plant would be moved. The trunk of a real one is bent, and so a storm shows the largest difference; at that distance it isn't seen.
* **Not the built-in grass and flowers:** a tuft has hardly more triangles than a card. Shadows are the model's.
* **Measured** on an Apple M5 at 2560 x 1440, 20,000 plants 60 to 1,200 units away: maples take 8.8 ms in place of 95, and pines 2.4 in place of 6.3, with Far Pictures at 64. At 48, 14 and 2.8.
* **A fault found on the way:** plants were drawn without the colors that their model has in its vertices, so models that are painted that way grew white. They have them now.

## D-465 Far characters are pictures of their clip (2027-01-01, TODO 9.15)

* **Far Pictures (D-464) now holds for animated models too,** for those of 40 pixels or less: their pictures are smaller. No other setting, and nothing to prepare.
* **Pictures of a clip, not of a character:** the first time one is far enough, its model is taken at 24 moments of a second of its clip, 24 at most, each from 64 sides, 32 pixels wide and high. All that play this clip share them, each at its own step.
  From level to straight down only, as crowds are hardly ever seen from below. A walk of 0.7 seconds takes 13 MB. A test compares walkers with their pictures, and with those of the other foot in front, which are much further off.
* **Only who plays one clip and nothing else** is a picture. While one fades into another clip, blends two, aims, places its feet, moves by root motion, is moved by a timeline, or wears decals of its own, it's drawn as the model.
* **More sides or larger pictures didn't help:** 256 sides in place of 64 came 8% closer, at four times the memory. What's lost is what's thinner than a pixel of the picture, such as the edge of a collar.
* **A model that's as rough all over and doesn't glow** has no pictures of these, still ones included, which halves what they take. And the limit is now 256 MB for all pictures in place of 48 models; what comes after stays a model.
* **Measured** on an Apple M5 at 2560 x 1440: of 4,000 walkers 40 to 200 units away, 3,804 are pictures, and drawing all of them takes the graphics card 2.1 ms in place of 3.4. That's less of a gain than for trees, as a character has far fewer
  triangles. They're still posed each frame (about 2 ms for 4,000, over several threads), since scripts may ask where a hand is, and their shadows are the model's.

## D-464 Far models are pictures of them (2027-01-01, TODO 9.15)

* **Far Pictures in Post Processing 3D:** models that are that many pixels high or less are drawn as a card with a picture of them. 0, and so off, unless a scene asks for it. 64 is the most, as the pictures are 64 pixels wide and high.
* **Pictures from 144 sides,** taken by the graphics card the first time a model is far enough, one model a frame; until then it's drawn as it is. Nothing is imported or saved, and a model whose material changes gets new ones. They take about 12 MB
  for each model, for 48 models at most, and are let go of ten seconds or so after they were last seen.
* **Not only colors:** also which way the surface faces, how deep it is, how rough and how much like metal, and its glow. So a card is lit by the sun, lamps, shadows and fog as the model would be, and takes each copy's own color.
* **The three nearest sides are blended,** each looked up where the line from the eye meets what that picture shows, which is what its depth is for. So nothing jumps as the camera goes round. The nearest counts far more than its share, and the outline is sharpened
  again: blended evenly, crowns turned soft and their edges speckled.
* **One card for all parts of a model** (`DrawItem::parts`), so a trunk and its leaves can't be in front of each other the wrong way round.
* **Edges** cover as many of a pixel's four samples as the picture says; with temporal smoothing, another part of it in each picture.
* **Shadows are still the model's.** Few far things are within the reach of the sun's shadows, and those draw at a simple level.
* **Measured** on an Apple M5 at 2560 x 1440: of 10,000 maples 100 to 900 units away, 9,354 are pictures, and drawing all of them takes 6.5 ms in place of 47. 10,000 pines: 1.9 in place of 4.1.
* **The change itself doesn't stand out:** a test goes round a wood, and a model turning into its picture changes less of what's seen than moving the camera by less than a pixel does (11 and 16 of 255 for maples, 7 and 16 for pines).
* **Not for** animated characters (next), the project's own shaders, models with morph targets, what's see-through, and below 32 triangles, where a card isn't quicker.

## D-463 Far away, first measured: what's seen is copied by many threads (2027-01-01, TODO 9.15)

* **A test that says what distance costs.** `far away: what forests and crowds cost` (a skipped one, like the other cost tests) spreads the samples' own trees and walkers over a plain and times the graphics card, as they
  are and as pictures of two triangles in the same places, which is the least that they could cost. The samples themselves run at the display's limit, so they can't tell.
* **What it said,** on an Apple M5 at 2560 x 1440: 10,000 maples 100 to 900 units away take 48 ms and as pictures 0.8; 10,000 pines 4.0 and 0.7; 4,000 walkers 3.3 and 0.7. A maple is 98 separate pieces of some 30 triangles, which
  simplifying doesn't join, so its simplest level still has half of its triangles: that's what pictures are for.
* **Occlusion culling (D-269) took 5 to 8 ms of 10,000 objects, hidden or not,** as one thread copied all the visible ones of a kind. Now each group of 64 counts its own, the counts are added up, and then every object knows its place and is
  copied by itself: 0.4 to 1.0 ms. They keep the order they came in, which is why one thread did it before, so surfaces in one place still don't flicker.

## D-462 Cloth from a model's own mesh, and tearing (2027-01-01, TODO 9.14)

* **A Cloth can take a Model,** or a part of one, instead of its plain sheet. With only Part set, it's a part of the animated character that it's under: a cape or a skirt made in the same file. That part then hangs from the character's skin,
  held points following the joints by their weights, and the character no longer draws it. Without physics it's drawn where the animation has it.
* **What holds it** is an edge of the model, as deep as Pinned Depth, or **Painted**: the points that the model's maker painted black. Vertex colors are in every modeling program, and need no file or tool of our own.
* **Corners at the same place are one point,** so seams don't open. At most 4,096 points; a model with more isn't used, and the log says so. Normals are worked out each frame, without tangents: a normal map on cloth isn't used.
* **Stays Within** keeps worn cloth near where the animation has it, which keeps a skirt out of the legs more cheaply than colliders do. Worn cloth doesn't meet the capsule its character walks with, as that's wider than the body.
* **Tears At** says how far it stretches, 1.5 times its length for instance, before it tears there. The pull has to last two steps, so that a start or a turn doesn't tear it, and an object that's put somewhere else takes its cloth along. Scripts cut it
  with `cut_cloth(from, to)`, also with Tears At off. Both follow the edges of its triangles: a finer mesh makes a finer tear. Cutting through triangles would look smoother, but makes slivers that physics can't hold still.
* **What's cut off falls** and lies on what's below. Switching the component off and on mends it. Nothing is saved.
* **Cloth from a model, or that can tear, weighs half a kilogram a square unit.** A plain sheet keeps the kilogram a point it has always had, so that existing scenes move as before; a stone would bounce off that.
* **Cost** on an M5, a step: 0.14 ms for 324 points and 0.39 ms for 1,024, whether it can tear or not. A cut or a tear makes the body again: 0.4 ms for 144 points, 3 ms for 1,024, 11 ms for 3,600. So large ones tear in fewer steps.

## D-461 2D shapes: holes, gradients, lines that change width (2027-01-01, TODO 9.13)

* **A hole is a shape of its own,** right under the one it's cut out of, with Cuts a Hole on. So it's moved, turned, animated and scripted like any object, can be any kind of shape, and the Edit Shape tool edits it. A second ring of points inside
  a path would have been shorter to store, but only for paths and with tools of its own.
* **Holes may lie anyhow:** over the edge, on it, over each other, or so that they cut the shape in two. What's left is worked out again only when a shape or hole changes. Where edges touch, a hole is larger by up to 0.03% of the shape's size:
  sides that lie exactly on each other are neither in nor out.
* **Everything follows:** the outline, glow, grass strips, collision, shadows and roofs. A shape that stays in place keeps its smooth edge for what rolls on it, now around its holes as well. Only a filled shape can have holes.
* **A gradient has two colors,** along a direction or from the middle outwards, over the shape's box. They're mixed as they're seen (sRGB), with their opacity, and times the texture. More colors: lay shapes over each other.
* **A path's outline has a width at each point,** times Outline; 0 is a tip. On curves it eases from one to the next, on straight pieces it's even. An open line is as solid as it looks: wedges with round joints.
* **Scripts** have `path_width` and `set_path_width`; the rest are fields of Shape 2D. All of it works the same in Lua, C# and C++.
* **Cost:** each shape sends 64 bytes more to the GPU. To gather 500 stars takes 0.04 ms with or without gradients, 0.24 ms with a hole each, and 1.5 ms when all 500 holes move (M5, one thread). One shape with 200 holes that overlap is cut anew in less than 5 ms.

## D-460 Decals on animated characters (2027-01-01, TODO 9.12)

* **A decal has On Character,** off at first. On, it goes on the animated model it's under, bends with its skin, and lands on nothing else. The model may also be beside it, under an object above both: scripts and physics often move a parent.
  The world's decals still leave characters out (D-360), or dirt on the floor would swim over their feet.
* **It lies on the skin as the model was made.** Each vertex passes on where it was before its joints moved it, and the decal's box is in that space. So it bends, and there's nothing to sort or copy when the character moves. The box is placed
  there once: by the joint whose vertices are nearest, in the pose the character has when the decal is added (in the editor, at rest), or by the joint of a Joint Follower above it. It's placed again when the decal is moved under the character.
  For a box that reaches over two limbs that a pose brought together, the nearest joint's limb is right and the other one may not get it.
* **A character has its own list,** up to 32, the last ones by order. The shader goes through that list and not the view's cells, as a character's decals move with it and would need sorting every frame.
* **New decals under an animated model have it on** when the editor makes them, and face the model from its front.
* **No rain or snow on characters** still: that's the weather's choice (D-369), not a decal's.
* **Cost** on an M5 at 1080p, with 16 decals on a character that fills much of the view: 0.1 to 0.2 ms. Games without them: none that could be measured in Highland and Glade (the same within 0.03 ms).

## D-459 The 3D picture's size follows the frame time (2027-01-01, TODO 9.11)

* **Post Processing has a Target FPS,** off at 0. When the GPU needs longer than a frame may take, 3D is drawn smaller, down to **Smallest Size**, and larger again when there's room. 3D Size is the largest it gets. The upscaler (D-363)
  brings it to full size, and keeps what it has gathered when the size changes, so a change isn't seen: at most 0.02 levels between two frames in the test.
* **With a target the upscaler is always on,** at full size too. Otherwise edges would look different each time it came to full size.
* **It looks at the GPU's time alone.** A frame that waits for scripts or physics isn't faster with fewer pixels. The time is counted from when the frame before was done (`GpuFrameTimes::busyMs`), as frames overlap: 14 ms of work can take 30
  from start to end.
* **Smaller at once, larger with care.** Three frames in a row over 97% of the time make it smaller; one alone is a hiccup. It grows where it expects to stay under 90%. From each change it learns how much the size matters, as in some scenes
  most of a frame has nothing to do with it. After a try that fails it waits twice as long, up to 1,440 frames. Sizes are steps of 5%, because each new one makes textures.
* **Each renderer by itself,** so the parts of a split screen and Camera Pictures each have their size. The editor's Scene view stays at 3D Size; the Game view follows the target, and what the editor itself draws counts too. The Profiler
  says how large it is, as does the player's `--frame-stats`.
* **Where a GPU can't tell its times,** nothing happens.
* **Measured** on an M5 at 2560 x 1440, without waiting for the display, Target FPS 120: Atrium from 78 to 90 frames a second to 120, drawn at 0.6; Highland from 66 to 75 to 120, at 0.55. Glade gains little, 68 to 72 at half size: its depth
  of field is always drawn at full size and takes 8 of 14 ms.

## D-458 Relief on tiles, and a fixed resolution with bars (2027-01-01, TODO 9.10)

* **A tilemap has a Normal Map,** and so has a layer with a tileset of its own. It's laid out as the tileset is, so flipped and turned tiles need nothing more. The tiles' blocks stay on the GPU as before: whether they have one is said
  for a whole block, not for each tile.
* **A fix on the way:** small pictures share a texture, but their normal maps never did, so a small sprite read its relief at the wrong place, in 2D and as a lit sprite in 3D. The renderer now knows where the picture is in the shared
  texture.
* **A 2D camera has a Resolution,** off at 0. It uses what split screen has: a part of the screen, here the largest whole multiple that fits in the middle, and black around it. So the pointer, Camera Follow 2D, world UI and scripts know
  about it already. It works in a part of a split screen too.
* **Pixel Perfect decides between whole steps and as large as fits.** In a window smaller than the resolution the picture shrinks: seeing all of it matters more than even pixels.
* **Draw Small is a second setting,** off: some games want smooth turning with small art, others the look of an old console. Drawn small it's a picture of 320 x 180, enlarged pixel by pixel. A following camera then moves in those pixels.
* **The game's UI stays on the picture,** as its corners would be on the bars otherwise. A canvas may have all of the window instead: **Inside Bars** off.
* **Cost** on an M5 at 1080p with 8 lights: relief 0.5 ms, as the light is worked out at full size. Drawn small, all of it takes 0.1 ms, relief too.

## D-457 A project's shader in shadows, and outlines on glass (2027-01-01, TODO 9.9)

* **A mesh's shadow is drawn with its project's shader** when that has a `vertex()` or the material is Cutout: the same vertices, and `surface()` run for its holes. Nothing to turn on: the old shadow was an error, not a look. Others
  keep the engine's faster way.
* **The pass before the picture too** (depth and motion, for ambient occlusion, smoothing and depth of field). A mesh that its shader moved left a dark print where it would have been. Its motion is `vertex()` now less `vertex()` with
  the time of the last picture, so what sways is smoothed and blurred right.
* **A lamp's map is drawn again when the shader's numbers change,** and each frame only if the shader asks for `time()`. What looks at the camera in `vertex()` keeps the shadow it had in a lamp's map until something else moves.
* **A see-through mesh's outline** is three draws: the mesh, its depth alone, and its shell, which then shows only around it. So what's behind the mesh but drawn after it, as two see-through things in each other, is hidden by it: only
  for those with an outline.
* **Cost** on an M5, 400 spheres in the sun's maps at 1080p: 1.7 ms for plain ones and for bent ones, 2.4 ms with holes.

## D-456 Light and shadows for particles and hair (2027-01-01, TODO 9.8)

* **Two settings each, off at first,** so a game made before looks the same. **Scene Lights**: lamps light it, and it's dark where something stands in the light. **Shadow** (particles) and **Casts Shadows** (hair): it
  throws one.
* **The same lights and maps as meshes.** `lamplight.slangh` reads the lights' lists and the shadow maps that are there already, so nothing is drawn twice for it. Particles are lit at their corners, hair at each point of a strand.
* **See-through shadows are made of dots.** A shadow map knows only "here" or "not here", so a puff leaves out some of its pixels, others for each puff. The pattern repeats every 3 pixels and the maps are read 3 x 3 pixels at a
  time, so it comes out as an even gray. Puffs on top of each other get darker. Only particles with Alpha blending cast one: what adds light, such as fire, has none.
* **Hair's shadow has fewer, wider strands:** about 5,000 of them, whatever the number of strands. And a map draws only what it can see: of an emitter, a ball around all the places it has been in two lifetimes, as its smoke stays
  where it was born.
* **A lamp's map is drawn again only when something in it moves,** as before; particles and hair that move count.
* **Not in the scans of a Light Probe Volume** or reflection probes, as they aren't in them either.
* **Cost** on an M5, a small picture: 5,000 puffs 0.03 ms with a shadow; 20,000 strands 0.45 ms lit by lamps, and 0.7 ms more with a shadow in nine maps.

## D-455 Berry Bump, a game for two (2027-01-01, TODO 9.6, 9.7)

* **One sample for both:** split screen, input for each player and morph targets. None of the older samples could show them: they're for one player, and their models have no such shapes.
* **In Lua, C# and C++,** as Meadow Dash, with the same test that compares the three. All have the same priority.
* **Few scripts.** `Garden` has every rule and `Pip` only moves and looks, so the three versions stay easy to compare.
* **No chance in it.** Berries grow on a clock and fly apart in a ring, so a round played with the same keys always ends the same.
* **The models are made by the generator,** with the new `tools/samples/gltf.py`: parts of one material, with morph targets that are given as the points' other places.

## D-454 Morph targets (2027-01-01, TODO 9.7)

* **Shapes belong to the model, by name.** Meshes with a target by the same name share it, so "Smile" moves the lips and the teeth. Nameless ones are called "Shape 1". Only the vertices that a shape moves are kept.
* **Who says how much:** the Morph Targets component (the Inspector's, and `set_morph`) for the shapes it lists; then the Animator 3D's clips; then the model. It replaces rather than adds, so a value set is the value shown.
* **A layer of an animator** works on joints, and a shape has none: a layer changes those that its clip has keys for.
* **The vertices are changed on the CPU,** into a vertex buffer for each object, and only when the shape changes. So shadows, rays, custom shaders and skinning draw it as any other mesh, on every backend, with no shader of their own. A
  buffer is written again only once no frame on the way reads it. The writing is shared among the cores: 200 faces of 10,000 points, all changing, hold 60 frames a second on an M5 (about 0.05 ms of one core for each).
  On the GPU it would be cheaper for crowds, at the price of a compute pass and barriers in every pass that reads vertices; to do when a game needs it.
* **Simpler versions of a mesh keep what its shapes need.** They're made from the mesh at rest, where a closed eye's lid can look like nothing, so how each point moves counts as much as where it is.
* Not virtual geometry: a model with shapes is an ordinary mesh, also with that setting on.
* Not done: the motion of a shape in motion blur and temporal smoothing (as cloth), tangents that follow the shape.

## D-453 Input for each player (2027-01-01, TODO 9.6)

* **The same actions, and a player's number after them:** `input.action_down("jump", 2)`. So a game for one becomes one for two without actions of another name. Without a number they read everyone's, as before.
* **A player has devices:** the keyboard, half of it, the mouse, gamepads. At first each has the gamepad of their number, and the first one the keyboard and the mouse too. `input.set_devices` changes it, and
  `input.last_device` tells where something was pressed, for a screen where players join. Up to 4 players, as there are 4 gamepads.
* **Two on one keyboard:** the keys under the left hand (with Space, Tab, Escape and the modifiers on that side) are one half, all others the other. `move` has WASD and the arrows already, so it works for both. What's
  bound to Shift, Ctrl or Alt is on the right one of them for the right half.
* **Bindings are everyone's.** Two with a gamepad each have the same buttons.
* The devices aren't saved: who sits where is another matter each time. In an online game a player's number is ignored for the objects of others, whose actions come over the network.
* Not done: a menu of the game's UI is moved through by everyone.

## D-452 Split screen (2027-01-01, TODO 9.6)

* **A camera has a place and a size on the screen,** from 0 to 1, in place of a "two players" switch: halves, quarters and a map in the corner are all the same thing. While every camera has all of the screen, one
  shows, as it always was. As soon as one has less, every enabled camera with a part is drawn, and the game camera is behind them if it has all of it.
* **Each part is a view of its own,** with its own renderer and a texture as large as the part (D-451's). They're put together, then the game's UI, the fade and the filter for color vision go over all of it, once.
  So a UI that's for one player is placed in their part with anchors.
* **Parts meet at whole pixels,** whatever the window's size: a part ends where the next begins.
* **Scripts:** `screen_ray`, `screen_to_world` and the mouse in the world go through the camera whose part the point is in, and so does the pointer over world UI. New is `camera.at`, and
  `camera.world_to_screen` takes a camera; without one it stays the game camera's.
* **A timeline that shows a camera has the whole screen,** then it's split again.
* Shakes, zoom and fades are for all parts. Placed sounds, tracks in snow and world streaming go by the first camera.
* **Cost:** Night Watch in two halves takes 1.2 to 2.1 ms more than one view of the whole window, of 10 to 11 (M5, Release, 2560 x 1440).
* **Tests:** the GPU tests of effects are a group of their own: under the sanitizers the group they were in took up to its limit of 300 seconds.

## D-451 A camera that draws into a texture (2027-01-01, TODO 9.6)

* **The picture is an asset:** a `.picture` file, **Camera Picture** in the Create menu. The camera picks it in Draws Into, and anything that takes a texture shows it: materials, sprites, particles, UI Images. So no
  script is needed, and no handles of textures in any language. The file has nothing in it; the size belongs to the camera. Until a camera has drawn it, it's dark.
* **Such a camera never is the screen's,** and shakes, zooms and blends of the screen's camera don't touch it. Of two cameras with one picture, one has it.
* **A renderer for each picture,** as temporal smoothing, particles and exposure remember the frame before, which is another view's. It draws before the views that show it, so a picture is of this frame; one
  that's seen in another picture, or in its own, is of the last.
* **Without what lies over the screen:** the game's UI, debug lines and the filter for color vision. UI in the world is in it.
* **Pictures a Second** draws it less often. Particles then take the time they missed in one step. Hair and fluids take short steps only, so they're slow in such a picture.
* **2D cameras show all of their View Height** in a picture, also when that's less than a pixel for each of the art's. On the screen it stays as it was, never below 1.
* **Cost:** that of a view of its size. Night Watch's, 320 x 320, takes less than what one run differs from the next (1 ms of 10 on an M5 in Release, 2560 x 1440). Making the renderer takes 10 ms on Metal and 85 on
  Vulkan, once.
* Night Watch has an owl's view of its grounds in the corner.

## D-450 Motion blur (2027-01-01, TODO 9.5)

* **As long as a shutter is open, not as long as a frame:** Motion Blur at 1 is a film camera's 1/48 of a second, whatever the frame rate. So a trail is as long at 120 frames per second as at 60.
* **From each pixel's motion** in the early pass, which temporal smoothing already had (D-271); it's drawn now for either. The fastest motion is found for tiles of 1/27 of the picture's height, which is
  also the longest half of a trail. Then each pixel is mixed along two ways: its own, for what shows behind it as it passes, and the fastest near it, for what passes before it. One way for both, as
  McGuire's filter has it, left a hard edge in the middle of a trail.
* **Not in the Scene view,** where one looks around to see; **not for players who asked for less motion** (D-382); and not on the frame after the picture was cut to another place.
* **Upscaling left ghosts** of fast bright things on a still background, about five frames long: pixels are believed for that long where nothing moves (D-363). One that showed something moving isn't any more.
* **Cost** on an M5 in Release at 1920 x 1080: 0.5 ms when nothing moves, 1.7 ms when all of the picture does.
* Rubble has it on, for its cannonballs.
* Not done: shadows, particles, hair, sprites and see-through meshes take the motion of what's behind them; 2D views have none.

## D-449 `.cube` looks, and looks that fade (2027-01-01, TODO 9.5; follows D-353)

* **A `.cube` file is a texture asset,** read into the strip of squares that a Look already was, so pickers, packages, mods and the shader treat both alike. Our own reader, after
  Adobe's Cube LUT Specification 1.0: tables, curves, both together, and ranges other than 0 to 1. A plain table of up to 65 steps is kept step by step; anything else is worked out at 65.
  Errors name the line. Import settings that make textures smaller leave it alone.
* **Look Fade, a setting and not a function:** seconds that a new Look takes to come in. A script, in any language, only sets the look. In the editor, a look is there at once.
* **Up to four looks at a time, each with its share.** A look that changes halfway through a fade starts from what's to be seen then, so nothing jumps; with more than four, the ones that show least
  go. What the shares leave of 1 is the plain picture, so fading from and to no look needs nothing of its own.
* **Four reads for each color, not eight:** the tetrahedron that grading tools use. About a tenth cheaper for one look and a third for two; grays stay gray.
* **Cost** on an M5 in Release at 1920 x 1080: at most 1.1 ms for a look, and 1.7 ms for two while they fade. At most, as the GPU lowers its clock with so little else to do: all
  the other passes took three to four times as long as in D-353's measurements. D-353 never measured a look by itself.
* Threshold's night is cold until its doors open.
* Not done: looks for a camera's log footage, which expect another picture than a game's.

## D-448 Fog on particles, hair and unlit sprites (2027-01-01, TODO 9.4; follows D-359)

* **Sky and Fog's Fog on Effects:** particles, hair and unlit sprites fade into the fog as a mesh at the same place does, with the lamps' beams before them. It's off in scenes made before, so they look the same, and on in the ones that
  Create > Light > Sky and Fog makes from now on.
* **What's added to the picture** (a glow, a spark) only gets fainter. It doesn't take the fog's color, as the fog behind it is in the picture already.
* The fog is worked out for each pixel in a module of its own, `air.slang`. Sprites in fog have their own shaders, built when the first one is drawn, so 2D games don't pay for it.
* **Cost** on an M5 at 1920 x 1080, with 400 clouds of smoke over the whole picture, about the worst there is: 1.2 ms, or 2.2 ms with Light in Fog on. Next to nothing with ordinary effects.
* Caravan and Dust Relay have it on.
* Not done: sprites with a project's own shader, and the surface of a Fluid.

## D-447 Weather in 2D (2027-01-01, TODO 9.3 c; follows D-369, D-356)

* **The same component,** Weather and Time, works in a scene with a 2D camera. So scripts, the kinds of weather and how one goes into another are the same in 2D and 3D. A 2D scene with one looked as if it had none before.
* **The light:** the camera's ambient light is multiplied by the hour's and the clouds', and lightning adds to it. Lights 2D stay as they are. A scene that's painted as a night sets Time of Day to 12.
* **What falls is lit by the 2D light,** pixel by pixel, so at night rain shows around a lamp. It is before the sprites up to a sorting layer and an order.
* **Seen From Side:** a line over the view, 1024 columns wide, says how high the highest solid thing is along the way the rain comes down, and the shader lets nothing fall below it. Solid is what has a Collider 2D that isn't a trigger, tiles on a
  layer with Collision, and Shadow Casters 2D (a roof one walks behind). An invisible wall doesn't count: many levels end in one, far higher than the view.
* **Snow and water on the ground** lie on a second line, straight up and only of what stands still, before the sprites up to Ground Order.
* **Seen From Above:** drops land all over and leave rings. There are no dry places, and the ground doesn't change: nothing says what's a roof.
* **Fog** is a Haze 2D of its own.
* **Cost** on an M5 at 1920 x 1080: a storm 0.4 ms of the GPU, snow 0.7 ms. The lines take 0.4 ms of the CPU a frame with 2,000 colliders and a map of 400 x 100 tiles. The tiles are looked at again four times a second (2.7 ms at most in that
  map), so a tile that's dug away lets the rain in after a quarter of a second.
* Lamplight has a drizzle.
* Not done: dry places seen from above, tracks in 2D snow, wind that moves 2D particles and plants, a sky that follows the time.

## D-446 Rain drops on windows (2027-01-01, TODO 9.3 b; follows D-369)

* **A material's Rain Drops,** 0 by default: how many drops hang on it and run down. It's a setting of the material, not of the weather, because only the maker knows which surfaces are glass. Windows, windscreens, bottles and wet metal take it.
* **They follow Weather and Time.** Drops hang there while the ground is wet, and dry with it; they run while it rains, more of them the harder it does. A running drop takes along those in its way and leaves a trail.
* **Only where rain gets to.** The map from above that keeps a porch dry is asked a little before and behind the pane, so a window in an outer wall has drops, one in a room or under a roof doesn't. Only steep surfaces have them: the ground has its puddles.
* **Each drop is a small lens:** the light through it is the sky's and the ground's upside down, not what's really behind it. Lamps and the sun glint on them. On a transparent material they are less see-through than the glass.
* **They are drawn, not simulated,** from the place in the world and the time. So they don't stay on glass that moves: a car's windscreen has drops that slide over it as it drives.
* From further than about 5 millimeters a pixel, drops are too small to see and become a faint haze, so they don't flicker.
* **Cost** on an M5 at 1920 x 1080, when glass fills the whole picture: 1.0 ms of the GPU. Nothing at 0, where a material without the other rich settings keeps its simpler shader.
* Not done: drops on the camera's lens, a real picture of what's behind in each drop, drops that go along with a moving vehicle, and drops on Foliage.

## D-445 Tracks in the snow (2027-01-01, TODO 9.3 a; follows D-369)

* **Weather and Time's Track Depth,** 0 by default: how deep the snow gives way. **Track Time** says how many seconds of the heaviest snow fill a track. Tracks stay while none falls, and go when the snow has melted.
* **Characters leave footprints,** by how far they've walked and as large as they're tall; only while they stand on the ground. What has a Rigidbody 3D and a Box, Sphere or Capsule leaves the furrow of its own underside. What stands still leaves none.
  Nothing has to be set up on them.
* **Nobody asks how high the ground is.** A map from above, 64 units wide at 32 points a unit, keeps for each place how high the lowest thing was that went over it, and when. The shader compares that with the height of what it draws. So it works on
  a Terrain, a model and a cube alike, and a track on a bridge doesn't show on the road below.
* **Nothing fades by itself:** a point keeps the time it was pressed, counted in how much snow has fallen since. So the map is only written where something moves.
* **The map goes along with the camera,** a little ahead of it. Tracks more than about 30 units from its middle are forgotten.
* **Only a look:** the snow's normals and shade change, not the ground's shape. The map takes 16 MB of memory and as much of the GPU's, while there are tracks.
* **Cost** on an M5 at 1920 x 1080: 0.26 ms of the GPU with tracks on all of the ground in sight. Nothing at 0.
* It uses the pixel worlds' way of copying only the parts that changed (D-298).
* Not done: footprints placed by the feet of an animation, tracks in mud and sand, tracks of Convex and Mesh colliders, snow with a thickness.

## D-444 Fluids that meet colliders, and keep their depth (2027-01-01, TODO 9.2 b; follows D-294)

* **Fluid's Meets Colliders,** off by default. The water then flows around and rests on what has a Collider 3D in its basin: a Box, a Sphere or a Capsule, still or moving, up to 64 of them (the nearest to its middle). Triggers aren't met, nor are Convex,
  Mesh and Terrain colliders: a cup is made of boxes.
* **The basin is where the water can be,** as before. For water that runs over a floor, make it as large as the place. What only touches its edge, such as the walls built around it, isn't met: the basin keeps the water off it, and drops would stand on
  its rim.
* **Nothing goes through a thin or a moving wall.** Each solid is kept with where it was a frame ago, and a particle's way is followed in the solid's own space, so it stops at the face it came to and slides along it. A wall 0.02 thick holds. What moves
  pushes the water: a bucket carries it, and tips it out. Water doesn't push back.
* **Fixed: water sank into one flat layer.** One step of four rounds a frame couldn't carry a deep basin's weight, so 50,000 particles ended at the height of the floor. D-294's "settled, its top 0.47 above its floor" had measured the last drops
  still falling. Now each frame has steps of about 1/180 s (4 at most) with two rounds each, and they settle 0.57 deep, where filling it exactly would be 0.58. Existing fluids stand deeper than they did. The renderer's numbers have the average height
  now, which the tests check.
* **Cost** on an M5, Release, 50,000 particles: 3.8 ms a frame to move them (3.2 ms before the fix, measured the same way), 3.9 ms with 8 colliders, 5.4 ms with 64.
* Not done: Convex, Mesh and Terrain colliders, and bodies that float in a Fluid.

## D-443 Foam on water (2026-12-31, TODO 9.2 a; follows D-294)

* **Water 3D's Foam,** 0 by default, so existing lakes look as they did. **Foam Width** says how far it reaches from a shore, and **Foam Time** how long it stays behind what moves.
* **Three places have it.** Around a collider that comes out of the water, found on the water's own grid; along any other shore, a landscape's or a model's, where the early depth pass shows something close below the surface; and where something went in,
  out or across, kept on the grid and fading.
* **Only boxes, balls and capsules** count as standing in the water. Other shapes are taken for boxes there, so a landscape's would be foam all over; its shore comes from the depth instead.
* **The pattern is made in the shader,** bubbles of two sizes that drift, and evens out far away. There's no texture to choose. Foam hides what's under it and is rough.
* The depth is of what's seen on the screen: something in front of the water at a shore can hide a little of its foam's edge. Reflection probes show only the foam of the grid.
* **Water with foam doesn't glow:** its two settings use the place of the glow in the object's data. Lava keeps its glow with Foam at 0.
* **Cost** on an M5, water filling a 2560 x 1440 view: about 0.5 ms on the GPU, 0.15 of it the early depth, which many games draw already; 0.3 to 0.5 ms on the CPU for a grid of 128 x 128. Nothing at 0.
* Not done: spray, and foam on a Fluid.

## D-442 Emoji in color (2026-12-31, TODO 9.1; follows D-441)

* **The game brings the font.** None is bundled: a whole one is 5 to 10 MB. Any font in Assets that has emoji is found, as for other scripts.
* **Both ways fonts keep them:** shapes with colors and gradients (COLR, versions 0 and 1), painted at the text's size by HarfBuzz's own rasterizer, and PNG pictures (CBDT, sbix), scaled. SVG in fonts isn't read. A font of pictures alone, without outlines,
  is accepted now.
* **Pages of their own in the glyph atlas,** in sRGB with alpha. Letters keep theirs, so text without emoji costs what it did.
* **The text's color doesn't tint them,** but its alpha fades them. A shadow and an outline are drawn from the emoji's shape, in their own colors.
* **Which font:** a character comes from a font of letters where one has it, as emoji fonts have digits too. U+FE0F after a character asks for the emoji and U+FE0E for the text's look, as Unicode says. The project's default font is never the emoji one
  if there's another.
* **One emoji, one step:** flags, skin tones, keycaps and people joined with U+200D are one glyph when the font has it. The caret, Delete and Backspace take them whole.
* **Every game is 1.2 MB larger** for HarfBuzz and its rasterizer: 24.6 MB on disk for Meadow Dash, 36.4 for The Lost Gate. The limits of D-276 are 20% over that again. Building it for size would save 0.16 MB of it, at the cost of speed.
* Tests and Market Day use a few emoji cut out of Noto Color Emoji (OFL) with hb-subset: 57 KB. The editor's own fields don't show emoji in color.

## D-441 Text in every script (2026-12-31, TODO 9.1; follows D-101, D-111, D-191)

* **Two libraries, both in the player:** HarfBuzz (which glyphs, and where; MIT, old style) and SheenBidi (which way each part runs, Unicode's bidirectional algorithm; Apache-2.0). HarfBuzz is built as one file without what isn't used:
  Apple's own font tables, variable fonts, vertical text, math.
* **Plain text goes the way it went:** Latin, Greek, Cyrillic, Chinese, Japanese and Korean with one glyph per character are still placed by `Font.cpp`, so no existing game's text moves by a pixel. Anything else in a text, or a second font, sends all of
  it through `TextShaping.cpp`.
* **Which way:** each paragraph is read as its first letter is, or as UI Text's new **Direction** says. A text that begins with a Latin word but is Arabic needs that, or the invisible sign U+200F first.
* **Align Left is where reading begins,** and so the right edge for Arabic and Hebrew; Right is the other. One layout then serves every language, and a menu's labels stay by what they name. The elements themselves aren't mirrored.
* **Fonts for what a font lacks** come from the project: its other fonts, in their paths' order. A translation shows once its font is in Assets, with nothing chosen on any text. No font is bundled for it: Noto's are free for games, and each is
  25 to 250 KB. A line is as tall as the tallest font in the text asks.
* **Carets:** one place per character, on its right when it's read from the right. Letters that became one glyph share its width; accents and vowel signs have no place of their own, and the arrows and Delete pass them with their letter.
  Backspace takes one character, the accent first, as elsewhere. The Left key goes left: on through the text in a line that's read from right to left. A selection is as many rectangles as it needs where two directions meet.
* **Letter spacing is left out** of scripts whose letters join, which it would tear apart.
* **Cost:** about 4 to 6 microseconds for a label and 40 for 200 characters on an M5, each time it's drawn; plain text takes 2 and 13 as before.
* **Not done:** Thai, Lao and Khmer wrap only at spaces, as they need a dictionary; text from top to bottom.
* **Fixed on the way:** with the player's larger text (D-382), what's typed in a text field grew but its caret and selection didn't.
* Market Day has a language setting: English, Arabic and Hindi. Its captions and signs follow.

## D-440 Turned UI elements (2026-12-31, TODO 9.1; follows D-101, D-102, D-107, D-110, polish 3.25)

* **UI Rect has a Rotation,** in degrees around its pivot, counter-clockwise as an object's Rotation Z. What's on the element turns with it.
* **Layout knows no turns.** Anchors, rows and scroll views work with the rectangle as it would be level, so nothing that was laid out before changes. Each element keeps how it's turned on the screen with everything it's on
  (`UiTurn`: a cosine, a sine and a move). Drawing, the pointer, the UI Designer and the player's `--click` all ask it.
* **Clicks go to where it's seen,** also while a tween turns it. A tween's move and scale still leave the clicks where layout put the element, as before.
* **UI Tween has a Rotate track,** over the element's own Rotation. Less motion (D-382) leaves it out.
* **Clipping:** a level scroll view clips with the scissor rectangle, as before. A turned one is clipped in the shader. Of several turned differently inside each other, the innermost is exact and the others clip by the box around them.
* **Edges are smoothed** when a quad is turned, over one pixel, and only where a picture ends: not where the parts of a sliced or tiled one meet. A level quad draws exactly the pixels it did.
* **An element scaled unevenly under a turned one doesn't lean:** quads stay rectangles.
* **In the UI Designer,** dragging just outside a corner turns it, by 15 degrees with Shift. Outlines, handles and snapping follow. A turned element that's resized keeps its opposite corner where it's seen, and one whose pivot or anchors
  change stays in place.
* Market Day's shopping list hangs a little crooked, and is stamped when it's done.

## D-439 The editor's start has limits in CI, and a C++ build whose files went isn't an error (2026-12-31, TODO F.6; follows D-276, D-434)

* **`tools/perf/measure_editor.py`** starts the release editor in the Hub, and straight into Sandbox and The Lost Gate, and reads its own "Started in" line. The first start of each has a limit, and so has the middle of the next five.
  CI's macOS job runs it and puts the table, with each step's time, in the job's summary.
* **The limits are wide at first** (`editor_limits.json`: 2 s for a later start, which takes an M5 0.2 to 0.4 s), as CI's shared machines vary a lot. Later: those usually take 1.2 s for the Hub and 1.4 s for Sandbox, so both limits are 2.7 s, twice that, as D-370 did for games.
* **Only macOS,** as with the games: CI's other machines draw in software, which says nothing about a start.
* **A C++ build that fails after files it began with were deleted says nothing about the code,** so it isn't reported. It happened when a script was undone while it compiled, and failed CI's slow memory check twice. If the module is still
  there, or comes back, it's built and loaded again; one that came back unchanged used to stay unloaded.

## D-438 Vulkan's pipelines are kept on disk (2026-12-31, TODO F.5; follows D-371, D-434)

* **`DeviceDesc::cacheFolder`** says where. The editor's is `Cache` in its settings folder; a built game's is `Cache` beside its saves. Checks, tests and scripted runs of the player have none, or a folder of their own.
* **One file, `pipelines-vulkan.bin`,** some 2 MB: the driver's own data, which says which card and driver it's for, after a short header with its size and hash. One that's damaged, cut short or another card's is ignored, and replaced on the
  way out. It's written beside the old one first. Over 64 MB it begins anew, as pipelines of older versions stay in it.
* **On an M5, through MoltenVK:** the pipelines at the start take 35 ms rather than 80, and Highland's first picture 200 ms rather than 435. It also helps within one run, as every renderer makes the same pipelines.
* **Metal** needs nothing: the system keeps what it compiled.
* **Direct3D 12 waits for numbers from a real card.** Windows and the drivers keep compiled shaders themselves, so a second cache may bring nothing. The Console's "Started in" line tells.
* **Not done, though planned, as measuring showed no need:** pictures prepared with the templates (a new project of either opens in under 0.3 s since D-435 and D-436), and the built-in rock's virtual geometry (tens of megabytes on disk for
  1.3 s in the background, in the few projects that use it; imported models' has been kept since D-362).

## D-437 What a project will need is made ready before it's opened (2026-12-31, TODO F.4; follows D-434, D-436)

* **Sound starts on another thread** while the window opens. The system takes some 50 ms to give a device, and a project's opening used to wait for it.
* **So does .NET,** if the project that's about to open, or the last one, has C#: 10 to 30 ms. Only the runtime: a project's code is neither built nor loaded before it's opened, as it may be someone else's.
* **Lua and C++ have nothing to start.** Lua's is there in no time, and a C++ module is a library of the project's own.
* **The renderers of the thumbnails and the Game view are made while the Hub shows,** one at a time, half a second after it has come up and while the mouse is still. With pipelines on disk each takes some 20 ms, too little to notice. The
  Hub itself comes some 15 ms sooner, as it no longer draws the thumbnails first.
* **The last project's files aren't listed ahead,** as was planned: that takes 1 to 3 ms for the samples. Looking for its C# has the system read the folders anyway.

## D-436 A project opens with its scene complete (2026-12-31, TODO F.2; follows D-206, D-434)

* **What the first scene shows is loaded before the editor comes:** pictures, models, materials and skies, read and decoded on all cores by what `assets.preload` uses. They used to load one after another when first drawn, in a window
  that didn't answer.
* **The splash's picture shows it,** with the step and a line. From the Hub it fills the Hub's window, which grows into the editor's when the project is there. From the editor it's in the middle of the window.
* **Only if it takes long:** after 0.3 s, and 0.15 s into the loading. Most projects are quicker, and then nothing flashes by.
* **At most 15 s.** The editor comes then, and the rest when it's ready.
* **Keys and clicks meanwhile are dropped;** what's let go of is passed on, so that no key stays pressed.
* **The log has each part's time,** as for the start: "The project opened in 240 ms: …".
* **Checks and screenshots** open a project as before, without the screen or the wait, unless they ask with `--splash`.

## D-435 Opening a project doesn't wait for its scripts to compile (2026-12-31, TODO F.3; follows D-057, D-060, D-434)

* **C# and C++ compile in the background when a project is opened,** as they did already after an edit. The window was frozen for that long: 0.3 to 1 s for C#, 2 s and more for C++. What's up to date is loaded at once, which takes
  some 30 ms, and Lua needs neither.
* **Play waits.** Asked for while scripts compile, or when they're stale, it starts once they're done; the status bar says so ("Compiling C# scripts and C++ module… then Play"), and the Play button shows it. Pressed again, it doesn't start. With compile errors it doesn't
  either, and says why, as before.
* **Until then a script's card says that they compile,** as its fields come from the compiled class. What the scene has set for them is kept.
* **A build of a project that was closed meanwhile is dropped.** Its classes would have gone into the project opened after it.
* **Only what a person presses waits like that.** Assist's tools, `--play` and the checks build first and go on when it's done, so that what they do next finds the game running. `--background-scripts` gives a check the other way.
* **Run > Compile C# Scripts and Build C++ Module** are in the background too.

## D-434 The splash shows what the editor is doing, and only when that takes long (2026-12-31, the owner's request; follows D-303, D-304, D-306)

* **It came after all the work,** as Dear ImGui was only set up then, and stayed for 1.6 s: the Hub was ready in 0.25 s and shown after 1.85. Dear ImGui now starts first, and the splash is drawn between the steps of `init()`:
  what's being done, and a line for how far it is. It goes when the work is done.
* **A start under 0.3 s has none,** nor one that's nearly done by then: it would only flash by. The owner chose this over always showing it. It shows on a first start, when the graphics driver compiles some hundred pipelines,
  and on slower computers. A project that's opened directly gets a screen of its own (TODO F.2).
* **Its frames are drawn by the main thread,** between two pipelines and at most every 40 ms, rather than with the work on another thread: the devices aren't made to be used by two at once. A single long step still holds
  the picture still.
* **Each step's time is in the log,** in one line after the first frame, on every computer: "Started in 240 ms: Opening the window 98, Preparing graphics 20, ...". `--splash` asks for the splash, `--no-splash` for none, and
  `--splash-screenshot` takes its picture.
* **What comes before Ayana's own code isn't ours to show:** about 1.1 s of a first start on macOS.

## D-433 How the Code panel looks: themes, fonts, cursors, and one surface with its tab (2026-12-31, TODO 8.10; follows D-418, D-421, D-422)

* **A script's colors are a theme of their own** (`editor/app/CodeTheme`), chosen in Preferences > Code Editor: Same as Ayana (the usual one), Ayana Dark, Ayana Light, Gruvbox Dark and Gruvbox Light. It covers
  the text, what's behind it, the numbers, the cursor, the map, the scrollbars and the strip of tabs, and Flow's Code. Lists, cards and the foot belong to the interface and keep its colors, so the names in the
  completion list have the interface's word colors.
* **Gruvbox's colors are sainnhe's Gruvbox Material** (MIT, in THIRD_PARTY_NOTICES.md), whose extension isn't kept up any more. One thing differs: its strip of tabs is as light as the text's background, and here it's
  a shade darker, as the owner asked of every theme.
* **The shown file's tab has the text's own background, in every theme,** and stands on it with no line or gap. Its corners are the engine's usual 2 px (D-312), at the top only. It was first in Ayana's violet, 7 px round and curving
  out at its foot; the owner saw that and chose this, and a lower strip (28 px, was 34).
* **No picture before a file's name.** D-421 had put one there; it's still in the list of what's found in all scripts.
* **What asks something about the shown file is above the tabs** (changed outside, a suggested change), so that nothing comes between a tab and its text.
* **Fonts are the computer's own,** found by reading the font files, without a new library: upright, of the usual weight, their letters measured to be all as wide. JetBrains Mono comes with Ayana, is the usual one, stands in
  for a font that's missing, and lends the letters that a font doesn't have. A missing font's name is kept, so that it's used again once it's installed.
* **The cursor's styles and animations have Visual Studio Code's names and timing,** also in the settings, as that's how one knows them. Reduce motion keeps it still.
* **The Scripting layout is for writing:** the script in the middle, the files at the left, the Console below, Assist at the right. The Hierarchy and the Inspector are tabs behind them.
* **The FileSystem panel jumped back to its top** because the project's own row has no path, which was also how "nowhere to scroll to" was written.

## D-432 Fireflies, a sample made only with Flow (2026-12-31, TODO 8.8; follows D-426 to D-430)

* **Every script is a graph,** nine of them, two being nodes of the sample's own. A test fails if a script without a graph appears in it.
* **It ships in Lua,** which runs in every build of Ayana. The test writes the graphs in C# and C++ too, plays a whole round in each, and wants the same end from all three.
* **The graphs are text in the sample's generator,** and `ayana-flow` writes their scripts, so a change in what Flow writes shows up in the test as files to write again.
* **What making it showed, and is fixed with it:** a C++ block captured its script when it didn't use it, which compilers warn of; a wide graph opened too small to read, with its beginning cut off; and the Inspector
  said "Not used" of graphs, and of C# and C++ scripts, that objects of the scene do run.

## D-431 Assist makes and changes Flow graphs (2026-12-31, TODO 8.8; follows D-044, D-165, D-424, D-426)

* **A Proposal can hold a graph** (`graph`), as the whole text of its file. A graph is short, and a text that's replaced in one place, as in a script, would leave wires that lead nowhere.
* **It's checked as the editor would write it:** every node, wire and value, and that its script can be written without going over a file that isn't the graph's or was changed by hand. What's wrong goes back
  to the AI by node, before anyone sees a card.
* **The card shows the script, not the graph's text:** that's what the game runs, and what one can read. For a change it shows the lines that go and come.
* **`add_script` gives an object a graph or a script,** in Lua, C# or C++, in the same Proposal. Accepting is one undo step for the graph, its script and the object.
* **The AI learns the nodes from `get_api`** (`nodes`), which is made from the same list as the panel's menu, so a new engine function is there with nothing written for it.
* **A graph is sent only when one asks about it,** with the button in the Flow panel, as with scripts (D-424). There's no tool that reads graphs.
* **The mock provider makes a coin pickup, and writes what's asked as a note,** so the whole way can be tried and tested without a key.

## D-430 Nodes of one's own in Flow (2026-12-31, TODO 8.8; follows D-426 to D-429)

* **A node is a graph in a file of its own.** Its Input and Output nodes are the pins, and When It Runs is where its steps begin. The file's name is the node's: `Bounce Back.flow` is `own.bounce_back` in a graph.
* **It writes no script.** What's in it is put in its place in each graph that uses it, before that graph's script is written. A call to a shared script would need three ways to share code, one for each language, and
  a way to wait inside it. The price is a longer script when a node is used often.
* **One node works in every language,** as a graph with it is written in the graph's own language. The node's language is only what its Code view shows.
* **Its variables are its own for each place it's used in,** so two of the same node on one object don't count together.
* **What comes after the node comes after the last of its steps,** along `then` or `after`: a Wait inside holds up what follows.
* **"Make a Node..." takes the selection out into a file, as one undo step.** Events and steps that change a variable or run a function of the graph stay: those belong to it. A variable that's only read becomes an input.
* **Renaming the file renames it in every graph, in the same undo step.** Scripts of the graphs that use a node are written again when it changes, but not those that were changed by hand.
* **A node can hold others, but not itself.** Of two files with the same name, the first is used and the Console says so.
* **Watching shows the node as a whole:** that it ran, and what it gave. What's inside isn't lit, as it can be in many places at once.

## D-429 Watching a Flow graph while the game plays (2026-12-30, TODO 8.7; follows D-045, D-284, D-419, D-428)

* **A copy of the script runs that also says what it does:** `flow.at` for each node it comes to, `flow.value` for each value, in Lua, C# and C++ alike. A debugger could do it without a copy in Lua only.
* **The copy isn't hidden, and changes nothing.** While the game plays, the panel shows it as the graph's code. The script on disk stays as it is. `gameplay_flow_*_watched` plays the copies and compares them
  as it does the scripts, and one of them has every node there is.
* **Lua's copy is given to the game as it loads. C# and C++ are built in `Library/Watch`,** a copy of the project's code with the watched scripts in it. A game that's built never looks there. C++ that includes
  files from outside `Source/` by a relative path can't be built there.
* **The eye turns it on, for each graph,** also while the game runs. It isn't kept in the graph or the project. A graph with a problem, or a script changed by hand, isn't watched.
* **One object is shown:** the selected one, or else the last that ran the graph. What's done stays lit for 0.3 seconds of the game's time, so it stays lit while the game is paused.
* **Stopping at a node pauses the game at the end of that frame,** as Pause does. A script can't be held in the middle of a line in all three languages. The values are those that the node had.
* **A line of a graph's script, in the Console, leads to its node,** watched or not.

## D-428 The Flow panel (2026-12-30, TODO 8.6; follows D-374, D-418, D-426)

* **The Material Graph's canvas, with a second kind of pin:** an arrow for what comes next, which only goes to another arrow. Many wires can go into one, and one goes out of each. A wire is taken off by its end.
* **The graph, and the settings or the code beside it.** With nothing selected, Settings has the variables. The code is only shown, colored as in the Code panel: it's changed through the graph. A click on a line
  selects its node, and a selected node's lines are marked.
* **A wire let go over nothing asks for a node,** and lists only those it can go to. A step put into a wire keeps what came after it. The menu has Flow's own nodes at the top; script functions and components
  have a menu each. Searching goes over all of them.
* **A wire that doesn't fit is refused, with the reason,** as is a value that would depend on itself. What isn't complete is allowed, and listed above the settings: a click leads to the node.
* **Another language, or another name for a variable, keeps what objects have set.** Names are written differently in each (`jump_speed`, `JumpSpeed`, `jumpSpeed`), so the open scene's objects are changed in the
  same undo step. The script in the language before goes, unless a scene or prefab that isn't open may use it: then it stays, and the Console says where.
* **A build that files changed under says nothing when it fails:** the next one does. Renaming a script, or choosing another language, while C# or C++ was building gave an error about a file that was gone.
* **The rules are in `editor/flow/FlowEdit`,** without UI, for Assist to use too (8.8).
* **A graph opens in the panel,** from Assets, from a line in the Console and with `--open`. While the game plays, and when lines of the file can't be read, it's only shown.

## D-427 Flow graphs in a project: the script comes with the graph (2026-12-30, TODO 8.6; follows D-374, D-426)

* **The script is written when the graph is,** in the same undo step. Lua and C# are beside the graph, C++ is in `Source/`, with the module's `CMakeLists.txt` when the project has none. It's an ordinary script
  from there on: it builds, reloads and goes on an object as others do, and the player knows nothing of graphs. A `.flow` file isn't in a built game, or in a mod.
* **A graph that changed on disk** (Git, another editor) writes its script too. What's wrong with it is said in the Console, with the line. For one that's changed in the editor, that's for the panel to say.
* **With a problem in it, the last script that worked stays,** so that a graph that's half made doesn't stop the game.
* **Never over someone's work:** a script changed by hand is only written again when that's asked for, and a file of that name that isn't the graph's, never.
* **Renaming and moving a graph takes its script along.** A C# or C++ class gets the new name, and so do the objects of the open scene. Scenes and prefabs that aren't open are named in the Console, not changed.
  Deleting a graph leaves the script, which objects may still run.
* **Create > Flow Graph asks which language,** as none is the usual one (D-311). Dropping a graph on an object adds the script it writes.

## D-426 Flow graphs: a text file, and a script in Lua, C# or C++ that does the same (2026-12-30, TODO 8.5; follows D-045, D-419)

* **A graph is a `.flow` file,** a node a block, with its wires under it by name (`condition <- 7 result`, `then -> 9`). Two people's changes to different nodes merge, and a line that can't be read is said
  with its number.
* **Two kinds of wires:** what happens next, and values. A step does something, in its turn. A value is asked for wherever it's used, as if it were written there. What a step gave is kept in a variable, one
  of the whole script when something outside its block asks for it.
* **What's done is worked out once, without a language** (`editor/flow/FlowScript.cpp`): which steps follow each event, what's inside an If or after a Wait, what has to be kept. Then one of three ways of
  writing puts it down. When several steps lead to one, that one gets a function of its own.
* **Everything in the script API is a node,** and so is every field of a component: from the manifest, with nothing written for each. About 70 are Flow's own: events, If, Repeat, Wait, math, messages.
* **The same in all three is tested by playing.** `tests/gameplay/flow_values` and `flow_time` play one graph in each language and compare. `flow_every_node` compiles a graph with every node there is, so
  a new API function that one language can't write fails there. The played ones found C's own `remainder()`, which gives another answer than Lua's `%`.
* **Differences that were taken out:** `%` of a negative number, dividing whole numbers, rounding halves, vectors of no length, an object that isn't there. Waiting is a function that's called later in each
  of them, though Lua and C# have `wait`: C++ hasn't, and the order has to be the same. **Not taken out:** two numbers of the engine's multiplied are rounded a little earlier in C# and C++ (the 7th digit).
* **The script is an ordinary one,** with a first line that says which graph wrote it and a hash of the rest, so that a change by hand is noticed, as for material graphs (D-374). No node numbers in it: which
  line is from which node is worked out again from the graph. The nodes' notes are its comments.
* **Going round without a Wait is refused,** as it would never let the game go on.
* **C++ got `ayana/module/Vectors.h`:** `a + b`, `distance`, `unit`. It's a header of its own, because modules that wrote such operators themselves wouldn't compile any more.
* **`ayana-flow`** writes a graph's script without the editor, for tests and builds.
* **Not yet:** the panel (8.6); nodes for lists beyond Count and For Each, `net.send` and `ai.set`.

## D-425 What Flow needs of the script API (2026-12-30, TODO 8.5; follows D-053, D-419)

* **A function that gives a value and also does something is marked `Step`** in `Api.h` (44 are). Flow runs such a one once, in its turn, and keeps what it gave. One without the mark is only asked, wherever
  its value is used. A test looks for names that sound like doing (`add`, `play`, `remove`) and have no mark.
* **What each language had in its own way is now the engine's too,** so that a graph does the same in all three: chance (`game.random`, `game.random_int`), and numbers as text (`text.number`,
  `text.vector`). Lua's `math.random`, C#'s `Random` and C++'s `<random>` give different numbers from the same seed, and each writes 0.1 differently.
* **`entity:call(name)` runs a function of another object's scripts, in any language.** Its name is found as each language writes it: `open_door`, `OpenDoor`, `openDoor`. UI buttons and behavior
  trees find it in the same way now.

## D-424 Assist in the code: explaining a line, and a fix that's seen first (2026-12-30, TODO 8.4; follows D-044, D-165, D-195)

* **A Proposal can change a script** (`edit_script`): a text that's in the script exactly once goes, and another comes in its place. It names what it changes, so it can't land somewhere else when the
  script was written in meanwhile; then it's refused. Only scripts of the project's own, in Assets and Source: never a package's, the engine's, or another kind of file. Agents (D-164) have it too.
* **It's seen as a difference** in the script, above its text, and on the card in Assist. Either one's Accept or Reject decides.
* **Accepting is one undo step of the editor,** with whatever else is in that Proposal. While the game runs it waits, as every Proposal does: the editor's undo doesn't work then.
* **What isn't saved counts:** the text in the panel is what's asked about and what the fix goes into. Accepting saves it with the fix, which the button says.
* **"Fix with AI" and "Explain" are behind the line the cursor is on,** when something is wrong there, and in the menu of a right click, where any line or selection can be explained.
* **A script is sent only when one asks about it,** and only to the provider that was chosen and agreed to (D-046, D-198); the setting says so now. Assist has no tool that reads other scripts. Of
  one larger than 60 KB, 300 lines on each side of the place go.
* **The mock provider's fix turns the line into a note,** and says that it doesn't understand code. It's the same in every language, so the whole way can be tried and tested without a key.

## D-423 From an error to its line, and finding in all scripts (2026-12-30, TODO 8.3; follows D-050, D-051)

* **What a build or the running game says is marked in the script too,** not only in the Console: the panel reads the Console's messages that have a file and a line. It goes when that line is
  changed, or when the next build or reload begins. A C++ mistake is so seen in the panel without clangd as well.
* **The same mistake isn't shown twice:** what's found while writing (D-420) is about the text as it is, so it goes first. An error of the running game that has only a line stays beside it.
* **All scripts are searched on a thread of its own,** in Assets, Source and Packages: Lua, C#, C++ and shaders. Text that isn't saved yet is searched as it is in the panel. It stops at 2000 places,
  and says so.
* **What's found is a list below the text that stays,** not the box of D-421: one goes from place to place in it.
* **It doesn't replace in all scripts.** That changes files one doesn't see; it belongs with a preview, as Assist's changes have it.
* **Its shortcut is Ctrl (Cmd) + Alt + Shift + F,** as Focus Mode has the one without Alt, and is in the menus already.

## D-422 The Code panel's map, and the size of its letters (2026-12-30, TODO 8.9)

* **The map is drawn from the text's own colors,** a line in 4 pixels: small letters, or a block for each word. Only the lines in it are drawn, so a long file costs no more than a short one.
  What's wrong, what was found and what's selected are marked on it.
* **It's the user's to set,** in Preferences > Code and with a right click on it: shown or not, its side, its width, letters or blocks, and whether the part in view is marked always or only
  under the mouse. In a panel too narrow for both, the text keeps the room.
* **The letters have a size of their own,** from 8 to 32, apart from the Console's: Ctrl (Cmd on macOS) with +, - and 0, or with the wheel. The line at the top stays there.
* **The pictures on the tabs are Ayana's own drawings** in the colors the FileSystem panel has for each kind of file, not the languages' logos, which have owners.
* **Preferences' page "Scripting (Lua)" is "Code" now:** what's there is for every language.

## D-421 The Code panel's foot, and the box it opens (2026-12-30, TODO 8.9)

* **One box for everything:** each button at the foot (errors and warnings, line and column, indent, line ends, language) opens the same box at the top of the text. What's typed makes its list
  shorter, the arrows choose, Return takes. It's what one knows from other code editors, and there's one thing to learn.
* **What changes the text is one undo step** in the file: the whole file to spaces or tabs, spaces at line ends, LF or CRLF. How wide a tab is shown and what the Tab key writes aren't in the
  file, so they aren't in the undo either; a file says them itself, by its lines, the next time it's opened.
* **A language that's chosen only colors.** Help still goes by the file's name, as that's how the engine and the compilers read it: a `.lua` file shown as Python isn't sent to either.
* **Mistakes are listed in the box,** the errors first, and not in a panel of their own: a build's and a running script's are in the Console already.
* **The box that finds floats,** and the text starts below it while it's open, so that it never covers the first lines.

## D-420 Help while writing Lua, C# and C++ (2026-12-30, TODO 8.2; follows D-047)

* **The questions and answers are the same in every language** (`editor/code/CodeHelp`): what could come next, what a call takes, what a name is, where it was made, and what's wrong. The
  panel doesn't know which language it asks. Each has a thread of its own, and works on the text as it's in the panel, saved or not.
* **Lua: Luau's own analysis,** in the editor (it's in no game), with the generated `ayana.d.luau`, which is installed with the editor. Scripts seldom say what `self` and `dt` are, but
  the engine does: their types are written in before the analysis, and places are counted back.
* **In Lua only what's certain is underlined:** what isn't Lua, a name that's nowhere, one that an engine object or module hasn't got, and a value of the wrong kind given to a function.
  Checking strictly said more than 800 things about the samples, which all run; now it says none, and a test keeps it so.
* **C#: a program of our own** (`managed/Ayana.CodeHelp`) on the compiler library that's in every .NET SDK. A project with C# needs the SDK anyway, so nothing is added or copied. It's a
  process of its own: the game's .NET in the editor isn't touched, and it can end without harm.
* **C++: `clangd`,** when the computer has it (Xcode's tools and LLVM bring it). It isn't shipped. It reads how the module was built, or, before the first build, what
  `AyanaModuleConfig.cmake` says. Without it the engine's functions, their texts and what they take still come from the module's headers; what's wrong is then said by a build,
  and the panel's foot says so.
* C# and C++ are both asked in the Language Server Protocol, by one client; places are in bytes, as in the panel.
* **The project's own names** (objects, tags, scenes, prefabs, sounds, materials, input actions, components, layers) are offered in a text that's given to a function which looks for one,
  in all three languages by the same rules.
* **The functions that the engine calls are written whole:** `on_update`, `OnUpdate`, `onUpdate`.
* An engine header that a name leads to opens for reading only.

## D-419 Flow writes Lua, C# or C++ (2026-12-30, the owner's request; revises D-045)

* **A graph is turned into a form that belongs to no language,** and each language is written from it. D-045 had Luau only.
* **The language is chosen for each graph.** Lua is what a new one starts with: it needs no build, so a change runs at once and on any computer. C# needs the .NET SDK and C++ a compiler,
  and both a build after each change.
* What D-045 says otherwise stays: a graph is a text file, what's written can be read and is shown, a source map leads back to the nodes, and no interpreter ships.
* Graphs can call functions of the project's own scripts, in whichever language those are.

## D-418 A code editor of our own (2026-12-30, TODO 8.1; follows D-047)

* **Its text model is written here** (`editor/code`), not a library's: undo has to work together with the editor's own history, Assist's changes have to go through it as Proposals, and what
  Dear ImGui's community has does either no more than colors or none of it.
* **Three parts:** `CodeSyntax` colors a line and knows where blocks begin; `CodeBuffer` holds the lines, cursors and undo; the Code panel draws. The first two don't draw, so tests drive them
  with thousands of random edits.
* **Colors are worked out a line at a time,** with what a line leaves open passed to the next, and only as far down as is shown. It's a reader of words, not of programs: 8.2 brings those.
* **The panel** (`editor/panels/CodePanel`) has files side by side in tabs. Double-clicking a script, the Console's places and "Open in Code Editor" lead there, unless Preferences names
  another editor for scripts: that one still opens.
* **Saving is one step in the editor's history,** apart from the scene's own changes; while the game plays it's only written. The panel follows what undo, Git or another program does to a
  file. When it has changes of its own then, it asks, and neither is lost.
* **Unsaved code is in the recovery copy** (D-093), beside the scene or alone, and also when it was written while the game played. Restoring opens it, not saved.
* **A renamed or moved file is followed.** A deleted one stays open and says so, so that its text isn't lost.
* **Leaving asks about unsaved files** as about the scene: closing one, quitting, another project, and what Git is about to change.
* **A file is written back as it was:** its line ends, and a mark at its start. The width of its indents is taken from the file.
* **Lua, C# and C++ have the same priority** in this and everything after it, by the owner's decision of 2026-12-30.

## D-417 The Caravan sample, and what it asked of the engine (2026-12-30, TODO 7.4 d)

An outpost in the desert whose well is running dry. Its three people ask for things, sell and teach, and all of it is in the four packages' files: one script has what only this
game knows (the sun, who's near, the screen, saving).

* **The sun is the opponent.** Water goes down outside of shade. So a hat, a cloak, a flask and the way one takes matter, and stats, items and abilities meet in one number.
* **Its packages are copies,** as in any project. The test compares them with those in `packages/`, and the generator copies them again.
* **`e:children()`** is new, in all three languages: a script couldn't find what's deeper than one level under its object without knowing each name on the way.
* **`assets.read_text` reads `.strings`** too, or the Dialogue panel couldn't add a line's words to them.

## D-416 Quests and dialogue: packages that listen (2026-12-30, TODO 7.4 c)

* **A quest's step waits for an event, by name.** The packages, and any script of the game, send those anyway (`talked:Mira`, `ability:dash`, `item_used:bread`). So there's no list
  of kinds of steps that a game would outgrow. `have` is apart, because items can be there already, and can go again.
* **A conversation is a text file,** one line each, that a writer can read and Git can merge. A graph of boxes was the other way: it shows branches better, and
  words worse. The panel says what's wrong with a file, as an arrow to a part that isn't there.
* **Keys for translators are at the ends of the lines,** put there by a button as one undo step. The file keeps the words as well, so it can still be read, and is what's said when a
  translation is missing.
* **What a file can do is a short list,** and `do` for the rest, which a script hears. No Lua in them: they're data, and mods may bring them.

**Would change if:** conversations need voices, faces or pictures; then a line's key names them.

## D-415 Inventory and items (2026-12-30, TODO 7.4 b)

* **One script for a bag, a chest and a shop.** What there is at all is in one file, and an inventory holds ids and counts: a new price is changed once, and a save file stays small.
* **Buying is all or nothing,** checked before anything moves, so that nothing's lost when a bag is full.
* **What an item does is what `stats.apply` takes,** the same words as for abilities. Without the package Stats an item can still be carried, sold and heard about (`item_used:`).
* **The bag on the screen is a prefab,** to change or to do without. It finds its parts by name.

## D-414 Gameplay packages, and stats first (2026-12-30, TODO 7.4 a)

**Choice:** four packages in `packages/`, each a few Lua scripts, a file of the project that they read, and a section in the Inspector. Nothing of them is in the engine.

* **Scripts, not components.** What a character's numbers mean differs in each game, and a package can be read, changed and left out. They're reached with `e:script("stats")`.
* **They don't need each other,** and use what's there: an ability costs stats, an item changes them. `needs` would make four packages one.
* **JSON files that the Inspector can edit.** Characters of a kind share one. Mods can replace them like any other file (D-408).
* **What changes a number is kept apart from it,** so that two effects that end at different times leave nothing behind. It isn't saved: a save file has what's true without them, and what's worn puts its own back.
* **Lua only.** C# and C++ scripts hear their events but can't call them.

## D-413 The Night Watch sample, and points held by a value (2026-12-30, TODO 7.3 d)

A small game of sneaking past three guards, for the senses, the behavior trees and their panel. The guards share one `.behavior` file.

* **`patrol` takes one of the tree's values** as well as an object's name: the object that holds the points, or its name. Without it, guards who
  share a file would share a round, and a file for each guard would be three files to change. `guard.lua` sets it.
* **The explorer is as visible as the light where they stand.** That's the game's own rule, in a script: `lighting.at` sets `Noticeable`. The
  engine's senses don't look at lamps, as in many games the dark is only a look.
* **Being caught costs the way back, not the maps,** and the guards return to their rounds, so that trying something is cheap.
* The gate is screened from the yard: nobody is seen where they start.

## D-412 The Behavior panel: a tree that lays itself out (2026-12-30, TODO 7.3 c)

**Choice:** the panel shows a `.behavior` file on the node canvas that material graphs have, from left to right. What a step holds is to its right and in order
from the top down, as in the file. **Nothing's placed by hand:** a dragged step goes to the nearest place in the tree, with what's under it, and a line shows
where. So the file says no more than what's done, and two people's changes merge.

* **Every step is under another.** A graph with loose ends would need a place in the file for what's never done.
* **A step's note is its title** in the tree ("Chase"), with what it is below it.
* **A file with a line that can't be read isn't edited here,** as that line would be lost. One with something left to fill in is.
* **In Play** it shows the selected object, or the first that does this: what runs is green, and the values are as they are now.

**Would change if:** trees get too large to read as a whole; then folding a step.

## D-411 Behavior trees: a file read like an outline (2026-12-30, TODO 7.3 b)

**Choice:** a **`.behavior`** file, one step a line, what's under a step further in; a **Behavior Tree** component runs it, after the senses and
before `on_update`. Its editor (7.3 c) shows the same file as a graph, laid out by itself: no positions are saved.

* **Text first.** It's reviewed and merged like code, and Assist can propose one. Notes (`#`) are kept, and shown on the steps.
* **`choose` looks from the top each frame,** so a chase takes over from a patrol without being told to. What was running below is stopped,
  its walk too. A `sequence` goes on where it was.
* **A check holds steps:** `knows` with a chase under it does the chase for as long as it's true. That's what others need a decorator, an
  "observer abort" and a sequence for. A check with nothing under it is just asked.
* **Whatever holds steps does them in order,** so `sequence` is seldom needed. The file's own steps too.
* **Scripts do what's the game's:** `do shout` calls a method of the object's scripts, as a button does, in any of the three languages. With
  `wait=true` it goes on until `ai.finish(self)`. There are no node classes to write and register.
* **Values are declared in the file.** `ai.set` of one that isn't there is an error: a mistyped name would go unseen otherwise.
* **A file with a mistake doesn't run at all,** and says why. Half a tree would do something else.
* **`ai`, not `behavior`,** in scripts: C# has `Behaviour` already.
* In multiplayer the computer that has the object runs its tree (`net.mine`), as D-401 has it for scripts.

**Would change if:** trees grow to need others inside them (one file run as a step of another).

## D-410 Senses: who notices whom (2026-12-30, TODO 7.3 a)

**Choice:** a **Senses** component that sees, hears and feels harm, and remembers it; `senses.*` asks it, in all three languages.
One component for 2D and 3D, with **In 2D** to say which.

* **It looks for a tag,** not for a component on the other: a game has its players tagged already. **Noticeable** is only for who's
  harder to see, crouching or in the dark.
* **Noticing takes time,** less when near, so that a player can slip past the edge of someone's sight. It's `sure` from 0 to 1;
  the events `noticed` and `lost` come at the first one noticed and the last one forgotten.
* **Sight is a ray to the middle of the other's collider.** Whoever stands behind a low wall with their head out isn't seen. More rays
  would be fairer and cost more; a game can put Noticeable's point at the head.
* **Noises are told by scripts,** `senses.noise(at, radius, who)`: which sounds matter is the game's to say, and a playtest without
  sound hears them too. Over half their reach they don't come through walls. Those with the same tag as the noise's maker don't mind it.
* **A noise makes it wonder, not notice:** `senses.place` says where to look.
* The component is `SensesComponent` in scene files and code, as `CameraComponent` is: the script library has the shorter name.

**Would change if:** many more than a hundred look at once. Each looks every frame, at everyone with the tag.

## D-409 The Workbench sample (2026-12-30, TODO 7.2 f)

A small game of sorting parcels. Its belts are the package `workshop.belts`: a component (a script with a prefab), and in the editor a panel, a
tool, an Inspector section and a menu item. The game allows mods and has two in its `Mods` folder, one for each way a mod works: **Gold Parcels**
adds something by calling a function that the game has for it, **Night Shift** changes what's there and replaces a file.

* **A game says how it's extended:** `add_kind` in `game.lua` is the only thing a mod needs to know of it. The kinds of parcel of the game
  itself go through the same function.
* The mods are beside `Assets`, not in it, so they aren't part of the packaged game. The player is told where they are with `--mods`.
* The parcels are the same in every game (a small random number generator in the script), so the test can push one at a known time.

## D-408 Mods for finished games (2026-12-30, TODO 7.2 e)

**Choice:** a game lets players add to it when its project says so (`mods = on`: Project Settings > Game > Allow mods; off by default). A mod
is a folder like a package's in `Mods`, beside the player's save data: `Assets/` holds its own files (`Mods/<id>/…` to scripts,
with `Scripts/main.lua` run at the start of the game) and `Replace/` files used instead of the game's of the same path.
[MODS.md](MODS.md) has it all. Scripts list and switch mods with `mods.*`.

**Why:**
* The package format is there already, with ids, versions and needs; a mod maker learns one thing.
* `Replace/` is a folder of its own, so a mod can't take the place of a file by accident.
* **Lua only.** It runs in the sandbox the game's own scripts run in. C#, C++ and shaders aren't in one, so those files are left
  out, with a warning, as are links to other files and kinds the engine doesn't know. No path from a script leads out of the
  game's files and the mods'.
* Nothing is written into a mod: without `.meta` files, ids come from the path, the same on every computer.
* A mod is switched on or off for the next start. Taking files away from a running game would need every cache to let go of them.
* Players must have the same mods to play together: their ids and versions are part of the version the host compares.
* A project that isn't packaged only uses mods named with `--mods`, so tests don't depend on what's on the computer.

**What it doesn't protect from:** a mod can do what the game's scripts can: change its save data, or use its network connection.
Its pictures, sounds and models go through the same readers as the game's. The manual tells players to add mods from people they
trust.

**Would change if:** games want mods from a store (Steam Workshop needs its SDK, a build flag as in D-388), or to be limited to
some of the script API.

## D-407 What packages add to the editor (2026-12-30, TODO 7.2 d)

* **In Lua, in `Packages/<id>/Editor`:** panels, menu items, Inspector sections, importers and Scene view tools. A project has its own in `Editor`. They're outside
  Assets, so no game has them. The library is in [EXTENSIONS.md](EXTENSIONS.md).
* **Lua and not C++:** it keeps working when the editor changes, loads in a moment, works the same on every system, and its sandbox keeps a stranger's package from the
  rest of the computer. A C++ editor plugin would have none of these. Engine modules in C++ stay possible, as before.
* **A Lua of its own for each package,** with a memory limit and a second for each call. One that fails is stopped by itself, and says why.
* **Undo without being asked for:** after a call that pressed something or set something, the scene is compared with the last step. What a draw
  function makes without either (`scene.spawn` in every frame) joins the next step. An extension that forgets undo still has it.
* **Reading a file changes nothing in the project,** so installing a package can't either. The dialog says that a package adds to the editor.
* **Controls are asked for in each frame** (`ui.button(...)` returns whether it's pressed), with the editor's own look: an extension can't choose colors or fonts.
* **Opening another scene starts them again,** since they may hold objects of the old one.
* The engine only knows of a host's library (`ScriptSystem::setHostLibrary`); all of this is in the editor.

## D-406 The Packages panel (2026-12-30, TODO 7.2 c)

* **Window > Packages** lists what the project has, with its version, source, author, license and what it holds, and says what's changed, missing or unmet.
* **Nothing is installed unseen.** A package is fetched, then a dialog shows what's in it; the project changes when Install is pressed. C#, C++ and programs
  get a warning, because nothing keeps them from the rest of the computer. Lua has its sandbox and gets none.
* **Installing, updating and removing are one undo step each,** the lock file included. What was replaced waits in `Library/Deleted` like any deleted file.
* **Getting missing packages asks nothing:** it's what the lock file says, to the byte, or an error.
* **Update gets it from the same place again;** Version lists a repository's tags that are versions. There's no notice of new versions by itself: that would contact
  other computers each time a project opens.
* Fetching runs beside the editor, on a thread that never changes the project.

## D-405 Where packages come from (2026-12-30, TODO 7.2 b)

* **A folder, a `.zip` or a Git address,** with a tag, branch or commit, and a folder inside the repository when it holds several:
  `https://host/talk.git#v1.2.0:packages/talk`. There's no shop and no server of ours.
* **A copy goes into the project,** and is committed with it. A project opens, and builds, without a network. A link to a shared folder would be lighter, and
  would break on the next computer.
* **`Packages/packages.lock` says exactly which:** version, source, Git commit, and what the files add up to. One file, not a wish list and a lock: a
  project's packages are few, and their versions are chosen by a person. Restoring gives the very same files or an error.
* **Work isn't lost.** A package that was changed in the project, or that was never installed, is only replaced or removed with `--force`. The sum leaves out
  `.meta` files, which the editor writes, and how lines end, which Git changes.
* **All or nothing:** a package is fetched and checked in `Library/Packages`, then renamed into place.
* **The user's own Git runs,** so its keys work, and never through a shell. Only `https://`, `ssh://`, `git@` and `file://`; no names or passwords in the
  address, as the lock file is shared.
* **What's in a `.zip` is not trusted:** names that lead out of the folder or that a system reserves, links, wrong sizes and sums are refused. The
  decompression is stb_image's, which the engine has already.
* **A missing need is said, not fetched:** a need names a package and a version, not a place to get it from.
* `ayana-build PROJECT --add-package`, `--update-package`, `--remove-package`, `--restore-packages` and `--packages` do this for build machines; the editor's
  Package Manager comes next.
* Not here: downloading a `.zip` from an address, and checking who made a package.

## D-404 Packages: a folder in the project (2026-12-30, TODO 7.2 a)

* **`Packages/<id>`** holds a `package.ayana` (what it is, its version, what it needs) and an `Assets` folder. The project can be copied, committed and built
  with nothing else to fetch.
* **Its files are assets like the others,** at `Packages/<id>/...`: the asset database is where the paths are told apart, so scenes, prefabs, scripts,
  sounds, materials and the packaged game know nothing of it. References are by Guid, as everywhere.
* **C# of all packages is compiled into the game's own assembly.** One build and one hot reload; the price is that two packages can't have
  a class of the same name in the same namespace.
* **What can't be used is left out with a reason,** and the rest of the project opens. An id is a safe folder's name on every system, checked before it's part of a path.
* If a project has files of its own in `Assets/Packages/<id>`, the package wins.
* **Not here yet:** where packages come from (a folder, a zip, a Git address) and the lock file, C++ in packages, and what they add to the editor.

## D-403 Dust Relay, and what it asked of the engine (2026-12-30, TODO 7.1 f)

* **One game, not a test scene:** cells to fetch, air that runs out, a friend who helps. Each needs another part of multiplayer: objects that come and go,
  values, messages, a camera of one's own, joining late, leaving with a cell on the back.
* **The desert explorer, lighter.** The owner's character is 57 MB in fifteen files, 50 of them pictures. `make_explorer.py` puts the pieces on their one
  skeleton, keeps each clip once and makes the pictures smaller: 7.4 MB. The pieces stay parts with their names, so gear can still be taken off. The other
  samples of the milestone use the same file.
* **`net.address()`** is new: a host has to tell the others what to type. It's the computer's address on its own network, a home's or an office's kind first,
  and never a tunnel's (a VPN's), where nobody in the room gets in. It asks the system, not a service on the internet.
* **`net.player_name` still knows who left,** or "Ben left" couldn't be said.
* **Standing still, two computers away.** A joined character that stood on the ground kept hopping by a few millimeters: the host's answer about a
  fall that was over pushed it up, which made the next difference. Now a fall that the host has ended is none to put right, and two
  characters on the ground less than 3 cm apart in height are at the same one. Before, a jump could be missed because the character was "in the air".
* **A script's second is its own.** The limit against endless loops counted the engine's time to read a model that a script asked for, which on a busy
  or slow computer stopped the explorer's script for good. Reading and importing files is left out of it now.
* Not in the sample: more than four players, and voice.

## D-402 Play with several players (2026-12-30, TODO 7.1 e)

* **The others are `ayana-player` windows,** not more games inside the editor: each has its own keyboard focus, scripts and memory, as on another
  computer. The editor is the host, so what the Hierarchy and the Inspector show is the true game.
* **The game is this computer's only:** it listens on 127.0.0.1, on a free port, with a password made for each Play. Nobody else can join, and the
  system's firewall has nothing to ask.
* **The scene as it's on screen.** With unsaved changes a copy goes to `Library/Players/unsaved.scene` for the others. The scene's file isn't touched.
* **Lag and loss are made in the editor, both ways,** so the sliders work while playing and the other windows need not know.
* The number of players isn't remembered when the editor closes: opening windows shouldn't come as a surprise the next day.
* The others make no sound, save in `Library/Players/<number>`, and close when the game ends, also if the editor crashes.

## D-401 Multiplayer for scripts (2026-12-30, TODO 7.1 d)

* **The same script everywhere.** A script on a player's object reads that player's input through the usual `input.*`, at the host as well. So a
  character made for one player moves right with several. Objects without a Network Object read this computer's.
* **`net` answers in a game for one too,** as its host: a game doesn't need two versions of its rules.
* **Input goes as what's held in each fixed step:** the project's actions, up to 12 keys, mouse buttons, the gamepad, and in 2D where the
  mouse is in the world. Pressed and released follow from it, so a press is one press on both computers. A script adds what else it
  moves by (`net.set_input`), the camera's direction above all: the host doesn't have that camera.
* **Values on the object, messages for moments.** A value (`net.set`) reaches also who joins later; a message doesn't. Values and messages
  are what events carry, no tables, the same in Lua, C# and C++.
* **A message arrives as the event `"net:" + name`.** So a player can't set off the game's own events at the host by naming them.
* **What only the host may do is an error elsewhere** when going on would leave the computers different (making a shared object, loading a scene), and
  nothing where the same script runs on both (`net.set`, `destroy`).
* **"net_ready" comes in each scene,** once it's shared: a scene's scripts are new, and make what each player has.
* **Loaded scenes keep their Guids,** so an object of the scene file is the same one everywhere. They used to get new ones when a script
  loaded them.
* **The session outlives a run of the scripts:** `game.restart()` starts again for everyone, and only Stop, Quit and `net.leave` leave.
* **`ayana-player --server`** is the headless player in real time, without an end. It says goodbye when it's stopped.
* **What it weighs:** every packaged game holds the network library, 1.8 MB of it OpenSSL. The player is now linked without code that nothing
  calls, which takes away more than half of what came: Meadow Dash is a 9.3 MB download and 23.0 MB on disk, The Lost Gate 14.4 and 34.8. Meadow Dash's
  download limit went from 9 to 10 MB. Two players, one without a network, would save 0.9 MB and be two things to test.
* ThreadSanitizer leaves out one function of GameNetworkingSockets (`AllocateNewRecvMessage`): it reads a count without its lock to turn a full queue
  away early, and checks again with it.
* **Not here yet:** the host judging a shot by what the player saw (D-400), and joining over the internet by a code.

## D-400 Movement: ahead of the host, and smooth (2026-12-30, TODO 7.1 c)

* **One's own character runs ahead.** Each fixed step has a number and an input. It moves this player's objects at once, and goes to the
  host with the last 7, so one that's lost comes with the next. The host runs the same scripts on the same input, one a step, and
  answers with where that ended.
* **Put right without running steps again.** The usual way goes back to the host's answer and replays every input since. Here that would
  run scripts several times a frame, with their timers and sounds. Instead the difference at the answered step is taken as still
  there now: 15% of it goes with each answer (half in 4 steps), a push in full, and from 3 units on it's put right at once.
  At 150 ms with 5% loss a running, jumping character was off by 0.2 units at most.
* **It asks one thing of scripts:** move in the fixed update, from the input only. Then both computers do the same.
* **Others are shown a moment late,** between two places that are known: 4 steps behind what the line allows, more when messages come
  unevenly. Their velocity and whether they're on the ground are worked out, for their animations. So one sees others about 0.2
  seconds ago at 150 ms. Who aims at them needs the host to judge fairly; that isn't here yet.
* **The host keeps two inputs in hand,** so they needn't be in time to the step. A late one is replaced by the one before, for a quarter of
  a second. More than needed only makes the player late, so spare ones go.
* **What physics pushes is the host's,** also when a player owns it: nobody else can tell what else pushes it. Predicted are
  characters, and what scripts move themselves.
* A character that another computer moves is `led`: physics leaves it where it's put, and others can still walk into it.

## D-399 Shared objects (2026-12-30, TODO 7.1 b)

* **Marked, not all of them.** An object is shared when it has a Network Object. Its place, whether it's on, its parent, its owner and
  the values scripts set on it always are (movement can be off); components and fields of them when they're listed by name
  (`SpriteRenderer.color`). The rest of the scene is each player's own, so scenery and effects cost nothing.
* **The host's copy is the true one.** After each step it compares what's shared with what it said last, and says the difference. The
  others apply it. Their copies are Kinematic: physics is the host's.
* **Two ways to send.** What must be right (made, changed, gone, and where something came to rest) surely arrives, in order. Where
  something is on its way may get lost: the next one is newer anyway. So nothing is ever left in the wrong place, and a lost packet
  doesn't hold up the rest.
* **The same Guid everywhere.** Objects of the scene file have it already; ones made while playing come from a prefab, with the
  host's Guid, and their parts' follow from it. So an object made in the game has to be a prefab to be shared.
* **Late joiners** load the host's scene, say so, and are told all of it. A change of scene is the same again.
* **Nothing received is trusted:** each value is checked as its type, asset paths can't leave the project, lengths can't be longer than
  the message, and the host can only set what this copy of the object shares too. Who sends anything else is left. A test plays real
  messages with bytes changed.
* **Not shared:** adding and removing components, names, tags and layers.

## D-398 Multiplayer's connection (2026-12-30, TODO 7.1 a)

* **GameNetworkingSockets v1.6.1** (BSD-3-Clause, chosen by the project owner): encrypted connections over UDP, with messages that
  surely arrive and ones that may be lost. Its types stay in `engine/net/src/Transport.cpp`; everything else sees `net::Session`.
* **One host, and players joined to it.** Players don't connect to each other. The host is a player too, or a server where nobody
  plays. The default is port 7777 and at most 8 players. An address or name is typed in; finding a way through home routers needs a
  service to meet at, so that part of the library is left out.
* **It costs nothing until it's used.** The library, its thread and its port start with the first session and stop with the last.
* **Everything received is untrusted.** A greeting comes first (the game, its version, a password), within 5 seconds, from at most 16
  strangers at a time. Every read is checked against what's left. Who sends what a game of Ayana wouldn't is disconnected.
* **Encrypted, but nobody proves who they are.** Listening in doesn't work; standing in between does, as with any typed address
  without certificates. A password keeps strangers out, not such an attacker, and the manual has to say so.
* **What's sure is never dropped in silence.** Who is 2 MB behind is disconnected, with that as the reason. A goodbye is a message
  that's confirmed, for which leaving waits up to a quarter of a second.
* **Built here, from archives:** protobuf's small runtime (a two-line patch lets the library use it), the parts of Abseil it needs, and
  on macOS and Linux OpenSSL's libcrypto without what isn't used, which needs perl and make. Windows uses its own encryption (BCrypt).
  protoc is fetched ready-made and never ships. `AYANA_NETWORK=OFF` leaves all of it out.

## D-397 First Steps (2026-12-29)

* **A card in the Scene view's corner, not a tour.** Five things to do: look around, select, move, play, save. Each is ticked off by
  doing it, in any order; the next one shows how. Nothing is dimmed or blocked, and it closes at any time.
* **Once, by itself:** when there are no settings yet, so whoever already uses the editor never sees it. The settings remember how
  far it is; Help > First Steps brings it back from the start. Scripted runs and pictures don't get it.

## D-396 Every component says what it's for (2026-12-29)

* **A sentence or two, for someone new:** what it does, and what else the object needs. It's the component's `Tooltip` in the
  engine's headers, next to its fields' own, so it can't drift far from them, and a test asks every component that can be added for one.
* **A quiet "?" in its header, beside the menu,** shows it, and so does its row in Add Component, where one is chosen.
  No link to the manual yet: it isn't on the web.

## D-395 Panels have the corners of what's in them (2026-12-29)

* **2 px, at the owner's request,** as buttons, fields, cards and tabs. They had 6 px, and their round corners met square ones a
  few points away. Panels in windows inside the editor are the same. Dialogs keep 6 px and menus 10.

## D-394 A quieter start (2026-12-29)

* **A scene opens with nothing selected.** It was the first mesh, for the demo cube of the first milestone: usually the ground, with
  its arrows in the middle of the view.
* **Names too long for the Hierarchy** end with "…", and show whole under the pointer. They were cut through a letter.
* The renderer's note that it made room for more meshes is a debug message: the status bar doesn't show those, and the Console
  hides them behind a button of their own.

## D-393 The Scene view shows only the selection's colliders at first (2026-12-29)

* In a scene with hundreds of colliders the outlines hid what's being made. **Show > All Colliders** (was Colliders) brings them
  back. The setting has a new name (`show_all_colliders`), so everyone starts with it off.

## D-392 A value that isn't the default says so, and can be put back (2026-12-29)

* **The label is brighter,** and a reset button shows at its end while the mouse is on the row. Reset was only in the menu of a
  right click on the label (D-315), which nothing hinted at. A button always there would be on most rows: most objects have been
  moved. A material's settings in a Mesh Renderer have the button and the menu too.
* The accent bar still means something else: that a prefab's copy, or a script's property, has a value of its own.

## D-391 Fields show when the selected objects differ (2026-12-29)

* **"—" in place of the value,** for each axis of a vector by itself. It was the first object's value, as if they all had it.
* Whatever is typed or picked goes to all of them, also when it's what the first object has already. So does a reset. Only the
  axes that were touched are given to the others.
* Lists, and settings with parts of their own, show the first object's with a note that they differ: an edit gives them all of it.
* **Mesh Renderers** changed only the first object, though the Inspector said "edits apply to all of them". Now they do.

## D-390 The eye and the lock for the scene's objects (2026-12-29)

* **In the Hierarchy, as in UI Elements (D-128):** on the row under the mouse, and always where one is set. On one of several
  selected objects, they're for all of them. Also in the row's menu; Show All in Scene and Unlock All are in the panel's.
* **The eye** hides an object, and what's under it, from the Scene view only: it isn't drawn, picked, outlined or snapped to. The Game
  view, playing and the shipped game don't know about it.
* **A locked object** isn't picked, moved or painted on in the Scene view, dragged in the Hierarchy or edited in the Inspector.
  It can still be selected in the Hierarchy, and deleted. Select All leaves out what's hidden or locked.
* **The same component** as for UI elements (`UiEditorFlags`), so it's saved with the scene, undoes, and is on what has it set only.
  The name stayed, since scene files say it. Prefabs don't take an object's eye and lock with them: they're about one scene.

## D-389 The editor starts in the Scene view, in a window as large as the screen (2026-12-29)

* **A project opens with the Scene view,** whatever tab showed last. The other areas keep the tabs they had. A project opened from the Hub started in the UI Designer: D-156's guards counted the app's frames, and the Hub had used them up before
  the first panel was drawn. They count the frames that panels are drawn in now. Someone who chose the **UI** layout as theirs keeps it.
* **Quitting with the UI Designer showing** brings the layout from before back first, as Fullscreen Panel and Focus Mode do. Its panels were saved as the layout's otherwise.
* **The areas beside the viewport keep their size** between the Scene view and the UI Designer (D-113): each workspace had its own, so the left one jumped. A layout is also rebuilt to the point now: it forgot the splitters' width, and lost
  two points at each switch.
* **The window starts as large as the screen allows** beside the menu bar and the Dock or taskbar, and isn't maximized: it can be moved and resized at once. The Hub and the splash keep their sizes. Coming back from the Hub, the editor has the
  size it had.
* `editor_quit_layout` tries all of it but the window's size, which depends on the screen.

## D-388 Vulkan's multisampled depth is resolved by our shader too (2026-12-29)

* **A shader takes one depth out of each pixel's four,** the first or the furthest, on Vulkan as on Direct3D 12 (`engine/rhi/shaders/depth_resolve.slang`). Metal's own resolve stays.
* **Why:** on an Intel UHD (Gen11, driver 31.0.101.2145, Windows 11) debug lines vanished and occlusion hid what was in view, on Vulkan with smooth edges only. Direct3D 12 was right on the same GPU, and there the shader did it. Our barriers
  already wait for everything, so the driver's depth resolve is the likely cause; that isn't proved.
* **For every GPU, not only that one:** one way to do it, tried by the tests on each system. It also works on drivers without a "furthest" resolve, such as Linux's software one, so `DeviceInfo::resolvesFurthest` is gone and occlusion culling works there
  with smooth edges. The price is that the four depths are kept until they've been read, a little more work for the GPU.

## D-387 The Windows editor ships with Microsoft's shader compiler (2026-12-28)

* **`dxcompiler.dll` and `dxil.dll` are installed beside `slangc`,** so an editor on any Windows PC compiles a project's own shaders for Direct3D 12 and packages them. Before, that needed the Windows SDK. They add about 25 MB. A game has
  neither: its shaders are compiled already.
* **From Microsoft's release on GitHub, pinned** in `cmake/Dependencies.cmake` as Slang is, not from the SDK that happens to be on the PC. The engine's shaders are made with the same one, so every build gives the same code.
* **Its licenses.** Microsoft's notes for the release put both files under the LLVM (NCSA) license, which is permissive. The release also carries Microsoft's own terms, without saying what they're for; the project owner agreed to ship both files.
  All its texts are in `licenses/` and THIRD_PARTY_NOTICES.md. Those terms ask that whoever gets the files agrees to terms that protect Microsoft as much, so an editor for the public needs an agreement of its own that does: settle that with Ayana's license.

## D-386 Crowds are ordinary objects, made quick enough (2026-12-28)

* **No crowd component, and no second kind of character.** Each of a thousand is an object like any other: with a script, its own speed and color, and an animator, so a game can turn anyone in the crowd into someone who matters. Characters
  were already posed on the graphics card and drawn many at a time; what held crowds back was elsewhere, and measured before it was changed.
* **Any number of walkers.** Detour's crowd has a fixed size, so a full one moves to one four times as large, with everybody's place, speed and way (it was 256 for good). A way that's found when `walk_to` is called is used at once, rather than
  found again by Detour a few at a time.
* **Above 300 walkers, each tries fewer ways round the others.** In a test of 380 that walk through each other's lines, as many arrive and fewer brush, in three quarters of the time.
* **Held up near its goal, a walker settles for a place nearby,** further off the longer it takes: a row of others who have arrived may leave no gap.
* **Characters are posed on several threads,** except those whose animation moves them, that place their feet or that scripts aim, as these ask the scene and physics.
* **Names for copies in one pass.** `scene.spawn` looked for a free number by comparing each number with every sibling: 1,400 copies took over a second, and 6,000 take a quarter of one now.
* **Start Anywhere** in Animator 3D, as a crowd in step looks like an army.
* **Measured** on an Apple M5 at 2560 x 1440 with the explorer (17 joints, 1,426 triangles): 1,000 walkers at 120 pictures a second, which is that display's limit (2.4 ms of steering, 0.5 ms of animation, 9 ms on the graphics card), and 3,000 at 80.
* **Not done:** characters as flat pictures far away, crowds that flow by a field instead of each finding a way, and spreading steering over threads.

## D-385 Reflections traced by the graphics card (2026-12-28)

* **Reflections first, not shadows.** Shadow maps already look right in most scenes. What's missing from a reflection when it isn't on the screen can't be had any other way than by a probe, which is one place's view and has to be placed
  by hand. `tracedReflections` in Post Processing 3D turns it on; it's off in new scenes.
* **Rays are asked for inside the ordinary mesh shader** (ray queries), not in a pipeline or a pass of their own. The surface is at hand there with its normal map, clear coat, decals and rain, and see-through surfaces mirror too. The shader is
  built a second time with rays (`mesh_pbr_rays.slang`, `mesh_rich_rays.slang`), since a device without them can't even load it, and only surfaces smooth enough to mirror something use it: its mere presence costs time.
* **What a surface mirrors, in this order:** the screen where it surely shows it, which is exact and free of the limits below; then rays; and probes only where rays fade out (roughness 0.35 to 0.6). A ray that meets nothing sees the sky.
* **Edges are smoothed over time, not by four samples a pixel, while rays are on.** Apple's chips run a shader that can trace for every sample: Atrium took 158 ms a frame that way, and 26 this way. It also lets rough surfaces do with two rays a
  frame in place of four.
* **One scene for all views,** with everything that's in the world, also what's outside the picture. A mesh's own structure is built once. Animated bodies and cloth get theirs again in each frame, from triangles that a compute shader poses.
  Limits: 400,000 such triangles a frame, nearest first, and 4 million in all; meshes above 200,000 triangles use a simpler level.
* **A hit is lit as the picture is:** the sun with a shadow ray, up to 96 lamps, global illumination, glow and fog. Its colors come from copies of the project's pictures, 256 pixels wide, in one array. What it mirrors in turn comes from probes or bounced light: one bounce of rays.
* **Not in it:** foliage, hair, particles, plain sprites, and the project's own shaders, which are seen as a plain surface in their picture's average color. See-through things are left out as well.
* **Where the card can't trace,** the same setting turns on the reflections from the screen, so a scene is made once. That's so on older cards, on Vulkan on a Mac (MoltenVK has no ray queries) and, for now, on Direct3D 12.
* **Tested** on an Apple M5 with Metal, and on Linux with a software Vulkan driver and the validation layer. No Vulkan graphics card has run it yet. DLSS isn't used: its license needs the owner's word.
* **What it costs a game:** 0.8 MB of the download on a Mac (Meadow Dash 7.9 to 8.7 MB, still within its limit of 9) and 1.4 MB on disk. The first build cost 1.9 and 4.7:
  it held the ray shaders for Vulkan too, which can't trace on a Mac, and every vertex shader a second time. They're now built only for the API that can trace on the system, with only
  their fragment shaders. The limits on disk went up, 21 to 24 MB and The Lost Gate's 34 to 37; those of the download stay.

## D-384 Games build themselves with one command, on this computer or on GitHub's (2026-12-28)

* **`ayana-build` does the whole job:** `--version`, `--zip`, `--check SECONDS` (plays the finished game without a window and fails when anything was logged as an error) and `--report FILE` (what was made, as JSON). A build
  machine then needs no script of its own, and the same command works on the developer's computer.
* **`--setup-ci github` writes a workflow, once, for the project's owner to read and change.** It never replaces one. It builds for macOS, Windows and Linux, on a tag (`v1.2` becomes the version) or on demand, and keeps each .zip.
  It builds Ayana from source the first time and keeps the result: there are no downloads of Ayana yet. That relies on the repository being public; when that changes, the workflow has to fetch a release instead.
* **The .zip is written by our own code.** The systems' tools differ, Windows' forgets which files are programs, and a build shouldn't need one more program. Files over 4 GB in all aren't supported.
* **A program with letters outside ASCII in its name is called `Game` inside a macOS app.** codesign sealed "É" written in one way and looked for it in the other, so such games had a broken signature. Players see the name in Info.plist.
* **Every Ayana program on Windows has a manifest that makes its code page UTF-8** (Windows 10 version 1903 and later). A game named "It's É" was written there as
  "It's Ã‰": its name is UTF-8, and a path made from it was read in the system's old code page. The manifest settles that for all paths at once, saves and projects included.
* **Not done:** other services than GitHub, signing with a certificate (TODO 5.2), and uploading to stores.

## D-383 Analytics belong to the game's maker and need the player's yes (2026-12-28)

* **Events go to an address of the maker's own,** set in Project Settings > Game. Ayana has no server and sees nothing. The format is one JSON object in a POST, documented, so a few lines on any server receive it.
* **Nothing is kept or sent before the player says yes.** `analytics.should_ask()` says when to ask, the game asks in its own words, and `analytics.set_consent` keeps the answer. A no later forgets the player's number and what
  wasn't sent. There's no setting that turns consent off: it's the law for many players, and right for the others.
* **Only what scripts report is sent,** with the game's name and version, the system, the time, and a random number for the player made when they agree. No hardware, address, name or language, and no events of Ayana's own.
* **It never gets in the game's way.** Events wait in a list of at most 1,000, go out each 30 seconds or when 50 wait, and are kept for the next time when there's no connection or the game ends. After failures it waits longer
  each time. A server that says that a request is wrong isn't sent the same one again.
* **The editor and playtests only log events,** so a day of testing isn't in the numbers. `ayana-player --send-analytics` sends from a project, to try a server out.
* **The HTTP client moved from the editor to `engine/http`,** and with it into games. On Linux it loads libcurl when the first request is made, so that a game doesn't need it to start. Assist, its providers and keys stay in the editor (D-043).
* **Only https,** except to this computer.
* **Not done:** a page that shows the numbers, crash reports by the same way, and pictures or files with an event.

## D-382 Accessibility is the engine's work, not each game's (2026-12-28)

* **Settings that work on any game,** set from scripts and drawn by the engine: larger text, larger interface, color filters, captions and less motion. A game offers them in its menu with one line for each.
* **Text grows only as far as its box lets it,** and larger text never ends up smaller than it was designed. So no layout breaks, and a designer who leaves room gets larger text. Text fields keep their size.
* **The color filter works on the finished picture,** interface included. It moves the differences that a person can't see into colors that they can (daltonization, with the simulation of Machado and others, 2009), by an amount
  the player chooses. Being one matrix, it costs nearly nothing, and nothing at all when it's off.
* **The editor shows the game through other eyes:** View > Show > Game View Seen With. Finding out that two things look alike is worth more than any filter. A note in the Game view says so.
* **Captions come from the sounds.** An Audio Source has a Caption, a text or the key of one, shown when it plays near enough to hear. Scripts add speech with a speaker's name. At most three show, for as long as they take to read,
  and they're kept while captions are off, so turning them on shows the current ones.
* **Less motion** stops camera shake, and interface animations only fade. Scripts can ask, for what they move themselves.
* **The settings aren't saved by the engine,** as display settings aren't (D-191): a game keeps them with its own.
* **Not done:** screen readers, high contrast modes, captions' own fonts and places, and arrows that say where a sound comes from.

## D-381 Direct3D 12 on Windows, beside Vulkan (2026-12-28)

* **A third backend behind the same interface.** Everything is drawn by the same code and the same Slang shaders, and the GPU tests that Metal and Vulkan pass run on it too. Where Direct3D differs, the backend hides it:
  first instance and first vertex (which Direct3D doesn't tell a shader) come from a buffer that counts, multisampled depth is resolved by a shader, rows of pixels are padded through a buffer in between.
* **Vulkan stays the default on Windows,** because it has been tried on real machines. Direct3D 12 is chosen by `--rhi d3d12`, `AYANA_RHI` or Preferences, and is used by itself when Vulkan can't start: a PC with an old driver then still works.
  A backend named by the user is never swapped for another.
* **Buffers are root descriptors, textures and samplers are tables.** Our dynamic offsets are then just addresses. Two big descriptor heaps last the whole run, and equal sampler tables are shared, since only 2048 samplers fit.
* **Registers are counted, not reflected,** as on Metal (ARCHITECTURE.md). A layout therefore says which buffers a shader writes (`DescriptorBinding::writes`).
* **DXIL is made by Microsoft's DXC,** when the engine is built and when the editor compiles a project's shader. Where it comes from: D-387.
* **One pack per module.** DXIL has a container for each entry point where SPIR-V and Metal have a module, so `cmake/PackDxil.cmake` puts them in one block with a table of names.
* **D3D12 Memory Allocator** (MIT) hands out memory, as VMA does for Vulkan.
* **CI runs the GPU tests on WARP,** Windows' software adapter, so a change that breaks the backend is seen. Before this, no GPU test ran on Windows in CI.
* **Consoles:** nothing of theirs is here (D-001). What this adds for them is an interface that three different APIs fit, and shaders in a third format.
* **Not done:** render passes and bindless of newer Direct3D, HDR displays, several GPUs, and WebGPU.

## D-380 Levels are made as a grid of characters, then laid onto a Tilemap (2026-12-27)

* **A plan is separate from the tiles.** `levels.start` makes a grid of marks, one character each, that rooms, caves, noise and rules write into. `lay_tiles`, `lay_terrain` and `lay_area` then put each mark onto a Tilemap,
  so a generator doesn't depend on a tileset, and terrains fit their edges once, at the end.
* **Marks are characters** because a level can then be printed, a room can be drawn by hand in a script (`levels.write`), and a rule is two small pictures: `levels.replace("d", "#,#/?.?", "#+#/???")` puts doors where corridors
  meet rooms. Only `#` and the space are solid; what the others mean is up to the game.
* **Rules are rewriting, not constraints.** Wave function collapse can fail and is hard to steer; rules like these are quick, never fail, and do what they say. They're enough for doors, wall tiles, pools and treasure.
* **The same seed is the same level on every platform and in every language.** Everything that decides is in whole numbers, noise too, with a random number generator of our own: the ones of Lua, C# and C++ differ. A test compares a
  level with one made on another machine. Another version of Ayana may make other levels from a seed.
* **Every room can be reached,** by the shortest corridors that join them all, and `levels.connect` does the same for caves.
* **Plans have names, as made textures do** (D-375), and are gone when the game stops. At most 64 of a million cells.
* **Not done:** a generator in the editor, wave function collapse, levels in 3D, and making a level over several frames (1024 x 1024 cells take a moment).

## D-379 One component for shapes and paths, sharp at any size (2026-12-27)

* **Shape 2D is a rectangle, an ellipse, a star or a path,** filled with a color or a repeating texture, with an outline and a glow. One component and not one for each: they share all but their size, and a kind can be changed
  later. Spline terrain is a path with a texture inside, strips of pictures on its edges (grass on what faces up) and a collider.
* **The first three are formulas in the shader** (signed distance functions). Each pixel works out how far it is from the edge, so they're smooth at any zoom, cost two records each, and are drawn together.
  An ellipse's distance is an approximation, which shows only in wide outlines and glows of very flat ones.
* **A path is cut into triangles on the CPU,** as finely as the view needs, in steps of twice as fine, and again only when it changes or the camera comes much closer. At most 2048 points.
* **A point is a corner, smooth or free.** A smooth one gets its curve from the points next to it, so most paths need no handles. A point added on the line keeps the path's form.
* **A collider of the shape Outline follows the object's Shape 2D,** during Play too, so ground is drawn once. What stays in place gets one smooth edge, as tiles do, so nothing catches where its pieces meet. A round shape is a real
  circle, which rolls. A shape without an inside is solid along its line. Shadow casters use the same edge.
* **Scripts measure along a path in world units:** `path_length`, `path_position`, `path_direction` and `path_nearest`, for platforms, enemies and cameras on rails. They work on every kind of shape. Its points can be read, moved, added and removed.
* **A packaged 3D game may take 34 MB on disk,** 32 before (D-276): the features of Milestone 6 brought The Lost Gate to 32.1. Its download, 13 MB, stays under its limit of 15.
* **Not done:** holes in a path, one path cut out of another, width that changes along a line, strips with corner pieces, gradients, and a path as an object's parent (moving along one is two lines of script).

## D-378 Bones that reach, and characters from Spine without Spine's runtime (2026-12-27)

* **A Sprite Skin has a list of reaches:** a bone, the object it reaches for (or another of its bones), how many bones bend, to which side, and how much. They come after the clips and the scripts' turns, in their order.
  One bone points at the target, two are worked out exactly, and more curl towards it (FABRIK). They're worked out where things are in the world, so a sprite that's mirrored, turned or scaled unevenly
  reaches the same place. In the editor the pose follows as the target is moved.
* **`reach_for`, `look_toward` and `joint_position` work on both kinds of character,** 3D's and Sprite Skins. No new functions to learn.
* **Spine files are read by our own code, written from the documented formats** (JSON export and atlas, versions 3.8 to 4.2). Spine's runtime has a licence of its own that asks each of its users for a Spine
  licence, so it's not one we could add (D-003); nothing of it is used. Making characters still needs Spine.
* **The file is the asset,** as with maps (D-376): the `.json` is a prefab, `hero.json#run` is a clip, and the file itself is an animator with a state for each animation. Exporting again updates open scenes and running
  games. Ayana never writes to it. The Animator panel starts an animator of the project's own from it, for parameters and transitions.
* **Constraints are worked out when the clip is made,** 60 times a second, and each bone's place is kept. Playing it is then the same for every character, and the one part that's hard to get right (IK, transform and path
  constraints, and the ways a bone can take on its parent's turn and size) isn't run in the game's loop. The price is memory for long clips.
* **One mesh with parts:** a Sprite Skin can have slots, and parts for them by outfit. `outfit` names one or several outfits. A character made in Ayana has none and works as before.
* **`once` works for 2D states too:** the clip stays at its end even if it says that it loops. Spine's animations don't say whether they do.
* **Not done:** clipping, physics constraints, sequences of pictures (the first shows), two-color tints, the blends Multiply and Screen, pictures on a second atlas page, the binary `.skel` export, and Spine characters in
  the 3D view. What a file has of these is said in the Console.

## D-377 One type knows the shape of a tilemap's cells (2026-12-27)

* **`TileGrid`** says where a cell is, which cell is at a point, which ones touch, how far apart two are, and what's drawn first, for square, isometric and hexagonal cells (a point or a side on
  top). Drawing, the outline for physics, shadows, pathfinding, scripts and the editor's tools ask it, so there's one place for each formula. Layers, chunks and files are as they were.
* **A cell is 1 unit wide,** with a height of its own; the object's scale does the rest. Scripts that use `cell_at` and `cell_center` work on every grid without a change.
* **An isometric grid is a slanted square one:** x goes down to the right, y up to the right, as in Tiled. Its outlines and merged shapes are the square ones, slanted. Hexagons are kept in
  rows (or columns) with every second one moved, which a tile layer already stores well.
* **Cells are drawn line by line from the farthest,** so tall tiles cover those behind. Square ones too: before, a tall tile was covered by the one above it. A layer sorted by Y sorts a square tile by its bottom
  edge as before, and the others by the middle of their cell.
* **New in scripts:** `cell_distance` and `cell_neighbor`. Which cells touch in a grid of moved rows is easy to get wrong.
* **Tiled's isometric, staggered and hexagonal maps** become these grids. Staggered is isometric with other numbers for its cells.
* **Not done:** terrains that fit the edges of hexagons, tiles turned by 60 degrees, blocks of tiles that keep their shape on hexagons when moved by an odd number of rows, and heights (a cell above another).

## D-376 A map from LDtk or Tiled is a prefab, read as it is (2026-12-27)

* **The map file is the asset.** `.ldtk`, `.tmx` and `.tmj` are read straight into a prefab: nothing is converted, there's no second file to fall behind, and saving the map updates open
  scenes as saving a prefab does, also when only a tileset, template or separate level file was saved. Objects get their ids from the map's own, so an instance's changes stay on
  the right object. Ayana never writes to a map: Apply is off, and opening one opens the program it was made with.
* **Two small readers for JSON and XML,** in `engine/assets/src/MapFile.cpp`. The JSON library is the editor's alone (D-043), and packaged games read maps too. They're tried with thousands of
  damaged files, as maps come from other people.
* **Mirrored and turned tiles are flags in the tile's number,** as Tiled does it: a cell stays one number, and scripts and terrains see the plain tile. Layers got an opacity, gaps in the
  tileset's picture, and tiles larger than a cell.
* **Solid by name.** Neither program has one way to say that a tile is solid. A layer named Collision, Collisions, Solid or Walls is; the names are a setting of the map. IntGrid values with such a name
  decide for their layer, so a layer of walls and ladders isn't solid throughout. In Tiled, a `collision` property and the tiles' own shapes work too.
* **Objects become prefabs by their class:** a point of the class `Coin` is the project's `Coin.prefab`, and its properties go to that prefab's scripts. Without such a prefab, an object is a
  trigger with its shape, and its class as its tag.
* **Not done:** Zstandard, a tileset's see-through color, collision shapes of mirrored tiles, line objects, object pictures from sheets with gaps, and properties
  of objects that have no prefab.

## D-375 Scripts read data files, and draw textures by name (2026-12-27)

* **`assets.read_text(path)`** gives a data file's text. `.json`, `.csv`, `.tsv`, `.txt`, `.xml`, `.toml` and `.yaml` are a type of asset now (Data), so packaged games have them; files of a
  type that Ayana doesn't know still stay out. Only these can be read: another file could be missing in the packaged game, or not be there as it was. Each language has its own reader for
  JSON (Lua's `json.decode`, C#'s `System.Text.Json`), so there's none in the script API.
* **A made texture has a name, not a handle.** `texture.create("map", 48, 16)` gives `"made:map"`, which goes where a file's path does: a sprite, a UI image, particles. No component and
  none of the drawing changed; `TextureCache::get` answers for both. `made:` can't be a file's path.
* **Scripts change pixels in memory; the picture is uploaded once a frame,** whole, and only if it changed. A whole picture is simpler than parts of one, and enough for what this is for
  (minimaps, fog of war, drawing). At most 2048 pixels a side and 256 textures, so a script that makes one each frame gets an error, not a full memory.
* **They go when the game stops,** and stay when it loads another scene. They aren't packed into pages with other small textures.
* **Not done:** writing many pixels from a list in one call, models' materials, and a camera that draws into a texture.

## D-374 A material graph is kept in the shader it writes (2026-12-27)

* **One file.** A graph's `.shader` file has the code on top, as someone would write it (D-354), and the graph under it as `//#` comments. The compiler, materials, packaging, Git and
  whoever reads the project see an ordinary shader; nothing in the engine or a game knows of graphs. A graph file of its own would have needed a hidden shader made from it,
  which our rules don't allow (no hidden code), and support in each of those places.
* **The code is the graph's, until someone changes it.** The file holds a hash of the code. When that no longer fits, the panel says so and asks which to keep: the code without a graph, or
  the graph. It never writes over either by itself. A graph from a newer Ayana, or with lines it can't read, is shown and not changed.
* **69 nodes** (`editor/app/ShaderGraph.cpp`), a table of names, pins and a line of Slang each, so another is one line. A test compiles each of them for sprites and meshes, connected and not.
  Numbers widen and narrow by themselves; a circle isn't possible. Code is a node for the line that no other says.
* **`NodeCanvas` knows nothing about shaders:** it draws boxes and wires and says what the mouse did. Flow (4.5) can use it. Dear ImGui's node editor libraries were considered: the canvas is
  250 lines here, and it looks and works as the Animator's graph does.
* **Each edit writes the file as one undo step** and compiles in the background, a few tenths of a second on the M5. Until then the last version draws. A number that's dragged shows once it's let go.
* **Smooth Step and Change Range have their own formula,** as Slang's `smoothstep` isn't defined when it goes from a larger number to a smaller one.
* **Not done:** groups and comments on the canvas, graphs inside graphs, a preview on each node, the `light()` function, and turning code into a graph.

## D-373 The third-party notices are complete, and a script writes them (2026-12-27, the owner's request)

* **THIRD_PARTY_NOTICES.md has the license texts now,** not only names and links: most of the licenses ask for the text itself to go with a program.
  It says nothing of Ayana's own license, so it stays right whatever that is.
* **Missing before:** JSON for Modern C++; the code by others inside SDL and Luau; Dear ImGui's fonts; and .NET, which was listed as not
  redistributed although each game with C# has its runtime compiled in. Of HIDAPI's three licenses, the BSD one is chosen.
* **.NET's own notices are a file beside it** (`licenses/dotnet-third-party-notices.txt`, 97 KB), which only games with C# get. The installed editor now has the
  notices of what's inside Slang too.
* **`tools/licenses/make_notices.py` writes it** from the libraries' own files in the package cache, and a test compares its list with
  `cmake/Dependencies.cmake`: a library that's added or updated without its notice fails. Code by others inside a library is found by hand.
* .NET's two files are copies from the 11.0.1 runtime package: copy them again when `global.json` moves to another version.

## D-372 FEATURES.md lists every feature, built or not (2026-12-27, the owner's request)

* **What the engine has was told in five places:** the README, TODO.md, the roadmap, the audit and the plans, some of them months old. FEATURES.md is
  the one list now: what works, what each feature still lacks, and what is still to be built.
* **TODO.md's open tasks moved there,** word for word but for what had changed since. It keeps the milestones: how each task was planned and checked. The
  alternative, everything in TODO.md, would hide a hundred features among a hundred finished tasks.
* **Gaps come from the "Not done" lines here,** and the older ones were looked up in the code first: some had been closed since. A feature's row and its
  gaps change in the commit that changes the feature.
* **Five things to build had no task before:** the code editor (M3-B2), iOS and Android, live preview on a device, live collaborative editing, and files and
  textures from scripts. Their sizes are first guesses.

## D-371 Metal shaders are compiled when the engine is built (2026-12-23)

* **A first launch was slower with every shader added,** as the system compiled their source then (D-370). ayana_add_shaders now embeds compiled Metal libraries. Meadow Dash's first
  launch, with nothing cached, takes 1.6 s on the M5: it was 2.9 s, and 2.3 s before Milestone 5. Later launches are the same.
* **It costs 0.9 MB of a game's download,** 6.6 to 7.5 MB for Meadow Dash. Its limit is 9 MB now, and The Lost Gate's 15 (12.6): about 20% over, as D-276 says.
* **It needs Apple's Metal Toolchain,** which Xcode no longer includes: `xcodebuild -downloadComponent MetalToolchain`. Configuring looks for it. Without it the source is embedded as
  before, and says so. `AYANA_METAL_LIBRARIES` chooses by hand.
* **Shaders reloaded live in the editor, and a project's own, stay source.** The Metal device tells which it has from the code's first bytes.
* **Still to gain:** 104 pipelines are made at startup (0.9 s of a first launch), also those that a game doesn't use.

## D-370 Startup limits, and what Milestone 5 cost (2026-12-23, TODO 4.9)

* **First launch: 7.5 s for Meadow Dash and 10.5 s for The Lost Gate** (were 5 and 8). The rule is still D-276's, about twice what CI's macOS machine takes: the middle of 33 runs
  is 3.7 and 5.2 s. The machines vary a lot, from 2.8 to 6.1 s and from 3.8 to 8.6 s.
* **Part of it is real.** With nothing cached, Meadow Dash's first launch takes 2.9 s on the M5, and took 2.2 s before Milestone 5. Later launches are the same, 0.28 s. Every shader
  (112, 1.3 s) and pipeline (104, 0.9 s) is compiled when the renderer starts, also those that the game never uses. The higher limit doesn't excuse that: it's to be made faster.
* **A first launch isn't measured a second time.** Packaging the same game again doesn't give another: macOS remembers the program and its shaders, so it would always pass. To compare
  builds, give every copy its own bundle identifier and sign it again.
* **Later launches keep their limits,** and are measured again after 20 s when they're over: a game that did get slower is over both times.

## D-369 Weather and time of day (2026-12-23, TODO 5.18)

* **One component, Weather and Time,** with an hour and a kind of weather: Clear, Cloudy, Overcast, Fog, Rain, Storm or Snow. It changes what the scene set, for the picture only:
  the Directional Light, Sky and Fog and the plants' wind keep their own values. At noon in clear weather everything is as the scene has it, so a scene is lit first and gets its weather later.
* **The sun goes round** from its rise at 6 to its set at 18, as high as Noon Height. At night the same light is the moon's, from the other side. They change places when neither
  shines, so there's one light with shadows at any time. The night sky has stars.
* **In a game, new weather comes slowly,** from wherever the last had got to. The ground soaks, dries, turns white and melts at its own pace. In the editor it's shown as set, all of it at once.
* **Scripts set the fields and read others:** Daylight, Raining, Snowing, Wetness, Whiteness and Flash. No events and no sounds of its own: a script lights the lamps, and lets thunder follow a flash.
* **What's under a roof stays dry.** One more layer of the sun's shadow maps holds the depths of 96 by 96 units around the camera, seen from straight above. Rain, splashes, wetness and snow ask it. What casts
  no shadow is no roof.
* **Rain and snow aren't particles** (the plan said 3D particles, D-287). Each drop's place in a box around the camera is worked out in the vertex shader from its number and from how far all have fallen. So there's nothing to
  simulate or keep, they're there at once when the camera jumps, and the box can't run empty.
* **Wet and white surfaces are in `mesh_pbr`,** before the lighting: water darkens what's rough, smooths it, and stands in puddles on what's level, with rings where drops land; snow lies on what faces up. So it works
  for every material, a project's own shaders and the Terrain too, and nothing has to be set up. Animated characters and objects whose Takes Decals is off have none of it.
* **Measured** (Apple M5, 1920 x 1080): 0.35 ms of the GPU in the worst storm; nothing when it's clear and dry.
* Not done: weather in 2D scenes (particles do it, D-139), rain on windows and on the camera, drops lit by lamps, tracks in the snow, snow with a thickness, a wind that also moves Cloth and Hair, reflection probes
  that follow the time of day by themselves (Keep Up to Date does), clouds that cast shadows, and the real sun of a place and a date.

## D-368 Foliage (2026-12-23, TODO 5.17)

* **A Foliage sits beside a Terrain** and has up to four kinds of plants, as many as the ground has layers. Each is a shape made by the engine (a tuft of grass or a flower, no files
  needed) or a model. It isn't a Scatter (D-296): that makes objects with colliders and scripts, for trees and rocks; these are only to look at.
* **Where they stand isn't stored, it's worked out:** from the seed, the layer each kind grows on, how steep the ground is, and the brush. The `.terrain` file keeps one more byte a
  point for each kind (128: as the layer says, 0: none, 255: as many as can be), and only once a brush was used. So plants follow when the ground is raised or painted, and a chunk that didn't change isn't grown again.
* **Culled in compute, drawn indirectly.** All plants lie in one buffer of 32 bytes each. For the view and for each of the sun's shadow maps, a compute pass counts those in sight by kind and
  level, and writes the draws. The processor's work doesn't grow with their number.
* **Far away, some go rather than all shrink:** from two thirds of a kind's Distance, plants leave one after another, each at a distance of its own, and it shrinks just before it's gone, so nothing pops.
* **The wind is in the vertex shader:** gusts that travel over the ground with it, a flutter of each plant's own, more towards the tip. Plants keep their length as they bend. Motion vectors know last frame's wind. How far the gusts
  have come is added up frame by frame, so a script can change the wind at any time without a jump.
* **They bend away from characters and moving bodies** with a Collider 3D, the 16 nearest to the camera; nothing has to be set up. They stand up again at once: no trails are kept.
* **The same materials and light** as every other mesh (`vsPlant` in `mesh_pbr`, `mesh_shadow` and `mesh_motion`), so lamps, fog, ambient occlusion and decals work. Normals of the engine's shapes point mostly
  up, so that a meadow is lit as the ground is and doesn't glitter.
* **At most a million** on one ground. More are thinned out evenly, and the log says so.
* **Games are smaller again:** the release player no longer holds the names of its private functions, 3 MB that only a debugger read. It had come close to the size limits of D-276.
* **Shadows are off by default:** they cost about half as much again.
* **Measured** (Apple M5, 1920 x 1080): 120,000 plants, 67,000 of them in view, take 1.6 ms of the GPU on Metal and 1.35 ms on Vulkan; with shadows 2.4 and 1.7 ms.
* Not done: plants on anything but a Terrain, trails through the grass, shadows from lamps, plants in reflection probes and global illumination, normal maps and a project's own shaders on
  plants' models, pictures in place of far trees, colliders.

## D-367 Terrain (2026-12-23, TODO 5.16)

* **A Terrain is a component and a file.** The `.terrain` file holds a square of points, each with a height (16 bits) and how much of each of four layers lies there, packed
  with zlib: 257 points a side take about 150 KB. The component says how large that is in the world, and what the layers look like. So the same ground can be shown twice, and
  a brush's stroke changes one file, not the scene.
* **Drawn in chunks** of 64 by 64 squares, each an ordinary mesh with four simpler versions. The renderer picks them as it does any model's (D-265), so shadows, probes, decals,
  global illumination and the Scene view's modes work with nothing more. Skirts hang from the chunks' sides, which hides the gaps beside a simpler neighbor. A stroke makes only the chunks it touches again.
* **Four layers, no more:** one texture holds their shares, and one draw reads them all. A pixel only reads the layers that lie there. Each has a color, a picture and a normal
  map; where they meet, the brighter parts of the pictures stand out first (Blend says how softly). Steep places are painted from the sides, so nothing is stretched, and slow
  patches of light and dark hide that the pictures repeat.
* **Its shader is a style of the engine's** (`shaders/terrain.shader`, D-354), which nobody picks from a list. A game gets it only when it has a `.terrain`.
* **To stand on:** Collider 3D has the shape Terrain, a height field of Jolt's whose squares are split as the drawn ones are, so what's seen is what's stood on. Navigation meshes and
  Scatters see it too. It can't be on a Dynamic body.
* **In the editor:** Raise (Alt lowers), Smooth, Flatten and Paint, in the Scene view's tools and in the Inspector. What they do goes by time, not by frames. The view shows a stroke
  as it's made, and the file is written when the mouse is let go: one step to undo. Hills makes a whole landscape from a seed, and paints it by how steep and high it is.
  Picture takes a height map; 16-bit PNGs are read in full. Points makes it finer or coarser and keeps its shape.
* **Scripts** ask `ground:terrain_point(point)`, the ground above or below a place, and `ground:terrain_layer(point)`, what's mostly painted there: for steps and dust.
* **The name:** in 2D, a terrain is a set of tiles that choose themselves (D-222). In the code, this one is `Terrain3D`.
* **Measured** (Apple M5): a kilometer with 1,025 points a side takes 2.1 ms of the GPU at 1920 x 1080. Making a chunk's mesh again takes 1.4 ms in a Debug build.
* Not done: caves and overhangs (models do those), holes, more than four layers, several terrains that join by themselves, changing the ground while a game runs, erosion, and
  Scatters that place their things again when the ground under them changes.

## D-366 Sound with space (2026-12-23, TODO 5.15)

* **An Audio Zone** (box, ball, or a 2D rectangle where depth doesn't count) says how placed sounds are heard while the listener is in it: an echo with its loudness, time
  and brightness, and a muffling, as under water. It fades out over a distance around it. Where zones overlap, the ones with a higher Priority cover the others.
* **It counts where the listener is,** not the sound: one reverb for the whole game, at a fixed price. A sound in a cave heard from outside has no echo of its own.
* **Only placed sounds** (Position 2D or 3D). Music and a menu's clicks, played Everywhere, stay as they are. Steps that should echo are an Audio Source on the character.
* **Muffled by walls is opt-in,** Wall Muffle on the Audio Source, 0 by default, so that games made before sound the same. One ray a frame from each such sound that can
  be heard to the listener; any collider counts, but not triggers, characters, or the sound's and the listener's own objects. It opens and closes over a quarter of a second.
* **Written here, on miniaudio's node graph** (no new library): a node after each voice with two one-pole low-pass filters and a send, and one reverb node with eight
  delays that feed each other (a feedback delay network) after three all-pass filters. Its loudness doesn't depend on its time. Their settings are atomics that glide on the mixer's thread, so nothing clicks,
  and miniaudio's own filter node, which can't be changed safely while it plays, isn't used.
* **Far sounds send more of themselves** to the echo, up to three times, as in a real room.
* **Measured** (Apple M5, Release): 64 voices take 0.14 ms for each 10 ms of sound, and 0.23 ms when all of them are muffled and echo.
* Not done: sound going around corners or through a portal, different materials of walls, an echo for each zone at once, timelines' sounds at a place (an Audio Source that a timeline
  switches on does it).

## D-365 Cinematic timelines (2026-12-23, TODO 5.14)

* **A `.timeline` asset, played by a Timeline component.** The asset is text like a clip's or an animator's: tracks, each with its items by time in seconds. Six
  kinds: camera shots, a field's keys, an object on or off, animations, sounds, events.
* **Objects go by name,** not by the ids in a scene, so that one timeline works in several scenes and can be read and written by hand. A name is looked for under
  the timeline's own object first, then in the whole scene; "Door/Handle" tells two Handles apart. A track whose object was renamed says so in the panel.
* **A field track takes any number, switch, choice or color** of a component through reflection, and position, rotation and scale as the Inspector shows them, under the
  parent. (Tweens' `position` is the world's; here a door's keys must hold when the house is moved.) Rotation is three angles, so that a wheel can turn twice.
* **What a timeline shows depends only on the time.** Scrubbing back and forth, skipping, and playing give the same picture. For animations it tells an Animator 3D or 2D
  each frame which clip is at which second, over what the animator itself plays, which waits meanwhile. A clip without a name gives it back.
* **A shot is a camera object.** It needn't be enabled, so the shots' cameras can be off and never be the game's by accident. A blend goes between two cameras' places,
  turns and lenses; no name is the game's own camera, which also comes back when the timeline ends or its object goes.
* **Scripts** have play_timeline, stop_timeline, finish_timeline (a Skip button: the end's state, and the events on the way, not the sounds), timeline_playing and
  timeline_time. Events arrive through `events.on`, like those that scripts send each other, and "timeline_finished" at the end. No new callback in three languages.
* **The editor's preview changes the scene only while its pictures are drawn,** and puts everything back before anything else runs. So it can't be saved, undone or copied by
  accident. The price: the gizmo stays where the object really is. Changing an object that a track moves ends the preview.
* **A panel of its own,** Timeline, with a new widget for many tracks; the Animator's (D-224) is one row of frames. Every edit is one undo step.
* **Measured** (Apple M5, Release): a hundred field tracks among 5,100 objects take 0.006 ms a frame. Looking every name up each frame took 25 ms in a debug build, against
  0.07 now, so they're remembered.
* Not done: recording by moving objects in the Scene view, selecting several keys, curves drawn by hand, sounds at a place (5.15), putting back how things were at the end.

## D-364 Joints in 3D, and a body's axes locked one by one (2026-12-23, TODO 5.13)

* **One Joint 3D component with a Kind,** as Joint 2D has (D-187), and with its names: Hinge, Distance, Spring and Rope, and besides them Fixed, Ball and Slider.
  An object holds one. Where two are needed (the last plank of a bridge) the other object has the second, which works as either end may be the still one.
* **Auto Connect** is on by default: the joint holds the other object where the anchor is when it's made, so nothing jumps. The 2D one asks for both anchors; in 3D
  that's three more numbers to get right for every door. Distance, Spring and Rope need two places, so they have both anchors.
* **Limits, motors, springs and lengths change while it moves,** and the joint goes on from where it is: a script turns a lift's motor around. Only the kind, the anchors,
  the axis and what it's connected to make it again (the 2D one is always made again).
* **Spring Back** for hinges and sliders is Jolt's motor holding the start with a spring. A swing door needs no script.
* **Joined objects don't collide with each other** unless Collide Connected is on: one filter for the world has the pairs.
* **Break Force** is in newtons and counts what pulls the anchor, not twisting. A broken joint switches itself off, as the 2D one does; there's no event for it.
* **What can't be held says why once** in the console: no body, no Dynamic one of the two, joined to itself.
* **Locks** are six switches of the Rigidbody 3D, along and about the world's axes. Fixed Rotation stays, as the last three together. A body with all six locked
  is made Kinematic, as Jolt has no body that's free in no way.
* **In the editor** a selected joint shows where it holds, its axis, and what it's connected to. The Inspector shows only the settings its kind has.
* **Measured** on an Apple M5, Release: a thousand bodies in a hundred chains take 1.1 ms a step, against 0.5 to 0.6 loose.
* Not done: ragdolls made from a model's joints, and two joints on one object.

## D-363 Upscaling: 3D drawn smaller, brought to full size (2026-12-23, TODO 5.12)

* **Post Processing's 3D Size,** 0.5 to 1 of the picture's width and height. 1, as before, is the default. Below it the scene, its early pass, ambient occlusion,
  reflections and fluids are drawn smaller. Bloom, depth of field, sun shafts, the color, the UI and the editor's lines and grid stay at full size.
  2D views aren't scaled. It's a component's field, so a game's options menu can set it from a script; there's no setting for the project.
* **Our own shader after the idea of AMD's FSR 2,** not its code: theirs is a library with its own backends, and most of it is for what we don't have. Each frame is
  drawn a part of a pixel to the side, over 8 places at full size and up to 32 at half, and gathered into a full picture that each pixel's motion finds again
  (D-271's). Beside it is kept how much a pixel has gathered, so new ones begin smooth and settle.
* **What doesn't fit isn't thrown out at once.** Things thinner than a small pixel are missing from some of the small pictures. Where nothing moves, a pixel is
  believed until it hasn't fitted for five frames on end. That took the flicker of thin bars at half size from 1.1 levels to 0.14 and the error from 2.5 to 1.6. The
  price: after a sudden change of light, still edges take some 10 to 25 frames to follow.
* **Then it's sharpened** by Sharpness, each pixel as far as its neighbors allow (the idea of FSR's RCAS). Textures are read at the mip level the full size would have,
  decals and the project's shaders too.
* **Below 1 it smooths edges,** so the four samples (D-271) are off, whether Temporal Smoothing is on or not. At 1 with it on, D-271's own pass runs.
* The grain of screen reflections (D-358) now differs from frame to frame while pictures are smoothed together, at full size too: it averages out in place of showing as dots.
* **Measured** on an Apple M5, Release, a hall with screen reflections and ambient occlusion, GPU time:

| | 1080p | 1440p | 4K |
| --- | --- | --- | --- |
| Full, no smoothing | 3.4 ms | 6.3 ms | 14 to 15 ms |
| Full, Temporal Smoothing | 4.1 to 4.2 | 8.3 to 8.7 | 18.5 |
| 0.75 | 3.1 to 3.3 | 5.3 to 6.8 | 13.4 |
| 0.67 | 3.2 to 3.7 | 4.8 to 5.3 | 12 to 13 |
| 0.5 | 2.5 to 2.7 | 3.5 to 3.9 | 9 to 9.3 |

  The upscaling itself takes 1.0 to 1.2 ms at 1080p and 4.5 at 4K. So it pays where each pixel costs much. A plain scene is slower with it than without any
  smoothing (1.1 ms against 1.6 to 2.1 at 1080p), and it does nothing for time spent on the CPU or on triangles.
* Tested on Metal and Vulkan: against a picture drawn with 64 times the pixels, flicker, a light that goes out, things and cameras that move, lines behind objects, a change of size.
* Not done: a size that follows the frame time, and motion for sprites, particles and see-through things, which can smear a little (as in D-271).

## D-362 Your own models as virtualized geometry (2026-12-23, TODO 5.11)

* **An import setting of the model, Geometry: Virtual** (`model.virtual on` in its .meta). Off by default: it takes time to import and room in the cache, and
  small models gain nothing. Meshes under 5,000 triangles stay ordinary, and so does a model that plays animations.
* **Made at import,** on a worker thread, by the builder of D-289, which moved to `ayana_assets` for it. Normals and vertex colors now count when a group is
  simplified, and the two sides of a seam in the picture are never joined. The built-in rock goes the same way, without a file.
* **Read level by level:** the clusters' geometry has a file of its own in the import cache, the simplest level first, in pieces of 4 MB at most with a hash each. A
  vertex lies with the simplest level that uses it, so what a level needs is always the start of the file. The simplest levels are read when the model is first
  drawn; a finer one on a worker thread when an instance comes near enough to need it, and the finest that's there stands in until then. The GPU's buffers grow
  with the levels, shrink when the finest haven't been needed for 300 frames, and go when the model hasn't been drawn for 600. A damaged piece stops the
  reading, with a warning, and the model stays as it is.
* **Textures and normal maps in the cluster path.** A vertex takes 32 bytes: position, a folded normal, uv and color. Tangents aren't stored: the fragment shader
  has them from how position and uv change between pixels. One indirect draw for each mesh and look, each with its own list of clusters. Two-sided, mirrored,
  vertex-colored and rich (D-361) materials work.
* **The rest draws an ordinary mesh** cut from the same clusters: at most a sixteenth of the triangles, or 20,000 if that's more, with its own simpler levels. It's
  for shadows, the early depth, picking, colliders, and materials the clusters can't do: cutout, see-through and the project's shaders.
* **Packaged games** have the clusters and the import results in them (`Imported/`), and read the clusters from the pack in the same way.
* Tested on Metal and Vulkan: against the ordinary model with all its triangles, near and far and for each kind of material; memory grows as the view comes near
  and shrinks after; a damaged file. Far away, where the full model has hundreds of triangles to a pixel, it's held to what the ordinary levels of detail (D-267) reach.
* **Measured** on an Apple M5, Release, 1920 x 1080, copies of a textured ball of a million triangles, over two or three runs. A hundred as cliffs around the view:
  6 to 7 ms, against 10 with ordinary levels of detail and 70 without any. A hundred small ones in a field: 4.4 to 5.1 ms against 3.5 to 3.9, as the usual
  levels do well there and the clusters aren't hidden by what's in front. The clusters took 6 MB for the field and 41 MB with the finest level in. So it's for large, detailed models that are near on one side and far on
  the other, not for everything.
* Not done: hiding clusters behind others, shadows from clusters, posed models, and reading only the part of a level that's near.

## D-361 Clear coat, sheen, and light that passes through (2026-12-23, TODO 5.10)

* **Three more settings of a material,** off by default, that add to what it has: **Clear Coat** (lacquer that lies smooth over the normal map's bumps),
  **Sheen** (fibers that catch light along the edges) and **Light Through** (light that goes in and comes out elsewhere, in Through Color).
* **Their shader is a build of its own** (`mesh_rich.slang`: `mesh_pbr.slang` with `RICH`), picked by the material. Other materials' code has none of it.
* **How thick a thing is comes from the shadow maps:** where the light went in, against where it's seen. So a leaf glows, a candle does near its edge,
  and a wall doesn't, with one setting, Through Depth. It needs the light's shadows; a light without them passes through anything. A cheaper way, a
  thickness painted for each model, asks for work that most models don't come with.
* **Light Through bends around the edge** (it reaches a third past it), so skin and wax have no hard line between light and dark. It isn't a blur of the light
  over the skin, which needs passes of its own over the picture and pays off in close-ups of faces only.
* **From glTF:** KHR_materials_clearcoat, _sheen and _diffuse_transmission, their numbers but not their textures. glTF's transmission color stands apart from the base
  color, here it's a tint of that; it's converted.
* **The formulas:** GGX with a fixed 4 % for the coat; Charlie's distribution with Neubelt's visibility for sheen, and a curve fitted to its sum over
  all directions, within 0.015 on average, for the light from around and for what's left to the surface below.
* Tested by pixel on Metal and Vulkan against the same formulas worked out in C++ (as D-244), sheen's sum done in full there; in even light no more comes
  back than went in; thin against thick against covered, for the sun and a lamp.
* **Measured** on an Apple M5, Release, 1920 x 1080 filled with it: coat 0.2 ms, sheen 0.15 ms, light through 0.2 to 0.3 ms. The reflections' code is in
  that shader once, in a loop: a second copy for the coat cost 1.5 ms even when it wasn't run.
* Not with a project's shader, which lights surfaces itself, nor on virtualized geometry. Bounced light (global illumination) sees the base color only.

## D-360 Decals (2026-12-23, TODO 5.9)

* **A Decal is a box that puts a material on the surfaces inside it,** along its -Z, as a light shines: `look_at` turns it into what was hit. The material
  gives the color texture, its opacity, the normal map, metallic, roughness and glow, so decals are loaded ahead, packed and edited as other materials are.
  Its metal/rough, occlusion and emissive maps, tiling and shader aren't used.
* **The mesh shader applies them before it lights a surface,** so they take sun, lamps, bounced light, reflections and fog like anything else. Decals drawn
  over a finished picture would need its color and normals in textures, which this renderer doesn't keep. It works on the engine's own materials, on
  a project's shaders and on sculpted detail; not on fur, hair, water, cloth and particles.
* **Sorted into the view's cells as lights are** (`LightGrid::buildAround`), up to 4096 in a view, the nearest first. A cell holds 255, by Order.
* **Their pictures are copied into one texture array,** 512 x 512 with mips, 64 at once; the one unused longest makes room. A shader can then use any of
  them, without bindless textures, which not every backend here has. A larger picture loses detail: a decal is for a detail, not for a whole floor.
* **Not on an animated character, ever:** a decal stays where it is while the character moves through it. A Mesh Renderer has Takes Decals, for other
  things that move. A decal that's a child of an object moves with it.
* **Clean on steep sides** (Max Angle, 75 degrees) and softly off at the box's front and back, so nothing smears down a wall or ends in a line.
* Tested by pixel on Metal and Vulkan: the right way up, only in the box, turned, their order, fading, glow, steep sides, bumps, and more pictures
  than the first array holds.
* **Measured** on an Apple M5, Release, 1920 x 1080: 100 decals in view cost 0.05 ms, 1000 cost 0.5 ms.

## D-359 Light in the fog (2026-12-23, TODO 5.8)

* **It's a setting of Sky and Fog,** Light in Fog, not another component: the fog is the same one, with its density, floor and height, and the sun and the
  lamps are added to it. At 0, the default, nothing changes and nothing is computed. A light's own In Fog makes it stronger there, or leaves it out.
* **The view is cut into 160 x 90 x 64 boxes,** finer near the camera, up to Light Distance; from there on the plain fog continues. Compute shaders light
  each box by the view's own light lists and shadow maps, so nothing is drawn again for it. The boxes are tiles in one texture, as the RHI has no 3D ones.
* **Each frame looks at another place in each box,** and counts for a tenth, over what the box saw before, found again by where it was in the last view.
  So one shadow lookup per box is enough. A light that goes out fades from the fog in about 20 frames.
* **Looked up with a cubic curve,** as plain blending showed the boxes in narrow beams. That costs 0.35 ms at 1080p, less than more boxes would.
* **It's lit as fog is:** light spreads in all directions, more of it onwards (Henyey-Greenstein, 0.3). At 1 it's as bright as it would be; Light in Fog goes
  to 20, as thin fog needs help to show beams.
* **Sun Shafts stay** for scenes with thin or no fog: they cost less, but work only with the sun in the picture.
* Tested by pixel on Metal and Vulkan: beams, what stops them, the sun through a hole, both kinds of camera, a camera that moves, and that without lights
  it's the plain fog, near and past its range.
* **Measured** on an Apple M5, Release, 1920 x 1080, with the sun and 16 lamps, all with shadows: 1.1 to 1.4 ms in all.
* Not done: particles, hair and unlit sprites in 3D take no fog, as before. The fog's own color doesn't follow global illumination. The sky overhead
  takes what fog there is up to Light Distance, where the plain fog spares it: a scene with thick fog wants Thins with Height.
* **A packaged game may take 21 MB on disk,** 18 before (D-276, the 2D sample game; its download stays under 7): every game carries the engine's shaders for both
  graphics systems, and milestone 5's drawing (this fog, richer surfaces, reflections, upscaling) adds about 2.5 MB of them.

## D-358 Reflections (2026-12-23, TODO 5.7)

* **Three sources, in this order:** what's on the screen, then Reflection Probes, then the sky. Each takes over by how much the one before it knows.
* **Probes are taken when the game runs, not baked in the editor,** as the plan had it. There's no file to make again after a change, nothing to
  ship, and levels that are generated or streamed work too. A new probe takes its six pictures in one frame, and again 15, 60, 180 and 360 frames
  later, when global illumination and textures have arrived. Keep Up to Date takes one side each frame, for light that changes. In the
  Scene view outside Play all are kept up to date.
* **Eight at a time,** the nearest. Each is a row of one texture, with the directions folded onto a square: sharp at 384 pixels and four rougher ones.
  Cube maps in an array would be the usual way, but the RHI has no cube arrays, and they'd filter no better.
* **A probe's box is its room,** and what it saw is put on the box's sides, so windows mirror in a floor where they are. It counts in full up to
  the sides, and fades past them, except on the outside of a wall. Where boxes overlap, the smaller one counts most, and the one a place is further in.
* **Screen reflections are traced in the mesh shader,** against this frame's early depth and the last picture, so they need no buffer of normals and
  have the surface's own roughness. They're off by default (Post Processing 3D > Screen Reflections). Surfaces rougher than 0.6 don't use them.
* A step of the trace counts by its length in the world, not by how much further from the camera it got: rays that go down the picture passed
  through tables otherwise, which showed as dots.
* Tested by pixel on Metal and Vulkan: what a floor and a ball mirror, with both kinds of camera, what's behind the camera, turned boxes, rooms side
  by side, roughness, light that goes out, and more probes than places. `--debug-lights` makes one in the editor and undoes it.
* **Measured** on an Apple M5, Release, 1920 x 1080, with mirrors over half the picture: a probe adds 0.2 to 0.3 ms, screen reflections 1.2 to 1.5 ms.
* Not done: things near a probe's middle are in its picture, so a shiny ball there mirrors itself. Screen rays pass through
  transparent things and Water 3D, which aren't in the early depth.

## D-357 Lamplight, a game made of light and shadow (2026-12-23, TODO 5.6)

* **Two characters, one lantern.** Ember carries it, Gloam can stand on the shadows it throws, and both have to reach the gate before the oil runs out.
  It's 2D, with its own story and pictures drawn by its generator (`tools/samples/gen_lamplight.py`), until the owner has art made.
* **Each part of 5.1 to 5.5 has a job:** solid shadows are the bridge and the ramp, on a collision layer that only Gloam's holds; `lighting.at` thins
  Gloam in the light; the finish makes the night; Gloam is a shader of the project's own; levers in reach have the Outline style and the gate the
  Glow; moonlight is cones with a pattern and beams, with haze between the hills and mist in the pit.
* **The lantern's height is the puzzle.** Held up, it's above a crate's top and the shadow falls away: a bridge. Set down, the shadow climbs: a ramp.
  This follows from the geometry; no script knows about it.
* **In Lua,** as the scripts are short, and the test needs no compiler.
* **The test plays it with keys** (`tests/samples/test_lamplight.py`), headless: to the end twice with the same result, and falling, losing and restarting.
* Found by playing: a lift that rests above the floor isn't solid for someone already standing there (One Way holds only what comes from above), so
  this one rests level with it.

## D-356 Cones, patterns, beams and haze in 2D (2026-12-23, TODO 5.5)

* **A cone is a Light 2D's Angle,** not another component: 360 is round, as before. It points to the object's right, so turning the object
  aims it. `lighting.at` and solid shadows (D-351) know cones: outside one it's dark, and a caster it misses has no shadow to stand on.
* **A pattern is a picture the light shines through,** by color and by alpha. It lies over a round light and turns with it. In a cone it goes across
  and along, so stripes become separate rays. Light queries don't read it: they have no pixels, and a game that needs it can use several lights.
* **A beam is the light drawn once more,** added to the picture itself, at a place among the sprites (Beam Layer, Beam Order). It reads the light's own
  shadow row, so it stops at walls with no other work. No fog volume is needed, and a beam costs what its light costs.
* **Haze 2D is a layer of color between the sprites,** not a color each sprite takes, as the plan had it: tiles, particles, water and custom shaders are
  covered without knowing about it. Every Layer Behind repeats it in front of each sorting layer, so what's further back is hazier. With a
  Height it's ground mist; Patches gives it gaps that drift. It takes the 2D light, so a lamp makes it glow and night makes it dark.
* **A soft shadow's edge has as many samples as it is wide** (1 to 17; it always had 5): the steps between them showed in a beam. Sharp edges now take one.
* Tested by pixel on Metal and Vulkan, with cone and haze rules without a GPU; `--debug-lighting` adds both in the editor and undoes them.
* **Measured** on an Apple M5, Release, 1920 x 1080, in all: 8 large round lights 0.20 ms, as cones 0.18, with beams 0.30, with even haze over the whole
  view 0.35, with patches 0.60.
* Not done: a sprite's normal map has no part in beams, and haze doesn't blur what's behind it.

## D-355 Styles that come with the engine (2026-12-23, TODO 5.4)

* **Seven styles:** Outline, Dissolve and Flash for sprites and meshes, Glow and Palette Swap for sprites, Toon and Rim Light for meshes. They're
  `.shader` files (`shaders/styles/`), written as a project's own are, so each is also an example. They're built into the engine as text.
* **A style is a material by itself:** `engine:Outline` in a Sprite or Mesh Renderer's Material. The object keeps its own look (its settings, or
  its model's materials) and the style goes on top, so a model needs no material file for each of its parts. A material file can have one as its
  `shader` too. The prefix can't be mistaken for a path in Assets.
* **Material Values shows the shader's settings by name,** as the material does, with those that are the object's own marked. Before, it was a
  list of names and four numbers. `set_material` changes an object's material from scripts.
* **A mesh's outline is its shell:** with `//@ shell` a mesh is drawn once more, only the faces that look away, unlit, and `vertex()` makes it larger
  where `shell()` is true. The width is in the screen's pixels at any distance. The alternative, finding edges in the finished picture, would
  put lines on everything. A hard edge has two normals and so a gap: Corners grows it from the object's middle, right for boxes only.
* **`//@ cutout`** draws an opaque material as Cutout, so Dissolve works without another setting.
* **A packaged game has the ones its project names,** in a script, a scene or a material, compiled. A script that puts the name together (`"engine:" .. name`)
  gets all seven. Each is a whole mesh shader: all of them made every game 3 MB larger, also those that use none.
* Tested on Metal and Vulkan: each compiles for what it says, and what it draws, by pixel.
* **Measured** on an Apple M5, Release, 1920 x 1080. 500 sprites, 0.18 ms without: Outline 0.69, Glow 2.7 (it reads the picture 144 times a
  pixel), Dissolve 0.29, Flash 0.17, Palette Swap 0.15. 400 spheres, 1.9 ms without: Outline 3.1, Toon 3.1, Dissolve 3.3, Flash and Rim
  Light 2.3.
* Not done: a dissolving mesh still casts its whole shadow (D-354). See-through meshes have no outline.

## D-354 A project's own shaders (2026-12-23, TODO 5.3)

* **A `.shader` file is one function, `surface()`, in Slang.** It's put into the engine's own sprite and mesh shaders, so lights, shadows,
  skinning and fog go on working, and a shader is a few lines. `vertex()` moves corners, and `light()` says how a mesh answers a light, for drawn
  looks. What it can use is in `shaders/custom.slangh`. The alternative, whole vertex and fragment programs, would break with every engine change.
* **Settings are comments,** `//@ float amount = 0.3 0 1  How much is gone`: up to 15 numbers, colors, vectors and toggles, and 4 textures.
  The Inspector shows them on the material (`shader = `, `set.amount = ` in its file). A sprite has a Material now; only its shader counts there.
* **Material Values** holds one object's own values, so one enemy dissolves while others with its material don't. Scripts: `set_material_value` and
  `clear_material_value`. Objects with the same values are still drawn together. At most 1024 blocks of values a frame.
* **Compiled by slangc as a separate program,** in the background, when a shader is first used or saved: 0.3 to 0.6 seconds. The last version that
  worked keeps drawing. A mistake is a Console row that opens the file at its line. The result is in the import cache under a hash of the
  program and the engine's shaders, so an old one is never used.
* **The installed editor ships slangc** and the engine's shaders, 38 MB, without its optional LLVM part. That was "build tool only" before. A
  packaged game has the compiled code and no compiler.
* **On Metal, slots follow the order of declaration,** so `custom.slangh` is included in the middle of `mesh_pbr.slang`, after the material's maps.
* Tested on Metal and Vulkan: settings, own values, margins, textures, cutting out, moving, light, a mistake and its repair, and no compiler.
* **Measured** on an Apple M5, Release, 1920 x 1080, 2000 sprites: 0.15 ms with a project's shader that changes nothing, 0.13 ms with the engine's
  (Vulkan: 0.16 and 0.13).
* Not done: shadows and the early depth pass draw the mesh as if it had no shader (neither moved nor cut out by it), and so do 2D normal maps.
  Tiles, particles and sprites that are lit in 3D don't take a shader. Culling uses the mesh's own bounds.

## D-353 A finished picture, in 2D too (2026-12-23, TODO 5.2)

* **Post Processing works in 2D scenes:** its exposure, color and finish. One pass does it for both kinds of view. A scene without
  the component goes through the old pass and keeps its pixels, and the Scene view's full brightness leaves it out.
* **A Tone Curve,** for light that's brighter than white: Filmic, as 3D had; None, as 2D had; and Soft, which leaves colors as they
  are up to four fifths of white and bends the rest towards it, keeping their hue (after Khronos's PBR Neutral, without its
  toe). Filmic shifts every color a little, which is wrong for art painted in just the colors it should have. Auto is what each kind had.
* **A Look is a picture:** the strip of squares that image editors and other engines use, 16 to 64 of them. Any image editor
  can grade it beside a screenshot. Read texel by texel, encoded as the file is and mixed by hand between the eight around
  a color, so a strip that changes nothing gives back every color exactly. Assets > New Look writes one.
* **Vignette, grain and color fringes.** The vignette takes a color, as painted night scenes go to purple and not to black. Grain is new 24
  times a second and strongest in the middle tones, as film's.
* Tested on Metal and Vulkan against worked-out colors: each alone, a strip with two channels swapped, whole and by half.
* **Measured** on an Apple M5, Release, 1920 x 1080: 0.30 ms with everything but a look, 0.08 ms without the component.
* Not done: `.cube` files, and looks that fade from one to another.

## D-352 Barriers within a compute pass are for compute alone (2026-12-17, merged 2026-12-23)

* **The bug:** on Intel's Gen11 graphics (UHD, driver 31.0.101.2145) The Lost Gate lost the GPU within 25 to 140 frames: Windows reset it, and every
  submit after that failed with `VK_ERROR_DEVICE_LOST` (-4). It came from the depth pyramid of occlusion culling (D-269): each level waits for the one before
  it, and each wait was the backend's barrier for everything, so the graphics caches were flushed again and again in the middle of compute work. Neither
  shader hung by itself, and without the pyramid, or without occlusion culling, nothing did.
* **The fix:** between dispatches, Vulkan's barriers name the compute stage and shader reads and writes only, for images too. A compute pass still begins
  and ends with a full barrier, so what came before it and what comes after it wait as they did.
* **No copies within a pass** (checked): they'd need more than these barriers. Nothing did that, and Metal couldn't.

## D-351 Light and shadow as gameplay (2026-12-23, TODO 5.1)

* **Worked out from the lights and the casters, not read back from the picture:** `scene::LightField` gathers a scene's lights and
  Shadow Casters 2D and says which lights reach a point, and how much, with the shaders' own fall-off. So it's the same in a
  headless game, costs no wait for the GPU, and needs no camera looking there. 3D lights are stopped by colliders, as the
  meshes' triangles aren't at hand in a game. Ambient light doesn't count: it says nothing about where one stands.
* **Scripts:** `lighting.at(point)`, `lighting.lights_at(point)` and a light's own `light:light_at(point)`.
* **A Solid Shadow 2D** on a caster makes its shadow solid while the game runs, from the light it names or the brightest one
  with Shadows. It's on a collision layer of its own, so the project's layers say who stands on shadows, and queries can leave
  them out. The shape begins at the widest line across the caster, as the drawn shadow does, and ends where the light does.
* **Two bodies, one along each edge,** each hung at the caster's corner. The shadow isn't a rigid thing: it widens and shifts as the
  light moves. But each edge only turns about its corner, so a body there has just the movement that carries what stands
  on it, without a word in the character controller.
* **A shadow lifts, but doesn't drag.** When the corner moves along the edge, as the light passes over a crate or the crate is
  pushed, that part of the movement is left out. Something standing on a shadow stays over its place on the ground.
* **It gives way rather than crush:** a character that a shadow would press against anything else sinks through that shadow
  until it's out of it.
* **The edge of a drawn 2D shadow** blends between the directions of its map. Whole directions made steps some ten units from the
  light, below where one stood.
* Tested without a GPU: brightness and its order, by hand-worked values; the solid is dark at every point and all that's dark behind
  the caster is in it, at 25,000 points around boxes, circles and dented polygons; a character stays on a shadow that swings
  by more than two units, isn't dragged by a pushed crate, stays under a ceiling, falls when the light goes out; layers.
* Not done: a shadow that another light brightens stays solid, soft edges count as their middle, and shadows as solids in 3D.

## D-350 Milestone 5 is the look (2026-12-23, the owner's request)

* **Eighteen tasks in three stages,** 5.1 to 5.18 in TODO.md, in the order of
  [milestones/look-plan.md](milestones/look-plan.md): a style of its own (2D first), surfaces and air (3D), and how it moves,
  plays and sounds. The owner approved all of it, to be merged task by task as CI passes.
* **2D first,** for the owner's lantern-and-shadow game: its look is painted and its idea is reading shadows as shapes, and
  2D does both better. The pictures in its slice are drawn by a script until there's an artist.
* **Not in it:** ray tracing in hardware, the node editor (it would write 5.3's materials), D3D12, VR, multiplayer and crowds.
  They cost a lot and change little in how most games look.
* **TODO.md has an index,** and one place for each feature: a backlog item that's planned moves into its milestone. Four
  did; the three that Milestone 4 partly covered now say what's left.
* Decisions from here use numbers from D-350, as editor work goes on beside this in another branch.

## D-345 Tabs that don't fit scroll sideways (2026-12-23, the owner's request)

* ImGui made them narrower, down to 80 points, so titles ran under their close buttons and past the panel's edge. A tab now
  keeps its width, and the strip scrolls: a trackpad sideways, or a mouse's wheel over it. It fades out where there are more.
* What's shown is scrolled into sight: by a click on its tab, by a menu or a shortcut, or when the panel gets narrower.
* The + after the Scene view's tabs stays where it is, and tabs scroll beside it: it's a trailing tab of ImGui's.
* There are no arrow buttons: ImGui's select the next tab, which isn't scrolling, and take room from the tabs.

## D-344 Project Settings is a window with pages (2026-12-23, the owner's request)

* It was one long dialog that covered the editor. It's a floating window as Preferences (D-318): Game, Input, Physics, Physics
  Materials, Collision Layers, Sorting Layers, Graphics and AI at the left, and a search that keeps the pages that have what's
  typed. The editor can be used while it's open.
* **Game** has what Build Game has (D-333): the version, icon and window size could only be set there.
* "Edit Layers...", "Edit Materials..." and Assist's button open their own page.
* A change is saved to project.ayana at once and is an undo step, as before.

## D-343 Assist has a composer (2026-12-23, the owner's request)

* The input was one line with a button beside it and a note under it. It's one box now: it grows to six lines, Enter sends,
  Shift+Enter starts a line, and where requests go and Send are inside it.
* A Proposal's head says who sent it and how many changes it has, and a waiting one has the accent's border. Accept and Reject
  are as wide as each other. Nothing about what a Proposal is or does changed (D-044, D-195).
* The gear on the first line opens Preferences > AI.

## D-342 The UI Designer: add, align, and move the view (2026-12-23, the owner's request)

* The toolbar's chips looked alike whether they opened a list or switched something. Now lists have an arrow, and what's
  switched (snapping, the safe area, the navigation arrows, buttons shown in one state, how the canvas scales) is in View.
* **+ Element** adds any kind inside the selected element, without the Add Element panel.
* Six **align** buttons are over the canvas while something can be moved: one element aligns in its parent, several with each
  other. Its place changes, not its anchors.
* The wheel zooms where the mouse is, and a drag with the right or middle button moves the view, as in the Scene view.

## D-341 The Tile Palette has three views, and an area's rules are rows (2026-12-23, the owner's request)

* **Tiles, Terrains and Areas** are a switch at the top, in place of two buttons with only a picture. Tiles has everything to
  paint with; the other two set terrains and areas up. The layer that's painted is a list beside it.
* **An area's rules** (D-283) were lines to type from memory. Each is now a row: what it does, the layer, the terrain or tiles,
  and how often. A click on a tile puts it in the selected rule or takes it out. The pencil still shows them as text.
* A rule can name a layer with spaces in it, in quotes: the layers the editor adds are called "Layer 4", which no rule could
  reach. Files from before read the same.

## D-340 The Sprite Slicer shows what it will do (2026-12-23, the owner's request)

* What's edited (Frames or Shapes), the image and its zoom are on a line over it. Each frame has its number on it, and squares
  show where the image is transparent.
* The grid is drawn over the image as soon as its numbers change, before Slice replaces anything. A sheet without frames
  shows it from the start.
* A frame's name, place, size and pivot are fields to type in (they were only shown); each is one undo step.

## D-339 The Profiler: frames to step through, a tree to read (2026-12-23, the owner's request)

* The legend carries the shown frame's times, with the average and the worst of the kept frames beside it. The frame has its
  number between two arrows (Left and Right do the same), and Record is a button that looks like one.
* The table is a tree: a click folds what's inside a scope, the slowest are first (a click on "ms" gives the order they ran),
  each row has a bar for its part of the frame, and what took under 0.005 ms is only counted.
* Memory draws the same bars: what's in use out of the system's limit, and each kind out of what's in use.

## D-338 The Animator is a graph (2026-12-23, the owner's request)

* An animator was three lists of small fields. Now its states are boxes on a canvas and its transitions the arrows between
  them; Start leads to the first state and Any is every state. Parameters (and in 3D, events) are on the left and what's
  selected on the right; a narrow panel shows one of the three at a time. A state shows its clip's first picture, and during
  Play the one that's playing has a green edge and the parameters their values now.
* A drag moves a state, a drag from the dot on its edge makes a transition, a clip dropped on the canvas makes a state, and a
  double click edits a state's clip: the timeline is a view of its own, no longer under the lists. Each is one undo step.
* **Conditions** are chosen (parameter, how, value) where they had to be typed. The files are as they were.
* Where a state is goes in the file as `at = Run 230 90`, once something was moved or added; before that they're laid out by
  how far they are from the start. Games don't read it. Removing a state now takes its transitions along, and renaming a
  parameter changes the conditions, blends and layers that use it.

## D-337 A Git panel (2026-12-23)

* Git was a branch and a number in the status bar, of the folder the editor was started in. Now it's the project's own
  repository, and the text opens the **Git** panel (also in Window, closed at first; beside the Inspector): the changed files with a check each,
  what changed in the chosen one, a message and Commit; the branches, with New Branch; Pull and Push; and the last 100
  commits, with what each changed. A project in a larger repository shows only its own files.
* It uses the Git on the computer, with its settings and its keys: Ayana keeps no password, and asks for none. Git runs on its
  own thread. Nothing is sent until Push is clicked, and pulling never merges (`--ff-only`): what needs that says so.
* **Discard Changes** asks first. A new file goes the way of Delete, so Undo brings it back; a changed one goes back to the
  last commit, which can't be undone. Unsaved changes in the scene are asked about before Git changes or commits files, and
  the open scene is read again when its file has changed.
* Not in it: staging parts of a file, merging, rebasing and stashes, which Git's own tools do better.

## D-336 The 3D Scene view can be unlit or a wireframe (2026-12-23)

* The view's Lit menu, which only 2D had, is there in 3D too: Lit, Unlit (the materials' own colors, without light, shadows,
  fog and effects) and Wireframe (the triangles' edges, those behind others as well). Also in View > Shading; kept in the preferences.
* `RenderWorld::shadeAs` turns off what only makes sense in the light, and the mesh shader returns early for the rest. The
  edges are the graphics card's own (Metal's fill mode, Vulkan's `fillModeNonSolid`); where a driver can't, Wireframe isn't offered.
* Only the Scene view has it: the Game view and games are always lit. Hair, fluids and 3D particles keep their look.

## D-335 The Console searches its messages (2026-12-23)

* A field at the right of the filters keeps the messages with that text in them, or in their file's name. It works along
  with the filters, whose counts stay those of all messages.

## D-334 Keyboard shortcuts can be changed (2026-12-23, the owner's request)

* **Preferences > Keyboard Shortcuts** lists every command of the menus, with keys or without, and the Scene view's five tools.
  A click on its keys waits for new ones; Esc stops that. Keys that another command had are taken from it, and it says so.
* Each changed one can go back to what it was, and Reset All does them all. Only changes are kept (`key.File/Save=...` in the
  preferences), so new versions can give new commands keys.
* A key on its own (G, F) doesn't run while someone types in a field. While keys are being chosen, no shortcut runs.
* The number pad's views, the UI Designer's canvas keys and the mouse buttons stay as they are.

## D-333 Build Game has a window (2026-12-23, the owner's request)

* **File > Build Game...** opens a small window: the game's name, version, icon, start scene, its window's size and whether it
  starts in full screen. They're the project's (`game_version`, `icon` and `window` in project.ayana), written when they aren't
  the usual ones.
* The steps show in it as they're done, then the game's size with Show in Finder and Run, or what went wrong. Closing it leaves
  the build running. It no longer opens Finder by itself.
* **The icon** is any texture of the project, made square, and pixel art enlarged by whole pixels. macOS gets an `icon.icns`,
  Windows an icon in the program, and the player's window shows it on Windows and Linux.
* Moving or renaming the start scene or the icon in the editor updates the project file. It didn't for the start scene before.

## D-332 Create makes everything the engine has (2026-12-23, the owner's request)

* **New built-in meshes:** Plane, Capsule, Cylinder and Cone, beside Cube, Sphere and Rock. `render::shapeOf` has the shape of
  each, for drawing, picking, outlines and colliders alike. A Plane is made 10 units wide. The capsule is two units high, as a
  Collider 3D's is.
* **3D Object** also has Water, Fluid, Cloth and Hair, and three with their physics set up: Physics Cube, Character and
  Breakable Wall. **2D Object:** Water 2D and Pixel World. **Level:** Road, Scatter, Navigation Mesh, World Streamer.
  **Light:** both kinds of Global Illumination. Before, they were only found through Add Component.
* The particle emitters moved into **Effects**, with their presets.

## D-331 FileSystem edits files too (2026-12-23, the owner's request)

It only showed them. Its menu now has Create (a folder, or an empty text, Markdown, Lua or C++ file, whose name is asked for at
once), Rename and Delete; files drag into folders, and several can be selected, all as in Assets (D-330). An asset dragged from
here can be dropped in the scene as well. The project's folder, `project.ayana`, Assets and Library (the editor's cache) can't be
renamed, moved or deleted, so the menu doesn't offer it for them.

## D-330 Files are moved and selected as in Finder and Explorer (2026-12-23, the owner's request)

* **Several at once:** Ctrl (Cmd) click adds one, Shift click takes all between, and Select All takes the folder. Delete asks
  once for all of them.
* **Moving:** files and folders drag onto a folder, in the tree or the list. An asset keeps its Guid, so what uses it still
  finds it, and the open scene's paths are updated. A name that's taken there isn't replaced: that file stays, and it says so.
* Several assets dragged into the Scene view are all placed, as one undo step. Files dropped on the panel from outside are
  imported into the folder that's shown.
* **Delete, F2 and Select All** are about the files while such a panel has the focus. Before, Delete there deleted the scene's
  selected object.
* It's all in `editor/app/FileOps`, by absolute path, so FileSystem can use it too.

## D-329 Every asset shows in the Inspector (2026-12-23, the owner's request)

Only textures, models and materials did, as they have settings. The others now show what they hold:

* a **sound** its waveform, length and channels, with Play; a **font** samples in it; a **script** or shader its first lines;
  a **scene**, prefab or UI document how many objects it has; a **clip** or **animator** its frames, states and parameters.
* For each: how many objects in the open scene use it, with **Select Users**, and **Open**, which does what a double click does.
* It's read once for each version of the file. A sound is decoded on another thread (`audio::describeAudio`).

## D-328 About is a window (2026-12-23, the owner's request)

About Ayana only wrote a line in the Console. It's now a small window like Preferences: the logo, the version, the system, the
graphics card, and the license. **Copy Details** copies those for a bug report. **Licenses** shows Ayana's license and
THIRD_PARTY_NOTICES.md inside the window. It opens over the Hub too.

## D-327 The Engine folder's assets can be used (2026-12-23, the owner's request)

* **Meshes** (Cube, Sphere, and Rock, which was missing) drag into the Scene view, where they land under the mouse, and onto the
  Hierarchy, as a child. A double click adds one where Create would.
* **Materials**, the Default one and the project's own files, drop on an object that shows a mesh, in either panel. Default
  goes back to the look a new object has.
* **Shaders** don't drag: nothing in a scene takes one. Their tooltips say what the engine uses them for.

## D-326 Opening an asset does something for every kind (2026-12-23, the owner's request)

A double click on a script, image, material or font only wrote a line in the Console, though Open in the menu worked. Both now
do the same: scenes, prefabs and UI documents open in the editor, clips and animators in the Animator, a material in the
Inspector, a sound plays (again stops it), and the rest opens as it does from FileSystem: in the script or image editor from
Preferences, or the system's app. The checks for these and the next few entries are in `checks/WorkflowChecks.cpp`, one table of
named scripts that click and drag by the names of what's on screen.

## D-325 Solid folders, and asset tiles with only a name (2026-12-23, the owner's request)

* **Folders are solid**, so they stand out from the files, which stay line icons. Lucide has no solid folder, so `ui::drawIcon`
  draws one over the same outline, closed or open, wherever `kFolder` and `kFolderOpen` are used: panels, tabs, menus and the
  Hub. The project's row in FileSystem is a folder like the others. The FileSystem tab keeps its tree of folders.
* **Asset tiles have no type under the name**, in Assets and in the UI Designer's assets. What the second line said there
  (9-slice, frames, a picture's size) moved to the tooltip. The list view keeps its column with type and size.

## D-324 The Scene view's tools follow the selection (2026-12-23)

The 2D tool strip always had the five tile tools and Edit Shape, also with a character selected, and didn't show Move,
Rotate, Scale and Rect at all, though their keys worked. The strip now starts with those five in both views, and under a
line has the tools for what's selected: tile tools for a tilemap, Edit Shape for a collider or shadow caster, Bones and
Weights for a Sprite Skin, the brush for a Scatter. The last two were only in the Inspector, where they stay too.

A tool that isn't for the new selection is put away, so a click never paints with a tool that can't be seen. With nothing
selected it waits, so a tile can be picked before its map. The tools come from one list, `taskTools`; a new one goes there.

## D-323 The Inspector starts with what matters (2026-12-23)

A sprite had 17 settings in one list and a particle emitter 40. Each component now shows the few that are used most, and the
rest under More, closed at first and split into the parts they had (D-317). Which they are is said beside the field in the
engine's headers, `AYANA_FIELD(Advanced)`, so a new field isn't hidden unless someone says so. Nothing is hidden silently: a closed More says how many of its settings aren't at their defaults.
Preferences > Appearance > Show every setting opens them all, for those who know the engine.

A component with only a few settings has no More; a Text and a Button keep their own sections. A camera also shows only
what its mode uses.

## D-322 One color per kind of object (2026-12-23)

Cameras, lights, sprites, tilemaps, 3D objects, effects, audio and UI each have one icon color, in the Hierarchy, the
Inspector, the Assets and FileSystem panels, the Scene view and the palette. Before, only cameras, lights and tilemaps had
one, and the asset panels used the same colors for other things: sounds were a light's amber, textures a camera's blue.
Components and assets take the color of the object they're for. Light gray has darker ones, as the bright ones could hardly
be seen on it. It's in one place, `ObjectKinds`, and a color that no kind has stays free for a new kind.

A prefab instance used to be told by its icon's color. It's a small dot on the icon now, as the color is taken.

## D-321 A violet edge says "you are here" (2026-12-23)

The selected row had a gray outline. It has a violet edge at its left instead, like the active tab's line, in every list:
the owner's OK widens D-086's rule on where violet goes. Its background stays gray, so a list with many selected rows
isn't a violet block.

## D-320 Menus stay in the main window (2026-12-23)

A menu too tall for the room under it became a window of the system's own, once panels could be windows (D-241): square
behind its round corners, with nothing under it to blur, so the Hierarchy's long menu looked unlike the Scene view's short
one. A menu opened in the main window is now kept in it. It moves up or left to fit, and scrolls when it's taller than the
window. In a panel's own small window a menu may still need to be larger than the panel, so there it can be a system
window, drawn square. Dialogs that are system windows are square too.

## D-319 Dark checkboxes and visible buttons (2026-12-23)

The owner asked for smaller checkboxes like a screenshot's, a dark box with a white check instead of a violet one, and for
buttons whose background can be seen. Both are tokens for the whole editor, not only the Inspector, so there's one kind of
each. This ends the violet checkboxes of D-086 and D-316. Icon buttons in panel headers and ⋮ stay without a background:
they're many and small, and are found by their place.

## D-318 Preferences in a floating window (2026-12-23)

The owner asked for Preferences like Unity's: a window over the editor, not a page that takes all of it. This replaces the
page of D-040 and its large cards.

It's 840 by 580 at first and in the middle of the editor, moved by its top, resized by its edges, and leaves the editor
usable: a theme or a grid setting shows its effect behind it. When panels can be windows of their own, so is it. The title
is at the left of its top, the search and the close button at the right, the pages in a list, and each setting is a row
like the Inspector's: a label, and its control beside it. What a setting does shows when the mouse is over its label.
The AI page keeps that text in view, because it says what's sent and to whom (D-046).

Switches are checkboxes now, as everywhere else in the editor. Esc clears the search, then closes the window.

## D-317 The Inspector's sections and sliders, linked to running scripts (2026-12-23)

The owner asked for a background for each component that sets its header apart from its content, thin headers as in Unity,
and sliders where a number has a range, in scripts too.

**Sections:** a component's header is a 22 px strip over the whole width, lighter than what's under it, with a dark line on
top: arrow, icon, switch, name, language, and ⋮ at the right. What it shows has its own background. Long components
are split by quieter strips (Shadows, Motion, Look), from `Category` on the first field of each part. Unity's other
header buttons (help, presets) aren't there: Ayana has nothing behind them.

**Sliders:** a field with both `Min` and `Max` gets a slider with a number box beside it, unless the range is too wide to
slide over: more than 720, or more than 20 in steps below 1 (Light's Intensity, 0 to 1000 by 0.05). A narrow Inspector
shows only the box.

**Ranges in scripts:** `range(value, min, max, step)` in Lua, since the editor reads the table without running the script
and a comment is easy to break; `[Range(min, max)]` in C#, as in Unity; `AYANA_PROPERTY_RANGE` in C++, a macro of
its own because one with optional arguments isn't portable to MSVC. The range is part of the declaration
(`scripting::PropertyDecl`), not of what scenes save.

**While playing,** the Inspector showed the scene's values, and a change reached a script only when it was next loaded. Now it
shows and sets the running script's own. For C# and C++ through two optional entry points (`ayana_set_properties`,
`ayana_get_properties`): a module built before them still runs, without this.

## D-316 The Hub's violet in the whole editor (2026-12-22)

The owner asked for the Hub's softer violet (`#9184EE`, its buttons and window line) instead of the stronger `#7C5CFF` on
active tabs, buttons, checkboxes and the highlighted menu row. `brand` is that color now, and so is the Violet accent
preset. On light gray it's `#7A6CE0`, the shade the Hub uses there for lines: `brand` also colors the active tab's title,
which couldn't be read in the lighter one. The logo keeps its own violets.

## D-315 Menus like Unity's, on every system (2026-12-22)

The owner asked for menus and submenus like Unity's on macOS, and for the same on Windows and Linux. This replaces the
look of D-314's menus; there's still one piece of code for all of them.

**Look:** frosted (what's behind shows through, blurred), 10 px corners, 24 px rows, the shortcut in the system's own
symbols, and the row under the mouse in the brand violet. That's a new exception to D-086. On Windows and Linux the
editor draws exactly the same menus, with that system's shortcuts (Ctrl+D) and words (Show in Explorer). Using each
system's own menus was the alternative: they can't be the same everywhere, or be checked.

**The blur** (`shaders/ui_blur.slang`) is the UI under the menu, drawn at a quarter of the size and blurred twice, only while
a menu is open. A menu in its own window, or without a blur, is opaque.

**Delete and Remove** aren't red anymore, as in Unity: both undo, and a red row in every menu draws the eye to the wrong one.

**Contents:** grouped as Unity groups them, with only what works in Ayana (D-091). New: Paste as Child, Invert Selection, Select
Children, Find References In Scene (any component's fields, through reflection), Empty Parent, Move to View, Align with
View, Move to Closest Grid Point, Reset for each part of the Transform; Copy, Paste and Reset for a component and for one
property. Not there, since Ayana doesn't have them: Isolate, Export Package, asset presets.

**The Scene view** has a menu now. The right button also turns and pans the view, so the menu opens on a short click
where the mouse didn't move. For the same reason a flat view turns into perspective when the mouse moves, not on the press.

## D-314 One design system for the panels and menus (2026-12-22)

The owner asked for the panels and menus to be consistent. Panels had grown their own row heights, text sizes, empty
messages and ways to show a selection, and there were three kinds of menu.

**Menus:** every menu, submenu, context menu, menu bar menu and dropdown list is drawn by one piece of code
(`ui::beginPopup`, `ui::beginCombo`): the Hub's colors and 3 px corners, 28 px rows, Inter 13. That's between the two sizes
there were: 32 px and 14.5 were too tall for a context menu of twelve rows. A menu keeps room for icons and checks at the
left only when a row has one. Delete and Remove are red. A menu opens below its button, or on the side with more room;
it used to open at the mouse, over the button. The Hub is a page of its own with larger text, and keeps its own menu.

**Text:** 12.5 for all rows, labels, fields and buttons, 13.5 for an object's name and an empty panel's title, 11 for
captions, mono 11.5 for numbers and code. Panels no longer add or take away half a point.

**Rows:** 22 px with a 14 px indent in the Hierarchy, FileSystem, Assets and History, with the same chevron, icon and
label places. A selected row is filled and outlined in all of them.

**First line:** search boxes, buttons, filters and the view switch are 24 px in every panel.

**Fields:** dropdowns have a thin chevron instead of a filled arrow box, the text starts where the numbers do, and a row
with a checkbox is as tall as the others. Tag is one field like Layer.

**Empty panels:** an icon, what's missing, what to do, and the button that does it, in the middle (`ui::emptyState`).

**Sprites** have a picture icon. The empty square looked like an unchecked checkbox beside the real one.

## D-313 The top bar, simpler (2026-12-22)

The owner asked for a plainer bar, closer to Unity's. This replaces the bar's part of D-024, D-080 and D-082.

**Left:** the Ayana logo in place of the "A", as large and as close to the window buttons as in the Hub (D-309), then
the project / scene button. Its menu has the look of the Hub's menus and holds what's used from anywhere: Switch Scene,
New, Open, Save and Save As; Project Settings, Build Game and Show in Finder; Switch Project (the recent ones, Open
Project) and the Project Hub. The scenes and the recent projects are submenus, so the menu stays short in a big project.

**Center:** only Play, Pause and Step, on one gray with one icon color. The accent marks what's on. While playing, Play
shows Stop's square, because that's what a click does.

**Right:** search is a button that opens the command palette. The AI button shows Assist until its own feature comes: a
button that does nothing would go against D-091. History opens in a window of its own, also when it was docked, and can be
docked again. The Layout button has the layouts and their commands.

**Moved:** 2D is a button on the Scene view's toolbar (as in Unity; also View and the 2 key). Save, Undo and Redo are in
the menus and on the keyboard. The panel areas are in View (Cmd/Ctrl 1-3). The OS, graphics API and GPU are in
Preferences > Platforms & SDKs.

**Layouts:** 2 by 3, Tall and Wide are new. There is no "4 Split": it needs four Scene views, and the editor has one. A
layout loaded from a file joins the saved ones under the file's name and never replaces one. Deleting a layout and Reset
All Layouts ask first, since they can't be undone.

## D-312 Corners of at most 2 px inside panels (2026-12-22)

**Choice:** Everything inside a panel, menu or dialog has corners of at most 2 px. That covers buttons, inputs,
chips and key caps, cards (Assist blocks, Preferences cards, the font detail), asset tiles, the Scene view's
chips, Tile Palette buttons, Console count badges, the panel header's icon buttons, the Command Palette's
filter chips, switches (now with a square knob), checkboxes and hover backgrounds. The tokens in
`editor/app/Theme.h` (`radiusButton`, `radiusInput`, `radiusChip`, `radiusSmall`, `radiusOverlayChip`,
`radiusPill` and the new `radiusCard`) are 2. Places that drew their own pill shape or a fixed 3 to 15 px now
use those tokens.

**Not changed:** panels, menus and dialogs keep 6 px corners, and the Scene and Game view pictures follow
their panel's corner. Search boxes stay fully rounded pills (D-080), as the owner asked. The Project Hub keeps
its own 3 px corners (D-303). The miniature editors on the Preferences theme cards keep their rounded panels,
because they show panels.

**Why:** The owner asked for a crisper look: at most 2 px corners for items inside panels.

## D-311 No scripting language on the New project page (2026-12-22)

**Choice:** The New project page no longer asks for a scripting language. New projects don't write `scripting =`
to project.ayana. Older projects that have the key still load, and the key is ignored.

**Why:** The choice did nothing: nothing ever read it. A project can mix scripts in any language (Lua, C#, C++ and
others through the C ABI), so one language per project would be a false limit. The owner chose to remove the row
rather than make it a default.

## D-310 Paths in the system's monospace font (2026-12-22)

**Choice:** The editor draws paths in the platform's usual monospace font. In the Project Hub that means the project rows' paths, the
Location and Remote fields, the "Creates ..." line, and the Open project list. That is SF Mono on macOS,
Cascadia Mono or Cascadia Code on Windows, and DejaVu Sans Mono or Ubuntu Mono on Linux. The editor reads the font
from where the system keeps it (`fonts().path`, `editor/app/Fonts.cpp`). The other panels use it for paths too,
through `ui::PathFont`: asset tooltips and drag previews, the Animator's file, the script-reload popup's files, the
font picker's File row, Project Settings' start scene, and the script and image editor commands in Preferences. If none is there (for example Windows 10
without Cascadia), it uses the embedded JetBrains Mono. Other monospace text (logs, numbers, code) stays JetBrains
Mono.

**Why:** The owner asked for these fonts. SF Mono and Consolas can't be shipped with Ayana, so they're loaded from
the system rather than embedded.

## D-309 A slightly thicker window border, and the logo next to the window buttons (2026-12-22)

**Choice:** The violet line around the splash and the Hub is 1.5 points wide (was 1); it still follows the window's
rounded corners. In the Hub's title bar, the logo is 21 points tall (was 18) and sits 14 points after the last window button. The Hub hides the zoom
button, so `titleBarLeftInset` now measures from the last button that is shown.

**Why:** The owner asked for both.

## D-308 White on violet, focus glow, taller controls, choice buttons and Git for new projects (2026-12-22)

**Choice:**
* **White on the accent:** Text and icons on violet buttons (`onAccent`) are white in both themes. This replaces the
  dark text of D-305.
* **Focus:** A text field's or the search box's border eases into the accent with a soft 3 px glow while it's being
  typed in, and back out after.
* **Size:** Hub buttons are 28 px tall (was 26) and fields 30 px (was 28).
* **Status text:** "N projects", "Ayana x.y.z" and the Templates page's "Selected: ..." are medium weight, 13 pt.
* **Choices:** The scripting language and 2D / 3D are a row of separate buttons. The chosen one has a light violet
  tint (`selectedTint`) and a violet border; the others use the field colors.
* **Git:** New project has "Initialize a Git repository" (off by default). When it's on, an optional "Remote
  repository" field appears. On create, the editor runs `git init -b main` (plain `git init` on older Git), writes a
  `.gitignore` (Library/, Build/, system files), makes an "Initial commit", and adds the remote as `origin`. Nothing
  is pushed. A step that fails (Git missing, no Git identity) is logged, and the project is still created. Git runs
  through a new `Platform::runProcess`, which waits for the program and returns its exit code and output.
  `--debug-hub` checks the repository, `.gitignore` and origin wherever Git is installed.

**Why:** The owner asked for all of these.

## D-307 Simpler New and Open pages, tab buttons and a rounded search (2026-12-22)

**Choice:**
* **New project and Open project:** The header (back arrow, title, subtitle and its line) is gone; the page starts
  with its content. The footer's Cancel is now Back, and Escape still leaves.
* **Open project:** The Project folder field is gone. A folder comes from a drop, Browse folders... or a click in
  the found list, and a line under the drop area says whether it holds a project.ayana, with its path. Enter opens it.
* **Projects and Templates:** Two buttons instead of one segmented control. The shown one is in the accent, like
  New Project; the other looks like Open....
* **Search:** The Hub's search box is fully rounded, with a search icon, "Search projects..." (or "Search
  templates...") and a ⌘K keycap (Ctrl K elsewhere) while it's empty. ⌘K focuses it.

**Why:** The owner asked for all of these, with a mockup of the search box.

## D-306 The splash redone with the owner's artwork (2026-12-20)

**Choice:** The splash follows the owner's design (`Ayana_Splash.svg`, 920 x 600), scaled to a 644 x 420 window
(70%; the owner asked for a smaller window). Everything on it scales with the window; the version text stays at
least 11 pt. Its background is `editor/assets/branding/splash-background.jpg` (1840 x 1200, embedded): the
owner's wallpaper with the design's vignette, corner shade and logo glow already in it. On 2026-12-22 the owner replaced the wallpaper
with a less purple version (deep blue, violet only in the beam, rune and crystals), so the logo stands out. The official logo, "Game
engine and editor" and the version (bottom right) are drawn live over it, so they stay sharp. The tagline and version
colors are Hub tokens (`splashText`, `splashVersion`). The loading line is gone. The design's gradient border is
replaced by the Hub's 1 px violet line, which follows the window's rounded corners (D-305). The splash uses the same
picture in both themes. This replaces the card part of D-303. The rules for when the splash shows are unchanged.

**Why:** The owner supplied the artwork and asked to remove the loading bar.

## D-305 Small buttons, tighter fields and a violet border in the Project Hub (2026-12-20)

**Choice:** The owner asked for Visual Studio-like dialogs:
* **Buttons** are 26 px tall with 13 pt medium text. The footer buttons are 100 px (Cancel) and 120 px (the page's
  action).
* **The primary color** is the soft violet #9184EE (sampled from the owner's screenshot), with dark text on it. A
  disabled primary button is the violet at 40 % with dimmed text. On light gray, lines and the chosen row's bar use
  a darker #7A6CE0 so they show.
* **Text fields and search** are 28 px tall, with 8 px of padding at the left and right.
* **A 1 px violet line** runs around the Hub and the splash (`HubColors::windowBorder`). It's drawn last, over
  everything in the window. It follows the window's rounded corners (`Window::cornerRadius()`), and so does the
  editor's 2 px play-mode frame; otherwise macOS cuts both off at the corners. AppKit has no public query for the
  radius, so it's 16 pt from macOS 26 on (measured on the owner's screenshots) and 10 pt before; 0 in fullscreen and
  on other systems.
* **The green zoom button** is hidden while the window can't be resized (the Hub), since it does nothing there.
* **Quieter outlines:** the gray borders and lines (fields, buttons, cards, rows, dividers, the drop area) sit close
  to their background: much closer in light gray (#D8D8DD on #E4E4E8), a little closer in dark gray (#38383E).

## D-304 Motion in the Project Hub (2026-12-20)

**Choice:** The Hub animates, all with an ease-out cubic. The timings are tokens in `kHubMotion` (`Theme.h`).
1. **Pages:** Projects ↔ Templates, New project and Open project slide 28 pt and fade in over 0.18 s. Going
   forward (to Templates, New, Open) they come from the right; Back and Cancel come from the left.
2. **Splash to Hub:** The splash fades out over its last 0.2 s, and the Hub fades in over 0.25 s. The window can't
   animate its size (SDL resizes at once), so the contents fade.
3. **Segmented controls:** The chosen tab's background slides to the new tab (0.16 s): Projects | Templates,
   C# | C++ | Lua and 2D | 3D.
4. **Hover and selection:** Rows, cards, buttons, tabs and menu items blend colors over 0.1 s.
5. **Menus and tooltips:** The ⋮ menu, the theme menu, the Sort menu and tooltips fade in and grow from 96 % over
   0.12 s, from the corner they open at.
6. **Lists:** The rows and cards of a page that has just come rise 6 pt and fade in, 20 ms apart.
7. **Reduce motion:** With macOS's Reduce motion setting on, everything is instant.

**How:** Dear ImGui redraws each frame, so a value computed from time is an animation. Every Hub color goes through
`col()`, which multiplies it by the current fade. ImGui's own widgets get the same value as `ImGuiStyleVar_Alpha`.
Menus grow by scaling their draw list's vertices. Checks, screenshots and timed runs are instant, so their pictures
don't depend on timing; `--hub-motion` turns animation on for them.

## D-303 The splash screen, a centered Hub, and 3 px corners (2026-12-20)

**Choice:**
* **Splash:** When a person starts the editor into the Project Hub, a 560 x 340 card comes first for 1.6 seconds.
  It shows the official logo, "Game engine", a loading line and the version, and the macOS window
  buttons are hidden. It's skipped for `--debug-*` checks, `--screenshot`, `--frames`, `--frame-stats` and
  `--no-splash`. It never shows when the editor opens a project directly, or when Close Project returns to the Hub.
* **Centered:** The splash and the Hub open in the middle of the screen, and so does the editor when it takes its
  size back from them.
* **Corners:** Every corner in the Hub (cards, rows, fields, buttons, chips, menus, tooltips, pictures) is at most
  3 px, through one constant (`kHubRound`). The mockups' 6–8 px radii are overruled.

**Why:** The owner asked for all three.

## D-302 The official logo (2026-12-20)

**Choice:** `editor/assets/branding/` holds the owner's official logo. `logo-full.svg` has light text for dark
backgrounds and `logo-full-light.svg` has dark text. Their background rectangle is left out so they sit on any
color. `logo-mark.svg` is the "A" alone. `logo-wordmark*.svg` are tight crops of the full logo, which the Hub's title
bar shows in place of the "A" plus Space Grotesk text. The PNGs are rendered from the SVGs with resvg.

**Why:** The owner supplied the logo and asked for it to be used. The official mark uses a mask and a blur filter.
The old note that the SVGs avoid filters no longer holds, and programs that ignore filters only lose the soft shadow.


## D-299 Sprite mesh deformation (2026-12-19, TODO 4.24)

* **A Sprite Skin component**, next to a Sprite Renderer: a mesh over its picture and bones that bend it, each point
  following up to four bones by weight. Bones lie on the picture in the sprite's own units (its pixels over Pixels/Unit,
  from its middle, +Y up): a start, an angle, a length, and the bone they hang from, which comes before them in the list.
* **Make Mesh follows the outline.** The opaque pixels (above Outline Alpha), grown by a quarter of Detail so the outline's
  straight runs still go around every pixel, are traced into loops, which are cut into points Detail pixels apart; a grid
  of points fills the inside, half a step from the edge at least. They're joined by Delaunay triangles (Bowyer-Watson, in
  doubles, each point nudged by a thousandth of a pixel the same way every time, so that the grid's lines and circles don't
  meet), and triangles whose middle or edges cross a gap are dropped. A few thousand points at most: Detail grows on big
  pictures.
* **Weights:** Auto Weights gives each point the four nearest bones, by 1 / distance^4 to the bone (softened by a twentieth
  of a bone's length). Until weights are painted they follow the bones as they're placed; once painted, only Auto
  Weights redoes them. Painting adds to a bone's weight and shares the rest out among the others as they were; taking
  it all away from a point gives it to the nearest other bone.
* **Posed with the 3D path's code.** The bones become a Rig (a node and a joint each, the joint's rest where the bone lies),
  so a clip's tracks become a ModelClip and sampleClip, blendPose, nodePlaces and skinning do the rest, as for models.
  Points are skinned on the CPU (a sprite has a few hundred), and drawn by the sprite pass: a record a triangle corner in the
  sprites' ring and a second vertex shader, so sorting, sorting layers, 2D lights, normal maps and 2D GI take them as any
  sprite.
* **Clips:** an .anim can hold bone tracks, `turn = Arm : 0 0, 0.5 30, 1 0` (degrees from rest), `move` (in the parent's
  units) and `stretch` (times its size), with `seconds` for its length. A clip with tracks and no grid or frames lines
  leaves the picture alone; one with both does both. The Animator 2D plays them as it plays frames; changing state fades
  the bones over 0.15 s, where frames change at once. Keys turn the short way round: more than 180 degrees takes two keys.
* **Scripts:** `entity:turn_bone(bone, degrees)` turns a bone on top of its clips until it's set again (0 gives it back).
* **The editor:** the Inspector's Make Mesh, Auto Weights, a Bones tool (drag to add one hanging from the selected bone,
  drag an end to turn and stretch it, a start to move it and those under it; Delete removes it and those under it) and a
  Weights tool (a brush; Alt takes away), and its own list of bones, since the generic list's remove would leave weights
  pointing at the wrong bones. The Animator panel edits a clip's tracks as text, its timeline runs over a bone clip's
  seconds, and the selected object shows the pose at the playhead. Three theme tokens, the same in every theme:
  `gizmoBone`, `gizmoMesh` and `gizmoWeight`.
* **The Reef sample** writes its meshes as grids over the opaque pixels (`tools/samples/gen_reef.py`), so the script stays
  the whole recipe; its weights are made as Auto Weights makes them.
* Tested: the mesh covers every opaque pixel and nothing between two shapes; weights add up to 1, paint and survive a
  removed bone; tracks read and write; a clip bends points where the bones take them, fades, and a script's turn adds on
  (no GPU); a bent sprite drawn among quads (Metal and Vulkan); `--debug-skin` makes a mesh, adds a bone, paints, removes
  bones, each one undo step, and previews a clip.
* Not done: Spine import (its license), inverse kinematics for 2D bones, meshes edited point by point, keying a pose from
  the Scene view (tracks are typed), and per-frame meshes for sprite sheets (one mesh, the frame it was made on).

## D-298 Simulated pixel worlds (2026-12-19, TODO 4.23)

* **A Pixel World component** (Width, Height, Cell Size, Terrain, Seed, Break Speed, Fire Spread, Order): a grid of cells,
  each empty, stone, sand, water, wood, fire or smoke. Sand falls and piles; water falls and spreads; fire catches on
  wood, burns down into smoke and goes out in water; smoke rises and thins; stone and wood stay put. Hills (stone, dunes,
  a lake, trees of wood) or Empty, the same for the same seed. The cells are made from those settings, in the editor
  too, and aren't saved: a game changes them as it plays.
* **Stepped 60 times a second, on worker threads,** in chunks of 64 x 64 cells, only those where something moved last
  step (or next to one). Row by row from the bottom, so what's below has always moved first; in each row the even chunks
  at once, then the odd ones, so no two neighbors run together. A cell moves once a step (a stamp says so); falling
  goes up to 8 cells a step while the way is open.
* **Water in a pool spreads instead of standing:** when the cell below has just been emptied (its stamp is this step's),
  water goes out to the side first if that was empty already. Else, stepping from the bottom, every cell of a standing
  column followed the one below it down and only the bottom row ever spread.
* Found by measuring, not guessing: stepping chunk rows in a chessboard's order let a row stepped first sit on one
  stepped after, so streams stalled at every other chunk row and heaped up in the air.
* **Drawn as one texture,** RGBA8, into which the chunks whose pixels changed (a count each) are copied through a
  staging ring; then drawn as a sprite among the others, by Order.
* **2D physics:** a static body for each chunk, of its solid cells in blocks of 2 x 2 outlined (stone, wood, and sand
  that rests on something: a pouring stream is no pillar), made again when they change, 24 chunks a step at most. A
  dynamic body that was moving faster than Break Speed and all but stopped against the world breaks the stone and wood
  where it hit into sand.
* **Scripts:** `entity:paint_cells(point, radius, material)` and `entity:pixel_at(point)`.
* **Measured** on an Apple M5, Release: a step of 1024 x 1024 with sand pouring in eight places, 2.1 ms on average,
  3.4 ms at worst; the Sandfall sample runs at a median 8.2 ms a frame, all of it.
* Tested: sand falls and piles keeping every grain; water spreads flat; fire burns wood away and goes out, water puts
  it out; the same seed, the same world; at rest most chunks sleep; a body stands on stone and breaks it when dropped
  from high (no GPU); drawn as its cells, a changed chunk copied in on the next frame (Metal and Vulkan).
* Not done: cells pushed by bodies (they only break them), heat and gases besides smoke, a brush in the editor, and
  saving a world as it is.

## D-297 2D global illumination (2026-12-19, TODO 4.22)

* **A Global Illumination 2D component** (Intensity, Bounce): emissive sprites light what's around them, the walls (the
  Shadow Casters 2D, of tiles and objects) stop that light, and a wall the direct 2D light falls on gives some of it back,
  in the wall's color: one bounce. Added to the 2D light buffer, which the sprites already multiply by.
* **Radiance cascades** (Alexander Sannikov's) at the light buffer's size. First, three small drawing passes: the casters'
  outlines as fans of triangles, added up (odd: inside, so any outline, however hollow, fills right without
  triangulating it), the sprites unlit (the walls' colors), and the emissive ones. Then in compute: the scene (what each
  pixel gives off, and whether it stops light); a jump flood at half that size, for the distance to what stops light; up
  to seven cascades from the top down, each with probes twice as far apart as the last and four times the rays over
  four times the distance, its misses filled from the four probes above; and cascade 0's light added to the buffer.
* **What made it fast enough:** cascade 0's probes 4 pixels apart (2.5 ms to 1.1 at 1080p); the flood at half size
  (0.8 ms to 0.2), its distances off by up to a pixel and a half, so near anything the rays ask the scene itself, in
  small steps. Reading through the texture cache rather than as storage made no difference here.
* **No light through walls:** the last step leaves out a probe that a wall stands between it and the pixel, so a wall
  thinner than the probes are apart still stops light; a pixel inside a wall takes the light of the first open probe
  each way along the axes, fainter the deeper it is (as the 2D lights light a caster's near half).
* **Measured** on an Apple M5, Release, 1920 x 1080: 1.3 ms a frame on the GPU, all of it. Tested on Metal and Vulkan: a
  glowing sprite lights the floor, less further off; not through a wall; a lit red wall tints the floor beside it.
* Fixed on the way: on SPIR-V, Slang's SV_VertexID doesn't count a draw's first vertex (Metal's does), so the first
  occluder corner comes in the uniforms and the draw starts at 0.
* Not done: the corners where walls meet stay dark inside (no open probe straight along an axis), the light of sprites
  that move in front of others (all sprites count as the walls' color where a wall is), and more than one bounce.

## D-296 Procedural content tools (2026-12-19, TODO 4.21)

* **Scatter and Road components,** evaluated into ordinary objects under their owner, each marked Generated (a hidden
  component). They're saved with the scene, so a game shows them without working them out, and Generated says what to
  replace when the rules change.
* **A Scatter** places things over the ground in a box about its object, rule by rule. Each rule gives a model (or a
  built-in mesh in a color), a density, a spacing, the slopes and heights it may stand on, a size and a random scale,
  whether it leans with the ground, and how far it sinks. It tries once in each cell of a jittered grid of 1 / density,
  from where in the grid and the seed, so the same rules always place the same things, with the same ids. "Painted
  Only" keeps it to the cells painted with the Scene view's Scatter brush (Paint in its Inspector; Alt erases).
* **A Road** follows a Catmull-Rom curve through its points, cut into pieces of Step, each laid on the ground; fences
  stand along both sides, posts every Fence Spacing (a model, or a post in the fence's color) with rails between.
* **Made again when they change:** a hash of the rules and of where the object is (floats to a ten-thousandth, so a
  file read back or another machine hashes the same) is kept as Built. In the editor, one that no longer matches is
  made again before the frame's undo step closes, so the change and what it placed are one step, which undoes and
  redoes exactly. In a scene just opened (a sample written without them), it's part of opening: no step, nothing to
  save. In a game, one whose rules a script changed is made again on the colliders below.
* **The ground is asked for,** so that each place gives its own: the editor's meshes (every mesh but what was placed),
  and a game's colliders (Physics 3D's raycast).
* Tested: the rules are kept (slope, height, spacing), the same each time, again when a rule changes, painting keeps
  to the painted cells, a road lies on the ground with fences on both sides, and saving does not make them out of date
  (no GPU); and in the editor (`--debug-procedural`, the Countryside sample): placed on opening without an edit, a
  rule's change, painting and a road's move each one undo step that undoes and redoes. The brush's own mouse handling
  isn't driven by the check; painting is, through the cells it sets.
* Not done: scattered things kept off roads and each other's owners, rules that read a texture or a painted weight
  rather than painted cells, intersections where roads meet, and the same rules from a script as a function.

## D-295 Hair (2026-12-19, TODO 4.20)

* **A Hair component:** Strands, Points along each, Length, Scalp Radius, Coverage (how far down the scalp they grow),
  Stiffness, Width, Root and Tip Color, Curl, Wind and Gusts. The strands grow from the top of a ball about the object
  (+Y up), spread evenly by the golden angle; on an object under a Joint Follower on the head, the hair goes with the
  head.
* **Moved in compute, as TressFX does:** a thread for each strand steps its points by Verlet with gravity and the air's
  drag (each point pulled toward moving with the wind, which comes and goes along the head by Gusts), drawn back toward
  the shape it grew in (more near the root, by Stiffness), kept out of the scalp's ball, then held to its segments'
  lengths from the root out. Its root goes where the scalp is each frame, so the strands swing as the head moves.
  Once a frame however many views draw it; still while the game isn't running.
* **Drawn as thin ribbons** facing the camera, a segment each, in one draw by the corners' numbers (one instance a
  segment, 300,000 of them, cost more); lit along the strand (Kajiya and Kay): light across a hair by the sine to it,
  and two highlights, one shifted toward the root, the other toward the tip and tinted by the hair; darker toward the
  roots, where strands shade each other.
* **Measured** on an Apple M5, Release, 1280 x 720: 20,000 strands of 16 points, 1.78 ms a frame on the GPU, moving
  and drawing (the Breeze sample runs at a median 8.2 ms a frame at full window size, the whole frame).
* Tested on Metal and Vulkan: a head of hair drawn in its colors that follows the head when it moves, and whose tips
  the wind blows downwind.
* Not done: strands meeting the body (only the scalp's ball), shadows from and onto hair, strands touching each other,
  and hair styles from a model's own guide curves.

## D-294 Fluids (2026-12-19, TODO 4.19)

* **A lake: Water 3D,** a height field across its object's X and Z (Size, Resolution, Wave Speed, Damping, Push, a
  material and Opacity). The wave equation on its grid, stepped short enough for waves to cross half a point a step, its
  edges reflecting, its waves dying down; a little smoothing of how its points move keeps a single point's push from
  ringing at the grid's own size. What has a Collider 3D pushes the water by how much deeper (or shallower) it's in it
  than it was the frame before (a box by its footprint, turned as it is; a ball by its depth at each point), at most a
  quarter of a unit a frame; what was in it from the start (its bed, its banks) pushes nothing. Worked out on the CPU,
  drawn as a see-through sheet through the cloths' path (D-292), which now takes an opacity.
* **A pour: Fluid,** particles poured from a spout into a basin open at the top (Basin, Max Particles, Particle Size, Pour
  Rate, Spout, Spout Radius, Pour Velocity, Color), moved on the GPU by position-based fluids (Macklin and Müller): each
  frame they move by their velocity and gravity; a grid of cells of the smoothing radius is made again by counting, a
  prefix sum in one group and a scatter; their places are copied into that order, so neighbours lie together in memory
  (13.9 ms to 4.6 ms for 50,000); four rounds push apart those packed tighter than water at rest (a free surface: none
  pull together), each move at most half a radius; their velocity is what they moved, at most 6 units a second, with a
  little of their neighbours' (viscosity). The smoothing radius is four particle radii, the density at rest is worked out
  from a lattice at the spacing they start with, and the relaxation from its gradients, so it holds at any size.
* **Drawn as one surface** in screen space (van der Laan, Green and Sainz): each particle a sphere facing the camera, the
  nearest one's distance kept for each pixel; those distances blurred in two passes that don't blend across edges; then
  shaded from the normals of the blurred distances (the sun, the sky in it by Fresnel, the water's color) over the
  scene, which hides it where the scene's depth is nearer (the scene pass keeps its depth when there are fluids).
* **Measured** on an Apple M5, Release, 1280 x 720: 50,000 particles poured into a basin, 4.6 ms a frame to move them and
  3.2 ms to draw their surface. All of them end in the basin. (It said "settled, its top 0.47 above its floor"; they weren't, see D-444.) (The renderer
  reports how many, how many are in their basin, and the highest and lowest, a few frames late).
* Tested: the lake is still until something goes in, waves spread from there and die down, and it's drawn see-through
  (no GPU); a pour of 6,000 stays in its basin, on its floor, below its rim, and shows in its color (Metal and Vulkan).
* Not done: particles that meet colliders (the basin is the only box they know), bodies floating on the lake, foam and
  spray, and the light the surface bends (it's tinted, not see-through).

## D-293 Destruction (2026-12-19, TODO 4.18)

* **A Breakable component,** next to a Collider 3D: Pieces, Seed, Strength (how fast a hit must be to break it, units a
  second), Reach (how far around a hit pieces come loose) and Dust (an object with a Particle Emitter 3D, puffed where
  it breaks, and how much). Until it breaks it's the one body its collider makes.
* **Cut by Voronoi cells:** the convex hull of what it shows (a cube, a sphere, the rock, or a model's meshes), at its
  scale, cut around random points inside it, each cell the hull clipped by the planes halfway to the others: convex
  pieces that fill it (a unit test checks their volume adds up), each its own convex collider. Cut once for each shape,
  scale and seed, the first time one breaks; the plan said at import, and that waits for import settings on models,
  since the same cut serves every object that shows the shape.
* **Breaking where it's hit:** a contact faster than its Strength (or `e:break_at(point, push)` from a script, in Lua,
  C# and C++) takes its body away and puts a body for each piece in its place. On a body that stands still (a wall), the
  pieces within Reach of the hit fall and the rest keep standing, as static bodies that can come loose later: each hard
  hit breaks more. A body that moves (a crate) comes apart whole, keeping its velocity. Loose pieces are pushed away from
  the hit and along what hit it. Each piece's collider is 3% smaller than its cell, so pieces don't start pressed into
  their neighbours (they held loose ones fast).
* **Dust:** `e:emit(count)` now works for a Particle Emitter 3D too (next frame, on top of its rate), and a break moves
  the dust's emitter to the hit and asks for its Dust Amount.
* **Drawing pieces:** a DrawItem can carry a mesh made while the game runs; the renderer uploads it the first time it
  sees its key and lets it go when it hasn't been drawn for a while. A broken object draws its pieces instead of itself.
* Tested without a GPU: the pieces fill the shape; a ball breaks a wall where it hits it (on its side of the wall), the
  pieces fall onto the floor and lie still while the rest stands; a slow landing doesn't break a crate, a script does,
  whole, with dust where it broke. On Metal and Vulkan: meshes made while running are drawn where their pieces are.
* Not done: joints between pieces (the plan's way of holding them, here simply standing until hit), pieces without
  support falling on their own, pieces breaking again, and concave shapes cut along their own surface (their hull is).

## D-292 Cloth (2026-12-19, TODO 4.17)

* **A Cloth component** makes a sheet that hangs from its object (a cape, a flag, a curtain): Size, Columns and Rows of
  points, which edge is Pinned (the top edge, the top corners, or the left edge for a flag), Stiffness, Wind (a velocity
  in the world) with Gusts, Thickness, and a material. It hangs down the object's -Y across its X.
* **A Jolt soft body** for each, while 3D physics runs: edge, shear and bend constraints from its faces, a long range
  attachment so it doesn't stretch, and air damping. Its pinned points are skinned to the object through Jolt's skinning
  constraints, so they go where the object goes each step. Under a Joint Follower on an animated model (TODO 3.8) that's
  a joint: the cloth follows the animation. It collides with colliders, and with moving bodies (a kinematic capsule
  following the character's spine is its back); the character's own controller body too. Not with itself.
* **Wind** draws each free point toward the wind's velocity, a little each step, and gusts make it come and go.
* **Drawn as a mesh of its own:** the scene hands the renderer the points (where physics left them, or at rest when it
  isn't running); the renderer writes its vertices again each frame, normals from the points around each, and draws it
  from both sides, with shadows. Global illumination doesn't take it for a solid block.
* Tested without a GPU: it falls from level and hangs, its edge where its object is; follows its object; drapes over a
  box; blows out downwind and lifts; a body of a character's size moving through it pushes it aside. On Metal and Vulkan:
  drawn where its points are, from both sides.
* **Painting** where it's pinned (the plan's approach) waits for a vertex painting tool: three ways to pin cover capes,
  flags and curtains. Not done either: cloth from a model's own mesh, collisions with itself, tearing.

## D-291 Motion matching (2026-12-19, TODO 4.16)

* **A Motion Matching component,** next to an Animator 3D, moves a character by picking, every tenth of a second, the
  moment of a library of motion whose pose is nearest to the one showing and whose path ahead is nearest to where its
  Desired Velocity asks it to go. Scripts set Desired Velocity (from the stick, say); the character turns, starts and
  stops as the library's figure did, and the object moves by that figure's motion (or its Character Controller 3D does).
* **The library is made from three clips** of the model, standing, walking and running in place: an hour of it by default,
  a figure following a seeded program of starts, stops, turns and changes of pace with limited acceleration and turning,
  its legs at the pace of the blend of walk and run that matches its speed. There is no hour of motion capture in the
  repository, nor one whose licence would let it be: any model with those three clips makes its own, on a worker thread
  (0.5 s for an hour in Release on an Apple M5; until then the Animator 3D plays its clip). Capture clips as a library
  are a later step.
* **Features as Clavet's and Holden's:** where the feet are and how they move, how the hips move, and where the figure
  will be and which way it will face a third, two thirds and a whole second ahead, in its own space; each less its mean,
  over its spread, and weighed (the path most). The asked-for path comes from a spring from the velocity it has to the
  one asked for (Responsiveness: the seconds to get halfway).
* **The search** compares a query with every frame, skipping groups of 16 frames and of 256 whose bounds can't come
  nearer than the best so far, starting from the frame showing. An hour (108,000 frames) is searched in 0.30 ms on
  average and 0.89 ms at worst on an Apple M5 in Release; once a tenth of a second, that's about 0.05 ms a frame. It
  moves to the found frame only when it's somewhere else and a tenth better, fading over 0.2 s.
* Tested without a GPU: the search finds what looking at every frame finds, comparing fewer; a figure stays when asked
  for nothing, walks at about the speed asked, turns to face a new way within 2.5 s, and stops within 1.5 s.
* Not done: a library from capture clips, inertialization instead of the cross-fade, and a tool to look through the
  library in the Animator panel.

## D-290 Real-time global illumination (2026-12-19, TODO 4.15)

* **A Global Illumination component** sets a box of probes around its entity (Size, Spacing, Intensity). Each probe keeps
  the light reaching it from every side as nine spherical harmonics, and how far it sees each way as an 8 x 8
  octahedral map of the distance and its square, as DDGI does. The mesh shaders take their ambient light from the eight
  probes around a point, each weighed by how near it is, whether it's in front of the surface, and Chebyshev's bound on
  whether it can see the point. That replaces the flat sky and ground ambient (and the sky picture's light from all
  sides) inside the box; outside it nothing changes.
* **Traced in compute against a simple copy of the scene,** no hardware ray tracing: each mesh is a box (cubes, models
  by their bounds) or a ball (spheres, the rock), hit exactly, so a wall stays a wall however thin. Not
  the clusters of D-289, which the plan suggested: a few hundred analytic shapes cost far less to trace than triangles,
  and rooms built of boxes come out exactly. A grid of cells over the box lists which shapes are where, so a ray meets
  only those along it (with the grid, 300 shapes took 2.4 ms instead of 10.1); shapes reaching outside the box, the
  64 nearest, are met by every ray. See-through materials and lit sprites are left out; a spot lamp counts as a point.
* **Up to 2,048 probes a frame,** 64 rays each in a new random turn each time, lit at what they hit by the sun and the
  lamps (with shadow rays) and by the probes themselves, which is how light bounces more than once over the frames.
  Each keeps 92% of what it had. Moving the sun changes the bounced light most of the way within a second (tested).
* **No light through walls:** a probe in a shape or on its surface says nothing, and a point that no probe can see gets
  none, rather than the little that a probe beyond the wall would have given, scaled up to the whole of it. A room
  closed by walls 0.2 thick is black inside in sun outside; a window lets light in (tested, Metal and Vulkan).
* **Cost** on an Apple M5, Release: 2.4 ms a frame on the GPU for 10,086 probes (2,048 a frame), 300 shapes and a lamp.
  The Atrium sample runs at a median 10.5 ms a frame at full window size, the whole frame included.
* Not done: probes that move away from walls instead of going quiet, the probes' light in specular reflections
  (only a rough tint), textures' colors in the bounce (a material's base color only), and more than one box.

## D-289 Virtualized geometry (2026-12-19, TODO 4.14)

* **A mesh as clusters in a hierarchy:** meshoptimizer's clusterlod (MIT, its `demo/clusterlod.h`, from the pinned
  meshoptimizer) splits it into clusters of at most 128 triangles, groups neighbours, simplifies each group and splits
  it again, level after level. Each cluster keeps its group's error and that of the finer group it was made from, with
  the spheres they're seen from. Clusters that couldn't be simplified further go with the last level.
* **Chosen on the GPU for each view:** a compute pass gives a thread to each cluster an instance might need. It draws one
  if its group, simplified, would be off by more than the allowed pixels (half a pixel, as the whole-mesh levels of detail allow, D-267) and
  the group it came from wouldn't be. The spheres grow from finer to coarser, so neighbours always agree and there are
  no cracks (a unit test cuts the mesh at many errors and finds no open edge). Clusters outside the view are left out.
  The CPU narrows each instance to the levels its distance allows, measured so it never leaves out one the GPU would
  draw. One indirect draw then draws every chosen cluster as an instance of 384 corners; a smaller cluster's surplus
  triangles collapse to a point. No mesh shaders.
* **Little goes from vertex to fragment:** the position, the normal and the object's number; the fragment shader reads
  the material. With the full set the ordinary meshes pass on, the same view took half as long again (on Apple's
  tile-based GPUs every vertex's outputs go to memory). A depth-only first pass made it slower, not faster: the cost is
  in the triangles, not in shading them twice.
* **Streamed in as needed:** the vertices and the hierarchy are on the GPU from the start; the indices are written level
  by level, the coarsest first, 4 MB a frame, once an instance comes near enough to want a finer level. Until then the
  finest that's there stands in for it (its clusters count as fine enough).
* **The built-in Rock** (`MeshId::Rock`, "Rock" in the Mesh Renderer's Mesh) is the only virtual mesh for now: 1.3
  million triangles, made on a worker thread the first time one is drawn (4 s on an Apple M5), not drawn until then,
  and shared by every renderer. A model that size doesn't belong in the repository; models as virtual meshes are next.
* **The same rock as an ordinary mesh,** cut from the hierarchy at fixed errors (82k down to 78 triangles), draws it
  where the usual path does: shadow maps (at no more detail than a texel of the cascade shows), the early depth, picking
  in the editor (a 1,280-triangle version), colliders and outlines. A material with textures, a see-through or
  double-sided one, or a mirrored rock draws that way too: only factors keep it to one draw.
* **Measured** on an Apple M5, Release, 1280 x 720, the sun's shadows on: 800 rocks, 1.05 billion source triangles,
  4.1 ms a frame (1.7 million triangles in 14,556 clusters drawn). Gliding through them for 900 frames, the frames' median
  was 4.6 ms and the GPU's 6.4 ms; 62 frames went over 16.6 ms, and in those every pass was slow at once, the plainest
  too, as it is in a scene of 800 spheres. The Boulders sample (900 rocks, full window) runs at a median 8.6 ms.
* Not done: models as virtual meshes, reading levels from disk, occlusion culling of clusters, and drawing tiny
  triangles in software.

## D-288 World streaming (2026-12-19, TODO 4.13)

* **A world is a folder of cell scenes,** `cell_X_Z.scene`, each an ordinary scene placed in world coordinates, and a
  World Streamer on an object names it, with the cells' size and how near they come in and how far they go. Ordinary
  scenes, so a cell is made and edited as any scene is: the World Streamer's Inspector shows the cells as a map, a
  click opens one, or makes a new one around them.
* **While the game runs** (Play and the player), the cells within Load Distance of what it streams around (an object by
  name, else the main camera) are read on worker threads and put into the scene one a frame, as `scene.load_additive`
  puts one, so their scripts start as usual; those past Unload Distance go, as `scene.unload` takes one. The gap
  between the two keeps a cell at the edge from coming and going.
* **A cell that went keeps how its objects were** (a copy of them, in memory) and comes back from that, not from its
  file; scripts start again on it, with their properties as they were. A `scene.load` forgets them all.
* **Cost:** the most a frame spent on it in the Expanse sample, 32 cells in and 4 out, was 0.49 ms in a Release build on
  an Apple M5 (1.7 ms in Debug); reading happens off the main thread. The player and headless runs say so in the log.
* The cells are read with the asset database, which the editor may refresh on the main thread meanwhile; it does that
  only when files change, which a running game doesn't do.
* Not done: cells at a lower detail far away (whole-mesh levels of detail already lower what's far), cells in the
  editor's own view while editing, and objects that move from one cell to another.

## D-287 GPU particles in 3D (2026-12-19, TODO 4.12)

* **A Particle Emitter 3D component,** the 2D emitter's ideas in 3D: rate and bursts, lifetimes and speeds, a cone of
  directions, gravity and drag, colors and sizes over life, a texture or a soft dot, Additive or Alpha, Lit (by the sun
  and the sky), Brightness for bloom, and Collide with a Bounce. The Create menu's Effects make 3D ones in the 3D view
  from the same presets, turned into 3D (the direction a cone, gravity in the world, twenty times the particles).
* **On the GPU, by the hundred thousand:** each emitter has a ring of particles in a buffer of its own, kept by the
  renderer by the emitter's id. The scene only says how many start this frame and where in the ring; a compute pass
  moves them all on (dead ones skipped) and then writes the new ones, each with its own random numbers from the seed
  and how many came before, so the same seed gives the same particles. Once a frame, however many views draw them.
  100,000 that move and bounce take 1.3 ms a frame on an Apple M5, the rest of the frame included.
* **Bouncing off what the camera saw:** against last frame's depth from the early pass (which then runs while any
  emitter collides), seen with last frame's camera: a particle that went just behind a surface is put on it and
  reflected about the surface's normal, from the depth around. Nothing the camera doesn't see stops them.
* **Sorted with see-through meshes by emitter,** not by particle: before each see-through mesh, the emitters further
  than it, so fire behind glass is tinted by it. Sorting each particle would cost a pass of its own; additive ones
  don't need it, and alpha ones mostly don't show it.
* Not done: lamps' light on particles (the sun and the sky only), shadows from them, sorting each particle, and
  emitting from a mesh's surface.

## D-286 The larger WOW features are planned, 3D first (2026-12-18, TODO 4.11)

* **At the owner's request,** 4.11's list is now tasks 4.12 to 4.24, in the order of
  [milestones/wow-large-plan.md](milestones/wow-large-plan.md): 3D first (particles, streaming, virtualized geometry,
  global illumination, motion matching, cloth, destruction, fluids, hair, procedural tools), then 2D (global
  illumination, pixel worlds, sprite meshes). Planned, not started: each waits for the owner to say so.
* **Without hardware ray tracing or mesh shaders,** which the RHI doesn't have and CI's software Vulkan can't run:
  global illumination traces in compute through a signed-distance copy of the scene, virtualized geometry culls clusters
  in compute and draws them with indirect draws.
* **No new library is assumed** beyond the pinned ones (Jolt's soft bodies for cloth, meshoptimizer's clusters); any
  other is asked for first.

## D-285 Gameplay rewind and ghosts (2026-12-18, TODO 4.10)

* **For the objects a script chooses,** not the scene (that's the editor's time travel, D-284): `record(seconds)` keeps,
  after each frame's physics, where the object is in the world, its turn, scale and velocity, in a runtime component
  (Rewind) that isn't saved or shown. Nothing is kept while game time stands still.
* **`rewind(seconds)` goes back through the setters scripts use,** so a body follows: its place, turn and velocity are the
  physics', not only the Transform's. What came after is forgotten, so rewinding a little each frame plays the object
  backwards, as Braid does; it isn't recorded again in the frame it rewinds.
* **Ghosts are game pictures, not debug drawing:** copies of the object's sprite where it was, `every` seconds apart,
  fading, drawn before it so they're behind it, in a shipped game too. 2D sprites only: lit 3D sprites and meshes have
  none yet.
* Lua, C# and C++ from one declaration each.

## D-284 Time travel: a paused game's last 30 seconds (2026-12-18, TODO 4.2)

* **Recorded as undo records edits** (D-036): each frame of Play, the entities whose components, parent or place changed
  since the last frame, as whole entity states through reflection; Transient fields don't count as a change. The oldest
  frames fold into a full copy of the scene underneath, so what's kept is the last 30 seconds, or less within a budget
  of about 256 MB.
* **Looking only, as the TODO says to start:** while Play is paused, the Play banner's timeline (and the arrow keys) set
  the scene as it was at a frame: the copy underneath, then each frame up to it. The Hierarchy, the Inspector (read only
  meanwhile) and both views show it. Resume, Step and Stop put the present back first, so the game goes on from now;
  going on from the past would need the scripts' and physics' own state, which isn't recorded.
* **The selected object's trail:** its places over the recording, as lines and a mark where it is in the frame shown,
  in the Play color, through the debug drawing that both views already show.

## D-283 Areas paint a level by their rules (2026-12-18, TODO 4.6)

* **As LDtk's auto-layers do,** rather than Unity's Rule Tiles: what's painted is what a place is (a forest, a meadow),
  in a hidden layer of the map, "Areas"; rules make the tiles from it. So one stroke gives ground, decorations and
  what's solid, and changing a rule's line changes what painting gives.
* **A tileset's areas are kept in its import settings,** beside its terrains (D-222), a rule a line, so each map that uses
  the picture has them, and so does a game: `terrain`, `scatter`, `edge`, `top` (the cell above the area, for side views,
  which a top-down tool doesn't have) and `solid`.
* **The same cells give the same level, in any order:** chance and which tile come from where a cell is; spacing keeps,
  of the cells near each other that want a tile, the one that draws highest, which doesn't depend on which was painted
  first. Around a change, as far as a rule can reach, what rules placed is taken away and placed again; tiles placed by
  hand that no rule places stay.
* **The editor:** the Tile Palette's pine button edits areas (add, rename, delete, a box for the rules, with what's wrong
  under it); an area's chip makes the brush, rectangle, fill and eraser paint it. One undo step each, as painting tiles.
  Scripts: `paint_area` and `area`.

## D-282 Aseprite files are read directly, and their tags are clips (2026-12-18, TODO 4.3)

* **Read from the documented format,** not through Aseprite's command line, so no one needs it installed and a game
  reads them as any picture. RGBA, grayscale and indexed; raw, compressed and linked cels; layers shown by their own flag
  and their groups', with their opacity and the cels'; Normal blending for all (other modes are drawn as Normal);
  tilemap layers left out. The cels' pixels use stb_image's zlib decoder.
* **A texture asset:** the frames side by side in rows, as near square as the count allows, and each frame where it
  is, as a texture's frames from its import settings are (D-210), which still win when there are some. Not made smaller
  by Max Size, as the frames are in its pixels; not packed with others when a game is built. The importer keeps the
  frames with the picture.
* **Pivots** from a slice with one: the one named `pivot`, else the first; a key from a frame on holds until the next.
* **A tag is a clip,** `file#tag`, made from the file when it's asked for: its frames in its direction (ping-pong goes
  back without the ends twice), each repeated for as long as it shows at the frames' common step (10 ms at least), a
  tag that repeats N times played N times, and one that repeats forever looping. Nothing is written beside the file.
* **Live:** saving the file reloads the texture as any picture does, and now drops the clips of its tags too, so the
  running game takes its frames, times, tags and pivots at once.

## D-281 Depth of field (2026-12-18, TODO 4.1)

* **Post Processing's Depth of Field, Focus Distance and Focus Range:** sharp within half the range of the focus, then
  more blurred up to Depth of Field times a hundredth of the picture's height, so it looks alike at any size. 0 is off
  and costs nothing.
* **Gathered, not scattered:** each pixel reads 48 around it on a disc, along the golden angle, at full size. A pixel
  counts where its own blur reaches this one, so what's sharp doesn't spread; and something behind can't blur over a
  pixel by more than twice that pixel's own blur, so a sharp thing in front keeps its edge. A blurred thing in front
  spreads over what's sharp behind it, as through a lens.
* **The distance** is the early pass's depth (D-271), which then runs for it too: solid and cut-out meshes, so lit
  sprites count, and see-through ones don't. After temporal smoothing and before bloom, which spreads the blurred light.
* Not done: shapes for the bokeh, and half-size for large blurs.

## D-280 Lit sprites in 3D: HD-2D (2026-12-18, TODO 4.1)

* **A Sprite Renderer's In 3D:** Unlit (as before: a flat picture in its own pass), Lit (as the object is turned) or
  Facing Camera (upright, turned about its up axis toward the camera that draws it, the editor's view included).
* **They're meshes:** a built-in Quad with a material the renderer makes for each texture, normal map and filter: cut
  out at half opacity, both sides, fully rough. So they take every light the meshes take, the sun's and lamps' shadows
  fall on them, they cast shadows of their shape (the shadow pass cuts them out too), and ambient occlusion, fog and
  temporal smoothing treat them as the rest. Their texture's part is a rectangle per draw (`ObjectData.joints.zw` and
  `uvScale`), so frames and animation work as in 2D. Pixelated textures are sampled without blending, clamped.
* **The renderer turns them** (Scene3D::resolveDraws), not the scene: it knows the camera. A 2D view draws them as
  sprites, as before.
* **Normal maps** are the sprite's own (D-278), in the mesh shader's tangent space, green up.
* The sample is `samples/Glade`, made by `tools/samples/gen_glade.py` with Meadow Dash's sprites and normal maps made
  from their shapes, until the owner has art made for it.

## D-279 Hit-stop and squash and stretch are one call each (2026-12-18, TODO 4.7)

* **`game.hit_stop(seconds, scale = 0)`** runs game time at `scale` for `seconds` of real time, then at the time scale
  it had, which it doesn't touch. Real time, so a freeze ends. From the next frame, as `set_time_scale` (D-175). A new
  one replaces one still running.
* **`entity:squash(amount, seconds = 0.25)`** sets the scale to (1 + amount) wide and 1 / (1 + amount) tall, so the area
  stays, and springs back over game time with a damped wave, `(1 - t)^2 cos(2.5 pi t)`: from the whole amount through
  a little of the other way to none. A squash during another starts from the scale the first was going back to, so
  quick hits don't shrink an object. Not a tween: those belong to a script and stop with it, and a squash belongs to
  the object.
* Both are in Lua, C# and C++ from the one declaration each in `Api.h`.

## D-278 Sprites can have normal maps (2026-12-18, TODO 4.7)

* **As Unity's 2D renderer does,** not per sprite in the sprite shader: a **normal pass** draws every sprite in its
  order into an RGBA8 buffer, its direction where it has a normal map and "none" (alpha 0) where it hasn't, so a plain
  sprite in front still hides one behind it. Glows (additive) aren't drawn there. The light pass reads it: where a
  pixel has a direction, each light is times how much the pixel faces it, from the light's **Height** in front of the
  sprites (1 world unit by default); elsewhere, as before.
* **Only when a sprite in view has one:** the light buffer is then full size, as pixel art's normals would blur at half
  size, and otherwise stays half size with exactly the old pixels.
* **A normal map is a texture asset** whose import settings say **Holds: Normal map** (`texture.kind normal_map`), as
  Unity's "Texture Type": it's read as it is, not as sRGB colors, and never packed with other small textures, which are
  colors, neither while running (D-211) nor when a game is built (D-274). It's laid out as the sprite's texture, so
  frames and animation need nothing more. OpenGL's convention (green up), the default of Laigter and SpriteIlluminator.
* It turns and flips with the sprite. Tilemaps have no normal maps yet.

## D-277 Shaders reload live in a development editor (2026-12-18, TODO 4.4)

* **What reloads:** the engine's own shaders (`shaders/*.slang`); materials are settings, not code (D-238). So it's for
  working on the renderer, in an editor built from source: it needs the sources and the build's `slangc`, and an
  installed editor or a game has neither. `--shaders DIR` watches another folder.
* **Saving a file** is noticed within a quarter of a second. The modules it touches (itself, or every module that
  imports it, as `common.slang`) are compiled by `slangc` in the background, side by side, for the backend in use only,
  with the build's flags. `imgui.slang` is the editor's own window drawing and isn't reloaded.
* **The new code replaces the embedded code** through `ayana::shaders::code()`, which the generated headers now ask
  (core `ShaderCode.h`). Nothing is replaced in a game, so it returns the embedded code there.
* **Each renderer makes all its passes again** (`Renderer::reloadShaders`): new ones, kept only if every pipeline is
  made. It's simpler than finding the pipelines a module feeds, and fast enough: 1.1 s from saving `tonemap.slang` to the
  new picture on an Apple M5, compile included. Temporal smoothing and auto exposure start over.
* **Errors keep the old version:** `slangc`'s message, with file and line, goes to the Console; code the backend won't
  take puts the old code back in the renderers already made again.
* Not done: pipelines made by `ImGuiRenderer`, and reloading in a game.

## D-276 A packaged game's download size and startup time have limits (2026-12-18, TODO 4.9)

* **Startup** is from the system creating the process to the end of the first frame shown: `--frame-stats` writes it as
  `startupMs`. Loading the program's libraries counts, as a player waits for it too. The first launch after packaging is
  measured apart ("cold": the system checks the new program and shaders compile), and the later ones by their middle.
* **Download size** is the game's folder zipped; the size on disk is kept too.
* **Two games** stand for the rest: Meadow Dash (Lua, 2D) and The Lost Gate (C#, 3D), packaged from a Release build by
  `tools/perf/measure_package.py`. CI's macOS job runs it after its Release build and puts the table in the job summary;
  locally it's `package_limits` in `ctest -L perf`.
* **The limits** (`tools/perf/package_limits.json`, proposed for the owner to change): sizes about 20% over what they
  were on 2026-12-18, as they're the same on every machine; startup about twice what CI's runner took (Meadow Dash 2.5 s
  cold and 0.8 s warm, The Lost Gate 3.8 s and 1.7 s), as shared machines vary. They catch a large step back, not a
  small one. On an Apple M5 the same games start in 0.9 s and 0.25 s, and 1.7 s and 0.6 s.
* **Where the size goes:** the player program is 14 MB of each; Meadow Dash's own data is 1.1 MB, The Lost Gate's 11 MB.
  The program is where to save first: stripping its symbols saves about 3 MB, but crash reports name functions by them,
  so that waits until the symbols are kept beside the package (D-207).
* Only macOS is measured for now: Linux's CI draws in software and Windows' has no GPU, so their startup would say little.

## D-275 Milestone 4 is TODO.md's WOW features (2026-12-18, approved by the project owner)

* **Two lists use the name.** The roadmap's "M4: 3D" came first; TODO.md's milestones, from the engine audit, then
  did that work as its Milestones 2 and 3. Of the roadmap's M4 only the D3D12 backend is left, and it stays there.
* **"Milestone 4" means TODO.md's:** tasks 4.1 to 4.11, in the order of [milestones/wow-plan.md](milestones/wow-plan.md).
  4.11 is a list to choose from, so nothing in it starts without the owner's choice.

## D-274 Small textures are packed when a game is built (2026-12-18, follows D-211)

The owner asked for what other engines do. Unity packs Sprite Atlases ahead of time (in the editor when they change,
or only for builds), and Godot and Unreal pack sprite sheets and atlases ahead of time too. None of them packs while
the game runs.

* **Build Game packs** every folder's small textures (at most 256 pixels a side once imported) into pages of at most
  1024 a side, as PNGs under `Imported/Atlases/` in the pack, with an index (`atlases.txt`). A folder is one group,
  since its sprites are usually used together, so a scene doesn't load pictures it never shows. A folder with only
  one small texture is left alone. The same project always gives the same pages.
* **A game uses the pages** from the start: the first use of an image in a page loads the page (in the background
  when preloaded), and every image in it shares that texture. Nothing is packed while it runs. A texture that isn't in
  the index (or a damaged index) is packed while running, as before.
* **The editor still packs while running** (D-211), like Unity's "Enabled for Builds" mode, so a changed picture
  shows at once.
* The original pictures stay in the pack, as other code may read them. Meadow Dash's pages add about 10 KB.

**Would change if:** packs get large enough that the duplicates matter, or projects need to choose their own groups
(Unity's Sprite Atlas assets).

## D-273 Placed sounds have a Pan Strength (2026-12-18, follows D-209)

The owner asked for what other engines do. Godot scales panning by a strength (by default half), Unity and Unreal
pan fully to one side. There's no common answer, so the choice is the sound's:

* **Audio Source > Pan Strength** (0 to 1): how far to one side a sound right beside the listener goes. 1 is one ear
  only, as in Unity and Unreal; 0 keeps it in the middle. The default stays 0.8 (D-209), so existing games sound the
  same and headphones never get a sound in one ear only unless a game asks for it.

## D-272 The editor's Game view takes the mouse when a game locks it (2026-12-18, follows D-181)

The owner found mouse look hard in Play mode: the cursor showed, and left the Game view. Unity's Game view locks the
cursor while it has focus and frees it on Escape, so Ayana does the same:

* **A game that locks the cursor** (`input.set_cursor_locked`) gets the mouse, hidden and held in place, while the
  Game view has focus. Play gives it focus, and a click on it gives it back.
* **Escape frees it** (the game sees the key too, so a pause menu still opens), as do a click on another panel, Pause,
  hiding the Game view, switching to another app and Stop. The Game view then shows "Click to give the game the
  mouse · Esc frees it", and the Console says so once per Play.
* The rule is `editor/app/GameMouse.h`, tested without a window.

## D-271 Ambient occlusion and temporal smoothing (2026-12-17, TODO 3.4)

* **Both are off** unless a scene's Post Processing asks for them, and cost nothing then. At 2560 x 1440 on an Apple M5, The Lost Gate's frames take about 4 ms longer
  with ambient occlusion and 3 ms with temporal smoothing.
* **An early pass** draws the solid meshes once more, for each pixel's depth and how it moved. It's what both go by, and isn't there without them.
* **Ambient occlusion** takes only light from around, never the sun's or a lamp's, as each has shadows of its own. It's worked out at half the size from 12 places,
  turned differently in each 4 x 4 pixels, and then smoothed along each surface. The surfaces' directions come from the depth, so there's no texture of normals.
  See-through meshes don't take it: what's in the texture is what's behind them.
* **Temporal smoothing replaces the four samples** of the project's anti-aliasing while it's on. Each frame is drawn a part of a pixel to the side of the last, in
  eight steps. The frames before are found again by how each pixel moved, kept within what the pixels around it show, and mixed in.
* **Each object's last place and joints are remembered** by an id from its entity. Sprites, particles and see-through meshes have no motion of their own, so fast
  ones can smear a little.
* It comes before bloom and sun shafts, and the editor's grid and lines come after it, so those hold still.

## D-270 Exposure and color grading (2026-12-17, TODO 3.4)

* **Post Processing,** a component as Sky and Fog is: the first one in the scene counts, and without one nothing is done, with the very same pixels as before. So
  a scene can have its own look, and scripts and timelines can change it.
* **In the last pass, before the film curve,** on linear light: exposure, white balance and filter as one factor, then contrast around middle gray (0.18), then
  saturation. 2D isn't touched.
* **Auto exposure** measures the average of the logarithm of 64 x 64 places, the middle counting more, in a compute shader that also keeps what the eye got used
  to. The CPU never waits for it. It starts used to what it sees, so a scene doesn't open dark or burnt.
* Bloom still takes what's brighter than white before the exposure, so a lamp glows alike whatever the exposure is.

## D-269 Occlusion culling (2026-12-17, TODO 3.12)

* **Within one frame,** not against the last one's depth as the TODO suggested: the largest solid meshes in view are drawn into a depth picture first, and the
  box around every mesh is held against that. So nothing appears a frame late when one walks round a corner or the camera jumps. They're drawn twice, which is
  why there's a limit: 256 meshes and 100,000 triangles, the largest first.
* **The depth picture has the view's own pixels,** and the same four samples in each when edges are smoothed, of which the furthest counts. With a coarser one,
  what showed through a slit thinner than a pixel went missing.
* **A compute shader** makes smaller versions of it (the furthest depth in each square), tests the boxes, and writes the draws. The CPU never waits for an answer:
  how much was hidden is known some frames later, for the statistics.
* **Always in the same order:** each kind of mesh is gone through by one thread, so surfaces in the same place don't flicker.
* **Not for** see-through and additive meshes, which are sorted with the sprites, nor for shadow maps. With fewer than 24 meshes in view, or none large enough to
  hide something, it isn't done at all.
* **On Metal a few pixels can differ** by a rounding step (seldom more) from the picture without culling, since a draw has fewer instances then; on Vulkan,
  on the same GPU, none do. Drawing what's hidden in bright red instead changes nothing, so nothing that shows is left out.
* Slang turns the matrices of a struct around when it's copied from one buffer to another in SPIR-V, so the objects are copied as plain numbers.

## D-268 Compute shaders and draws from the GPU in the RHI (2026-12-17, TODO 3.11)

* **Compute passes** beside render passes: `beginComputePass`, `dispatch`, `endComputePass`, with pipelines and descriptor sets as before. Within a pass, what one
  dispatch writes needs a `barrier()` before the next one reads it; what a pass wrote, everything after it sees. Metal does the first by itself, Vulkan doesn't,
  so code that forgets it works on one and not on the other: the tests run on both.
* **Storage textures** are bound as one mip level of one layer, for reading and writing, so a shader can make a level from the one above. A sampled texture can be
  bound as one level too.
* **`drawIndexedIndirect`** takes its numbers from a buffer, which a shader may have written. An instance count of 0 draws nothing, which is how culling on the
  GPU will leave things out. There's no draw count from the GPU: Metal would need its indirect command buffers for that.
* **A group's size is given with the pipeline** too, since Metal's shaders don't carry it.
* **`QueueType` is gone.** Nothing used it, and both backends ignored it. Compute runs on the same queue as drawing, in order.

## D-267 Levels of detail (2026-12-17, TODO 3.10)

* **Made at import** by meshoptimizer (MIT): up to six versions of a mesh, each with about half the triangles of the one before. They use the mesh's own vertices, so
  they cost only their indices, and work for animated models too.
* **Chosen by what would show:** each knows how far off it is at most, in position, shading and color. A model is drawn in the simplest one that's off by less
  than half a pixel at its distance: with smooth edges, a whole one could just be seen. So nothing pops, there's nothing to set up, and a larger screen gets more detail by itself. There's no fading between two.
* **Joints count:** corners that follow a skeleton differently are kept apart, or a straight arm would lose its elbow before it bends.
* **Its shadow uses the same one,** else a mesh could cast a shadow on itself.
* **Low-poly models too:** their faces have normals and colors of their own, which usually keeps a simplifier from joining them. Here that counts as error
  instead. Only faces from different places of a texture are never joined, since what lies between would show.
* **Not for** meshes under 128 triangles. `model.detail_levels off` leaves a model as it is.
* Not done: pictures of models for very far away, and drawing only parts of a large mesh. A terrain in one piece is always drawn whole while the camera is over
  it.

## D-266 Compressed textures on 3D materials (2026-12-17, TODO 3.5)

* **BC7 for colors and data, BC5 for normal maps,** made at import with their mip levels by bc7enc_rdo (MIT; no releases, so a pinned commit). A byte for each
  pixel instead of four: a 2048 x 2048 texture takes 5.6 MB instead of 22.4. Of a helmet with five of them, the picture differs by 0.07 in 255 on average.
* **On by default,** with a quality for each texture, and one for the images inside a model: normal, fast, best or none (`texture.compression`,
  `model.texture_compression`). Normal takes about 0.4 s for a million pixels and is done once, on the worker threads.
* **Sprites aren't compressed,** so 2D looks exactly as before: pixel art is what this does worst, and small images share an atlas.
* **Small ones aren't either** (up to 64 x 64): there's nothing to save, and a palette can have four colors in a block that can't share one.
* **Blue of a normal map is worked out** in the shader from red and green, for uncompressed ones too.
* **A packaged game has them ready** under `Imported/` in its pack, named by the same hashes as in the import cache. The source images go in too.
* **A GPU without block compression** (`Device::supports`) gets them uncompressed. ASTC comes with mobile.
* bc7enc is built optimized in debug builds too. Without that, a debug editor would take minutes for what takes seconds.

## D-265 Placing things in the 3D view (2026-12-17, TODO 3.14)

* **Planes:** the Move gizmo has a square between each two axes. One that's seen nearly from its edge is left out, since a small move of the mouse would be a huge one
  there.
* **Surfaces:** with the magnet on, dragging the gizmo's middle puts the object on what's under the mouse, so that its lowest corner touches, and can turn it
  to stand on slopes. Shift does it for one drag. It looks at meshes, not colliders: what one sees is what one hits.
* **Corners:** V takes the selection's corner nearest to the mouse and brings it to another object's, as in other editors.
* **Flat views** from six sides, in the projection menu, on the number pad (7, 1, 3; with Ctrl the opposite ones; 5 for perspective) and by clicking the axis gizmo.
  They keep the size of what's in the middle. Front looks along -Z with X to the right, as 2D does. Turning or flying goes back to perspective.
  Fog is off in them, since their camera stands 500 units back, and the grid stands upright in those from the side.
* The projection menu's "Orthographic" is called 2D now, since there are seven such views.

## D-264 Finding the way in 3D (2026-12-17, TODO 3.9)

* **Recast and Detour** (v1.6.0, zlib), in a module of their own, `engine/navigation`, that `AYANA_NAVIGATION=OFF` leaves out. Their types stay inside it.
* **The level is its 3D colliders** that don't move and aren't triggers, not its pictures: it's what walkers meet. 3D physics hands over the triangles of a
  copy of the scene, so building works in the editor and can't disturb a running game.
* **Scripts use what 2D has:** `path.find`, `walk_to`, `walking` and `stop_walking` take an object with a Navigation Mesh as they take one with a Tilemap.
* **A file beside the scene,** made by Build in the Inspector as one undo step. It isn't made again by itself when the level changes, since that could take
  seconds on every edit. Without a file the game makes it when first needed.
* **Finer than usual** by default: cells of 0.15, a quarter of that in height, and outlines within 0.7 cells, so walkers keep their distance from walls.
  Slopes are exempt from Recast's ledge test, which took away slopes that were steeper than a low step.
* **Walkers steer, physics moves:** Detour's crowd says how fast and which way; a Character Controller or a body goes by its velocity, and the crowd is told
  each frame where it really is.
* **Standing where someone else is going** ends the other's walk beside them, so a group sent to one spot comes to rest.
* Not done: links to jump across, areas that cost more, obstacles that move, and several sizes in one mesh (use one Navigation Mesh for each).

## D-263 Feet, hands and heads that meet the world (2026-12-17, TODO 3.8)

* **Two solvers,** done after the clips: one bends a limb of two bones so that its end is at a point, worked out directly rather than by steps; the other turns
  a joint towards a point, up to a limit. The end of a limb keeps its own direction, and a knee bends the way it did in the clip, or to a pole.
* **Scripts ask each frame** (`reach_for`, `look_toward`), so there's nothing to switch off: what isn't asked for again is gone.
* **Foot Placement,** a component, looks for 3D colliders under each foot. The ground that the clips were made on is the object's own height, so each foot keeps
  its way through the air and gets the difference. The hips come down as far as the lower foot needs. In the air (a Character Controller that isn't on the
  ground) it lets go.
* **Ahead is +Z** for a model's joints, as in glTF, although objects look along -Z.
* **The Lost Gate's explorer has a skeleton now:** 17 joints, weights and four clips, made by `tools/lostgate-assets/explorer.py` from the pack's still figure.
  It uses a blend, foot placement, look_toward, a Joint Follower for the lantern, and events for its steps. This replaces the parts turned by a script (D-256).

## D-262 Animators for 3D, in the files 2D has (2026-12-17, TODO 3.7)

* **One kind of file,** `.animator`, one panel, and the same script functions (`set_anim_float`, `trigger_anim`, `anim_state`, ...). For an Animator 3D a state's
  clip is the name of an animation in the model. The file can say more, which 2D doesn't use: how long a transition takes, clips that play once, blends, layers
  and events. Old files read and write as before.
* **A blend** mixes two clips by a number, idle to walk to run by the speed. Both keep to the same part of their round, so feet stay in step.
* **A layer** has states of its own and plays on one joint and those under it, as far as a number or a parameter says. A state without a clip lets the
  body's own pose show.
* **Events** are written in the animator, as glTF has none: seconds into a clip. They reach scripts as `on_animation_event`, once each time round, also when a
  frame is longer than the clip. Of two clips in a blend or a fade, the stronger one's count.
* **Root motion** takes the walk along the ground and the turn around the up axis out of the root joint, and gives them to the object. With a Character Controller 3D
  on it or above it, that gets the velocity, so walls still stop it. Going up and down stays in the pose.

## D-261 Animated models (2026-12-17, TODO 3.6)

* **Our own sampler, not ozz-animation:** reading keys, fading and posing is a few hundred lines, works on every platform as it is, and leaves the poses
  as plain lists of positions and rotations that 3.7 and 3.8 can work on. ozz would pay off with hundreds of characters on screen.
* **A third way to import a model, Animated:** one mesh for each material, as Whole, but every vertex follows joints. A mesh without a skin follows its
  node, so a hat or a wheel moves with everything else.
* **Animator 3D** plays the clips in the model that the object's Mesh Renderer shows. Setting Clip fades to it. **Joint Follower** keeps another object at a
  joint. In the editor a model stands at rest until Play.
* **The pose is worked out with the scripts, without the renderer,** so headless games and tests move the same.
* **Skinning is in the vertex shader,** for the picture and for shadow maps alike. The joints of a frame are in one buffer. The box around a pose comes from
  boxes around what follows each joint, made at import; so a character that reaches far out isn't left out of the picture.
* **Limits:** four joints for a vertex; no morph targets. A click in the Scene view picks the model as it stands at rest, also during Play. The walk of a
  node that's mirrored without a skin would show its inside.

## D-260 Shadows of point and spot lights (2026-12-17, TODO 3.2)

* **32 shadow maps of 512 x 512, 32 MB,** made when a light first needs one. A spot light takes one map, a point light six, one for each side of a cube
  around it; so does a cone wider than 150 degrees. The lights nearest to the camera come first, and one that has its maps keeps them until another is
  clearly nearer. A light without maps shines as before, through things.
* **A map is drawn again only when something changed:** its light, or a mesh that it sees. It's told by a hash of them, as nothing in the engine says when a
  transform is written (D-257). In a still room, shadows cost nothing but looking them up.
* **An array of equal maps, not one picture cut into parts** as the TODO said: no borders to leak across, and each map can be cleared by itself.
* **Shadow Start:** what's nearer to the light than that casts none, so a lamp doesn't darken its own room. **Cast Shadows** on a Mesh Renderer leaves one out
  everywhere, also in sunlight.
* Point and Spot lights already had Shadows on, without effect. So existing scenes get them now: turn it off where it isn't wanted.
* **Tests and pictures stay in the background:** runs with `--frames`, `--screenshot` or `--debug-*` no longer take the front of the screen, the pointer or the
  keyboard, and don't listen to them (`click-search`, which needs a real click, does).

## D-259 Sky pictures light the scene (2026-12-17, TODO 3.1)

* **A `.hdr` file is a Sky asset:** a picture of everything around, twice as wide as high. The Sky and Fog component shows it (Sky Picture) in place of
  its colors and clouds, turned and made brighter or darker as wanted. The middle of the picture is ahead, -Z.
* **It lights too,** times Ambient Strength, in place of the two ambient colors: nine numbers for each color give the soft light from all sides, and a cube
  map whose mip levels get blurrier gives the reflections, by roughness. Both are worked out at import, on the processor, and kept in the cache: 2.7 s once
  for a picture of 2048 x 1024.
* **No light gets lost:** a surface that gives back all light looks exactly as bright as an even sky, at every roughness. So rough metal counts the light
  that bounces more than once between its bumps.
* **The sun in a picture** gives light but no shadows. For those, add a Directional light the same way round.
* Scenes without a picture look as they did. There's no local reflection of nearby objects: that's another task.
* Skies live in `MaterialCache::skies`, so everything that already loads, reloads and preloads materials does the same for them.

## D-258 See-through meshes and sprites are drawn in one order (2026-12-17, TODO 3.3)

* **The meshes were done** with materials (D-238): Transparent and Additive ones sort from back to front and receive light. But sprites and particles
  were drawn before all of them, so smoke before a window showed behind it.
* **Sprites lie in planes** that face along Z, which gives an exact order without cutting anything: from the furthest plane to the nearest, the meshes
  behind it, then its sprites. Meshes keep their order by distance in between. A mesh that a plane goes through counts as being where its middle is.
* **In a 3D view, a sprite's order in its layer counts within a plane only.** Between planes the nearer one is in front; it was already, through the
  depth test, but with a fringe at soft edges.
* **Sprites in one plane cover each other** in their order (the depth test now passes at equal depth). Before, the first one cut holes in the rest,
  which showed in particles.

## D-257 World matrices are kept, and checked instead of marked (2026-12-17, TODO 3.13)

* **`Scene::worldMatrix` keeps each object's last matrix** with the transform it was made from and its parent's version. A call compares those and
  multiplies only where something changed. So a matrix that changed is worked out once, however many objects are under it.
* **No "changed" flags,** as the TODO suggested: scripts, physics, the Inspector, undo and tweens all write through a `Transform&`, whenever they
  like. One that forgets to set a flag would leave an object behind, and that's hard to find. Comparing can't go stale.
* **While the render world is built** nothing moves, so each object is checked once (a pass), not again for every child.
* **Measured,** 50,000 objects, ten deep, Release on an Apple M5: the render world takes 1.9 ms instead of 3.7. Matrices asked for one by one, outside
  a pass, gain less (1.9 ms instead of 2.4), as each still walks up its parents to compare.
* **No jobs:** at this size, what's left is mostly collecting the meshes. Worth another look with many skeletons (3.6).
* A copied scene (undo, Play) starts without matrices, so snapshots don't grow.

## D-256 The 3D sample: The Lost Gate (2026-12-17, TODO 2.12)

* **A forest adventure in C#**, after the owner's picture, with the owner's Polyland models. It's the Hub's **3D Adventure** template. Emberwood stays what
  a first start opens.
* **A tool prepares the models** (`tools/lostgate-assets`), as with Emberwood. The pack was made for a picture, so the tool also fixes what a game
  trips over: ground and water triangles that face down, no way up to the bridge's deck, and a bank across the path to the ruins.
* **The explorer is taken apart** into seven parts that a script moves, as skinned animation is TODO 3.6.
* **Its test plays the whole game** with a pilot script that only says where to walk and when to jump. Timed key presses would break with every change
  to the level; those are tested too, for the first seconds.
* **Leaves are meshes** moved by a script until there are 3D particles.

## D-255 Sky and Fog: the surroundings of a 3D scene (2026-12-17, for TODO 2.12)

* **One component, `Environment3D`** ("Sky and Fog"; the first one counts): the sky's three colors, clouds, the light from above
  and below, fog and sun shafts. Until now they were constants in the shaders. A scene without the component looks as before.
* **Colors are sRGB**, as picked in the Inspector, and turned to linear once for the renderer.
* **Fog** thickens with distance and can thin with height, so mist lies in a valley; both add up exactly along the way to each
  pixel. It takes the sun's color when looking towards it. It's on meshes and the low sky. Sprites and debug lines have none.
* **Clouds** are worked out in the sky's shader. They cast no shadows.
* **Sun shafts** are made in the picture: each pixel counts how much open sky lies between it and the sun, at half size. So the
  sun must be in front of the camera, and they fade as it leaves the picture. Lit volumes would do better and cost much more.
* **No sun in the sky** when the scene has no Directional light. One was drawn before.
* An environment from a picture (an HDR sky that lights the scene and shows in metal) is still TODO 3.1.

## D-254 Turning, framing, picking and outlines in the 3D Scene view (2026-12-17, TODO 2.10)

* **Around the selection:** Alt and the left mouse turn the view around the middle of what's selected, or around what it last
  framed. It doesn't first jump to the middle of the picture. The middle button slides and the wheel comes closer, both by how
  far away the pivot is. Flying with the right mouse stays as it was.
* **Framing (F)** fits a ball around the selection and everything under it: meshes, sprites and box, sphere and capsule
  colliders. A light or an empty object counts as one unit. 2D framing still only centers, as its zoom steps suit pixel art.
* **Axes:** LOC in the tool strip was only a label, while moving always followed the world's axes. It's a button now (X), LOC by
  default as the label said, or WLD. Move snapping goes to the world's grid, and along a turned axis in steps from the start.
* **Picking** tests triangles. `ModelCache::keepShapes` keeps them in memory, and only the editor sets it.
* **Outlines** follow physics: the hull of a Convex collider comes from Jolt (`scene::convexHull`). They're drawn over the scene,
  as the 2D ones are. Meshes of more than 600 edges show only while selected. A selected camera shows what it sees for up to 30
  units, as 16:9.
* **A bug as old as the view:** the button that covers the Scene view took every click, so its toolbar and tool strip did
  nothing with the mouse. It now lets what lies over it have them (`SetNextItemAllowOverlap`); the check `view3d` clicks both.

## D-253 The Character Controller 3D works like the 2D one (2026-12-17, TODO 2.9)

* **Scripts set its velocity**, relative to what it stands on; gravity, walls, steps, slopes and platforms are the controller's.
  `velocity`, `onGround`, `onCeiling`, `onWall`, `groundNormal` and `ground` mean the same in 2D and 3D (`onWall` is yes or no here).
* **It needs only a Collider 3D** that isn't a Mesh, a standing capsule as a rule. It takes the place of a Rigidbody 3D: triggers and
  other bodies see it, Dynamic ones don't push it, and it pushes them as hard as Push Force allows.
* **Jolt's `CharacterVirtual`** moves it, with two changes. On the ground, gravity only presses it into the ground, so it doesn't creep
  down a slope. And its round end rolling over the edge of a step still counts as standing, when the ground is within a step's height.
* **Turning it from a script** doesn't interrupt how smoothly it moves, as most characters turn every frame.

## D-252 3D physics is Jolt, behind an interface (2026-12-17, TODO 2.8)

* **Jolt Physics v5.7.0 (MIT)** does it, in `engine/physics3d`. The rest of the engine knows only `scene::Physics3D`; a build with
  `AYANA_PHYSICS_3D=OFF` has no 3D physics and not a byte of Jolt. Its components stay, so scenes open either way.
* **Rigidbody 3D and Collider 3D work as the 2D ones do**: a collider without a body is static, a Kinematic body goes where a script
  puts it and carries what's on it, moving bodies are drawn between steps, and changes in the Inspector are taken up while playing.
  Layers and physics materials are the project's, shared with 2D. Gravity is a setting of its own (0, -9.81, 0).
* **Colliders** are boxes, spheres, capsules, and the mesh an object shows or a model's: **Convex** for what moves, **Mesh** for what
  doesn't. A Dynamic body can't have a Mesh one, as triangles have no inside; it gets a Convex one and the Console says so.
* **Scripts hear of a pair of objects once**, however many triangles touch. Jolt ends a contact when both fall asleep; that's not
  reported, as they still touch.
* **The same functions for both** where they mean the same (`velocity`, `apply_impulse`, `apply_force`, `mass`, contacts and
  callbacks); new ones where 3D needs more (`raycast_3d`, `cast_sphere`, `overlap_sphere`, `overlap_box_3d`, `angular_velocity_3d`,
  `apply_torque_3d`, `gravity_3d`).
* **One thread, and the same results on every platform** (Jolt's deterministic mode), so tests and replays can rely on them. The world
  is made with the first 3D body, so 2D games don't pay for it.
* Not yet: joints, and several colliders on one body.

## D-251 Debug shapes in 3D (2026-12-17, TODO 2.11)

* **The same `draw` functions work in 2D and 3D**: each view draws the shapes with its own camera, and a 2D one ignores their z.
  `draw.cube` and `draw.sphere` are new.
* **Lines are as wide on the screen however far away**, two points, and drawn onto the finished scene after bloom. The scene hides
  them, unless a shape is drawn `on_top`.
* **The player never draws the editor's grid.** It did in 3D.

## D-250 Meshes can have colors of their own (2026-12-17, for TODO 2.12)

* **A model's vertex colors (glTF's COLOR_0) multiply its material's color**, whatever the material: low-poly art is often colored
  this way, without any texture. They're one more optional stream of a mesh (D-237), 16 bits a channel and linear.
* Only the first set counts. A Cutout material's shadow doesn't look at their alpha.

## D-249 Anti-aliasing takes four samples a pixel (2026-12-17, TODO 2.6)

* **3D scenes are drawn with 4 samples a pixel**, averaged before bloom and the tone curve. It's a project setting (Project Settings >
  Graphics), on unless it's switched off. 2D views have no use for it and don't pay for it.
* **The RHI knows 1 and 4 samples**, which every GPU we support has. A pass resolves: colors to their average, depths to the first
  sample, which the editor's grid then uses to hide behind the scene.
* **It smooths the edges of meshes, not what's inside them**: the holes of Cutout materials and bright highlights can still
  shimmer.

## D-248 Point and spot lights, sorted on the CPU (2026-12-17, TODO 2.4)

* **The Light component has a type**: Directional, Point or Spot. Scenes made before this keep their sun.
* **Brightness falls with the square of the distance** and reaches nothing at the light's range, so a light has an end and can be
  left out of what's beyond it. The intensity is how bright it is one unit away.
* **The view is cut into 16 x 9 tiles and 24 slices**, thinner near the camera; each has a list of the lights that reach it, and a
  pixel goes through one list. Making the lists on the CPU is simple and quick enough for the 256 lights a view takes (the nearest
  ones). It can move to a compute shader when the RHI has them (TODO 3.11).
* **They cast no shadows yet** (TODO 3.2).
* **In the Scene view**, a selected light shows its reach, with handles for the range and for a spot's width.

## D-247 The sun's shadows (2026-12-17, TODO 2.3)

* **Up to four shadow maps ("cascades")**, 2048 pixels wide, each covering a further and larger part of the view; three by default.
  The Directional Light sets how many, how far from the camera they reach (60 units), and how dark they are.
* **They're on by default**, so 3D scenes made before this have shadows now. 2D scenes aren't affected.
* **They keep still while the camera moves.** A cascade is a ball around its part of the view, so turning the camera doesn't resize
  it, and it moves in whole pixels of its map.
* **A surface picks the first cascade that holds it**, by its place in the map rather than its distance, and blends into the next near
  the edge. Shadows fade out over the last tenth of the distance.
* **Edges are softened by a pixel or two** (3 x 3 comparisons, each blended). Surfaces don't shadow themselves: they look their shadow
  up a little off the surface, more where the sun grazes them.
* **Cutout materials cast shadows with holes; Transparent and Additive ones cast none.** Sprites in 3D scenes neither cast nor show
  them.
* **Anything towards the sun casts**, also when it's out of view or above the cascade.
* Cost: each cascade draws the meshes that it reaches once more, grouped as in the view (D-246). The maps take 16 MB of GPU memory each.

## D-246 Meshes outside the view aren't drawn, and like ones share a draw (2026-12-17, TODO 2.5)

* **Each mesh knows the box around its vertices**, worked out when it's uploaded. An object whose box is wholly outside one of the
  view's six planes is skipped. Near the view's corners some are drawn that can't be seen, which is cheaper than testing exactly.
* **`render::Frustum` takes any projection**, so each cascade of the sun's shadow (TODO 2.3) can leave out what it doesn't reach.
* **Objects with the same mesh, pipeline and textures are one draw call.** Colors, roughness and the rest are in each object's own
  data (D-227), so they may differ. Nothing has to be set up for it. Transparent objects are drawn from far to near, so only
  neighbors in that order can share one.
* **The order among solid objects** doesn't depend on the camera, so two surfaces in exactly the same place don't flicker.
* **Scenes of separate objects are still gathered on one thread**, every object every frame. That's the next cost, and TODO 3.13's.

## D-245 A 3D camera has its object's full turn (2026-12-16, TODO 2.7)

* **`render::Camera` holds a rotation**, not yaw and pitch, so a game camera can roll. The Scene view stays level with the horizon,
  as flying around leaning over is no way to build; opening a scene takes the place of its camera without the roll.
* **Orthographic 3D is a camera mode of its own** beside Orthographic 2D, which is the 2D renderer's camera (art pixels, sorting
  layers). It shows View Height world units from bottom to top, like the 2D one.
* **`camera.screen_ray(pixels)`** gives scripts the ray under a screen point. `camera.world_to_screen` works with both kinds of
  camera now. `camera.screen_to_world` stays 2D: in 3D a screen point is a line, not a point.
* **The player follows the 3D game camera every frame.** It only read it when a scene loaded, so a game that moved its camera showed
  a still picture, though the editor's Game view was right. Flying around in the player is now for scenes without a camera.

## D-244 Occlusion maps, and a reference that's worked out (2026-12-16, TODO 2.2)

* **Occlusion is a map of its own**, read from red with a strength, as in glTF; it can be the same file as the metal/rough map. It
  darkens the light from around, never the sun's: the sun's own shadows come with TODO 2.3.
* **The reference picture is computed, not stored.** `tests/gpu/Reference.h` has the lighting formula in C++, and a test compares it
  with what each backend draws for sixteen surfaces that use every map at once. A stored picture would have to be made by the
  code it checks, and replaced by hand whenever the lighting changes.

## D-243 A model's parts are objects that name their node (2026-12-16, TODO 2.1)

* **Placing a model gives one object**, drawn with one mesh for each material, as before: the fewest draws, and right for scenery.
* **Make Prefab of Its Parts**, in a model's menu in Assets, writes a prefab beside the model: an object for each of its nodes, placed
  as in the file, whose Mesh Renderer names the model and the **part** it shows. The parts can then be moved, animated, hidden, or
  given their own material or scripts.
* **A part is found by its node's name**, so exporting the model again updates its shape everywhere. Names that occur twice get a
  number, in the file's order. Nodes added or moved since aren't put into the prefab: it's the user's own by then. Make a new one.
* **The parts' meshes are separate from the whole model's**, in their own nodes' space, and loaded only when an object uses one.

## D-242 A model keeps the look its file gives it (2026-12-16, TODO 2.1)

* **An imported model shows its own materials at once**: color, metal/rough, normal and emissive textures, cutout, transparency and
  double-sided faces. Nothing is written into the project for it. Files that the user didn't ask for would have to be kept in
  step with the model each time it's exported again.
* **Images beside the model** are the project's textures, with their own import settings. **Images inside it** (`.glb`, data URIs)
  are read from it and named `Models/robot.glb#2`, the third image; results are kept in the import cache like any other.
* **A model's materials go through the material cache** as if they were `.material` files, so there's one way to draw a textured
  surface. The object's color tints them, and a material file on the object replaces them.
* **Not supported:** a second set of UVs, texture offset and rotation, clamped textures (they repeat), and WebP and KTX2 images,
  which the Console reports.

## D-241 An undocked panel is a window of its own (2026-12-16)

* **A panel that isn't docked has a window of the system's**, as in Unity: it can leave the editor's window and go to another
  screen. Drag its tab off, or right-click the tab and choose Open in Its Own Window. Dragging it onto a panel, or Dock in the
  same menu, puts it back: where it was, beside the panels it was with, or on the side it was on.
* **Dear ImGui's multi-viewports** do it, with the SDL backend. Our renderer draws each window with its own swapchain and
  buffers. Only the main window waits for the display, as each one that did would cost the others a refresh.
* **They stay above the main window** while the editor is in front, and don't cover other apps when it isn't. They have no system
  title bar: the panel's own title moves and closes them, and their corners are square.
* **A dialog opens in a window too while a panel has one**, since in the main window it could be behind it.
* **Layouts keep undocked panels**, with their place measured from the main window. An older editor ignores those lines. The
  built-in layouts dock everything.
* **Preferences > Appearance > Panels in their own windows** turns it off; panels then float inside the editor, as before. It's
  off where the system doesn't let an app place its windows (Wayland), and in scripted checks, unless `--panel-windows` is given.

## D-240 Physics is a list of systems; 3D physics and navigation will be optional modules (2026-12-16, TODO 0.10)

* **`scene::SimulationSystem`** is what the script system, the player and the editor know of physics: one step, what comes before
  and after it, events, and objects that come and go. The fixed clock (1/60 s) is in it, so every system steps the same way.
* **`scene::Simulation`** is a list of them that behaves as one. They share its clock, and scripts' fixed update runs once for
  each step, however many there are. It calls them in the order they were added.
* **2D physics is one of them** and works as before. Functions that only make sense in 2D (`physics.raycast`, forces, joints)
  still ask it by name (`api::Context::physics`), and do nothing in a game without it.
* **3D physics and navigation will be modules that a build can leave out.** A 2D game shouldn't carry a 3D physics library. The
  engine builds and runs without them, which is how it is today: neither exists yet. A module adds its system to the list, and
  brings its own components and script functions.

## D-239 A material is edited in the Inspector, on the asset (2026-12-16, TODO 0.9)

* **Picking a `.material` in Assets shows its settings.** The scene follows while a value is dragged; the file is written once,
  when that ends, as one undo step named after the setting. Settings that have no effect as things are (a cutoff without Cutout)
  aren't shown.
* **On a Mesh Renderer**, a material file hides the object's own settings, with Edit Material in their place. Without one, New
  Material File makes one that looks like the object does now.
* Everything that names the file changes with it. There's no "make unique" yet: copy the file.

## D-238 Materials are text files, and pipelines are made from what they need (2026-12-16, TODO 0.9)

* **A `.material` file** has a `key = value` line for each setting: colors, metallic and roughness, four textures, tiling, blend
  mode, opacity, cutoff and double-sided. Mistakes are named in the Console with their line, and the rest still counts. Textures
  are written with their id, so they're found after a move.
* **Mesh Renderer's Material Asset** takes the place of its own settings, and of a model's materials. Empty, all is as before.
* **Its textures aren't the sprites' ones.** They repeat and have mip levels, normal maps aren't colors, and small ones can't
  share a page. A picture used by both is in memory twice.
* **A pipeline for each combination** of blend mode, sides, textures or none, normal map or none, and mirrored or not, made when
  something first needs it. A normal map reads the tangent stream; on a mesh without one it's left out.
* **Order:** opaque and cutout, then sprites, then transparent and additive from far to near, by the object's middle. Big panes
  that cross still mix wrong.
* **Mirrored objects:** a negative scale turned a mesh inside out, with any material. Fixed along with it.
* Textures inside glTF files aren't used yet: a model shows its own factors, or one Material Asset for all its parts.

## D-237 Meshes have vertex streams, and imported ones have tangents (2026-12-16, TODO 0.8)

* **Position, normal and UV stay together; tangents and skin weights are a buffer each,** and a mesh says which it has
  (`GpuMesh::streams`). A pipeline names the streams it reads (`vertexInput`), so shadows and plain materials never touch the
  others. Nothing that's drawn today uses them yet.
* **Tangents come from the file, else from MikkTSpace,** which is what tools bake normal maps with and what glTF asks for. It's
  a new dependency (zlib license). Where triangles that share a vertex disagree, as beside a mirrored texture, the vertex is split.
* A mesh without UVs has no tangents.
* **Skin weights:** four joints a vertex, 16 bits each, adding up to exactly 65535. More than four keep glTF's first set. Parts
  with different skins aren't merged, because a joint's number only means something in its skin. The skeleton itself comes
  with animation.
* Imported models are imported once more, since the cached results have more in them.

## D-236 Bloom in 3D is the 2D one, with the 3D camera's settings (2026-12-16, TODO 0.7)

* **The same passes and the same limit:** what's brighter than white glows. In 3D that's before the ACES curve, so strong
  reflections of the sun glow, and surfaces in plain light don't.
* **Bloom Strength and Spread on a 3D camera now count.** They were there before and did nothing, so a 3D scene saved with a
  strength above 0 looks different. The default is 0, and none of the samples has one.
* **The Scene view shows it**, as in 2D, from the game's 3D camera. The grid is drawn after it and doesn't glow, but the
  scene still hides it, so the depth is kept for that pass.

## D-235 A view is a list of passes (2026-12-16, TODO 0.7)

* **Each pass says what it reads and what it draws into,** and `PassList` works out the state changes between them. Before,
  every pass changed states by hand and had to know what ran before it.
* **The order is the order they're added in.** It isn't a render graph: nothing is reordered, left out or given shared
  memory. With this many passes, that would only be harder to follow.
* **A mistake stops the program** when the list runs, with the pass's name: reading or drawing onto what no earlier pass
  wrote, or using depth that wasn't kept. Pictures that assets own aren't declared; they never change state.
* **`Renderer.h` no longer shows the renderer's insides**, so changing a pass doesn't rebuild everything that draws.
* Pictures are the same to the byte, on Metal and Vulkan.

## D-234 Ayana.app is an install layout (2026-12-16)

* `cmake --install <build> --component ayana-app --prefix <folder>` makes `<folder>/Ayana.app`: the installed copy of D-203
  with the programs in `Contents/MacOS` and the rest, `managed/` included, in `Contents/Resources/ayana`. `installedData()`
  looks there too.
* **The build still makes plain programs.** Running from `build/` and the scripted checks don't change.
* **Signed ad hoc**, the same as packaged games: enough for the machine it's made on. A copy that others download needs an
  Apple certificate and notarization.
* **`app-icon.icns` starts at 128 pixels.** macOS put its own 16 and 32 pixel pictures on a gray plate; without them it
  shrinks a bigger one, which looks right.
* Test: `mac_app`, which is `installed_copy` with this layout, plus the signature, the icon and starting the editor.

## D-233 The editor sets its icon itself, except on Windows (2026-12-16)

* **macOS and Linux:** the window is given a small picture built into the program (`Window::setIcon`), so a plain program
  in `build/` has the icon too. Under Wayland the desktop takes icons from a `.desktop` file, which Ayana doesn't install.
* **Windows:** an icon resource in `ayana-editor.exe`, which Explorer, the taskbar and the window all use.
* **Only the editor.** A game isn't Ayana: the player and packaged games keep the system's icon until games can have their own.

## D-232 The logo and icons are the owner's artwork, in editor/assets/branding (2026-12-16)

* **The "A" in the top bar and the Project Hub is a picture**, the same on every theme, in place of the triangle that code
  drew. The tokens `logo.body` and `logo.crossbar` are gone with it.
* It's built into the program, like the fonts, and shrunk once to the exact size in pixels it's shown at.
* **The app icon's PNGs are the owner's final pictures**; the `.ico`, the `.icns` and the window icons are made from them.
* **The SVGs have no blur filters**, which is the one change to the owner's files. Many programs don't draw those, and showed the shadows as hard bands. A gradient
  looks the same everywhere.

## D-231 Editing several objects changes only the axis edited (2026-12-16)

* **An X typed for several selected objects leaves each its own Y and Z.** The whole position was copied before, which put them
  all on one spot. The same goes for scale, rotation and every other vector in the Inspector. Colors still go as a whole.
* **The Animator's timeline follows the playhead** in a clip longer than the panel, when it moves to another frame.

## D-230 What shadow maps need from the RHI (2026-12-16, TODO 0.6)

* **A sampler can compare instead of returning the depth,** and gives 1 where the shader's depth passes against the
  texture's. With reverse-Z that's `GreaterEqual` for "lit". A linear filter blends the results, so edges are soft.
* **The depth bias is part of the pipeline,** a constant and a slope. With reverse-Z it's negative to move things away from the
  light. There's no limit on it (a clamp): not every Vulkan device has one.
* **A pass can write depth alone,** without a fragment shader. Depth that's kept can be read right after the pass, as colors can.
* **The renderer still throws its scene depth away.** Keeping it costs memory bandwidth on phones and Macs, and nothing reads
  it yet. A pass that needs it asks for `StoreOp::Store`.

## D-229 Mip levels, arrays and cubes in the RHI (2026-12-16, TODO 0.5)

* **A texture is 2D, an array or a cube, with any number of mip levels.** A pass renders into one level of one layer, which is
  what shadow cascades, a cube's faces and filtered reflections need.
* **The limits are the ones every device has:** up to 256 layers, and square cubes with 6. A texture that can't exist isn't
  created, and the log says why, the same on both backends.
* **Initial data holds all the levels.** Nothing fills in the smaller ones: they'll be made when textures are imported, where
  the result can be cached and filtered better than by the GPU.
* **Vulkan keeps one layout for the whole texture.** Reading one level while rendering to another of the same texture isn't
  possible yet. Filtering an environment map reads a different texture, so nothing planned needs it.
* **Not yet:** 3D textures and arrays of cubes.

## D-228 3D rotation in scripts: three angles, a direction, or a point to face (2026-12-16, TODO 0.4)

* **`rotation` stays one number around Z.** 2D games use it everywhere. The new `rotation_3d` has the Inspector's X, Y and Z
  degrees, in world space as `rotation` and `position` are.
* **Setting Z keeps X and Y,** from a script, a tween, `scene.instantiate` and 2D physics. Before, they were erased. An object
  turned only around Z goes through the same math as before, so 2D games play the same.
* **2D physics turns a tilted object around its own Z,** as the Inspector does, not around the screen's. For a model turned
  sideways that should roll in the 2D plane, put the body on a parent and the model under it.
* **With X at 90 or -90, Y and Z are the same turn, and it reads as Z.** It read as Y. Setting Z to 45 again and again would
  then have kept turning a plate that lies flat. The Inspector reads it the same way.
* **Forward is -Z,** as for cameras and lights. `look_at` uses it, so it isn't for pointing a sprite's X at something.
* **Not yet:** tweens of `rotation_3d`, and a quaternion in scripts.

## D-227 Meshes read their data from a buffer that grows (2026-12-16, TODO 0.3)

* **Each mesh in view is an entry in a storage buffer,** which its draw finds by its instance number. Before, each had a piece
  of the 256 KB uniform buffer, and about 1,000 meshes ended the program.
* **It's the sprites' buffer code** (D-140), now shared: it doubles when a frame needs more. It starts at 1,024 meshes a frame
  (480 KB) and stops at 262,144, where the rest aren't drawn and the log says so. Vulkan promises only 128 MB for one buffer,
  and that's about where this ends.
* **Still one draw for each mesh.** Drawing equal ones together is TODO 2.5; their data is already laid out for it.

## D-226 One Transform for 2D and 3D, with a 2D layout in the Inspector (2026-12-16, TODO 1.12)

* **There's no separate 2D transform.** A second type would need its own hierarchy math, physics, prefabs, animation and
  script functions, for an object that differs only in what it doesn't use. A scene can mix 2D and 3D objects freely.
* **The Inspector shows 2D objects X and Y, one rotation in degrees, and scale X and Y.** An object is 2D when it has a 2D
  component, a sprite, a tilemap or a 2D camera, and no mesh or 3D light. An empty one follows the view.
* **Nothing that's set is hidden.** An object with a Z, a tilt or a Z scale shows all the axes: Z still decides between things
  with the same Order. So does every 2D object while Show All Axes is on, in the Transform's menu.

## D-225 The onion skin shows the pictures around the one shown (2026-12-16, TODO 1.11)

* **The picture before is red and the one after green,** both faint and behind the current one. They're the neighboring
  pictures, not frames: a held frame would only show itself. A clip that loops goes round.
* **Only while stopped.** Turning it on stops playback. It's a preference, off at first.
* **The preview stands frames on their pivots at one scale,** as the game does. It used to stretch each to the box, which hid
  the misplaced frames an onion skin is for.

## D-224 A clip is edited on a timeline of blocks (2026-12-16, TODO 1.11)

* **A frame held longer is the same cell repeated,** as clips already allow. The timeline shows each run as one block, and
  dragging its end changes how long it's held. The file format and the player didn't need to change.
* **Events stay with their picture** when blocks are moved, stretched or removed. Dragging an event alone moves it.
* **A drag shows its result as it goes** and is one undo step when it ends. Escape puts everything back.
* **Going to a frame stops playback:** a click on the ruler, a block or an event. The preview shows the playhead's frame.
* **The timeline widget knows nothing of sprites** (`editor/app/Timeline`): frames, blocks, markers and a playhead, with the
  panel drawing the blocks and making the changes. 3D clips can use it.
* **The text fields for frames and events stay,** for typing a long list and for working without a mouse.

## D-223 Terrains are set up by marking parts of tiles (2026-12-16, TODO 1.10)

* **Edit Terrains in the Tile Palette** splits each tile into three by three parts. Dragging over the parts that are the
  terrain marks them; starting on a marked part clears them instead. The middle puts the tile in the terrain, the rest say
  which neighbors it's drawn for. A drag, adding, renaming and deleting are one undo step each.
* **A terrain is a brush like a tile.** The brush, rectangle, fill and eraser then fit the cells around them too. With plain
  tiles chosen they change only the cells they touch, so hand-placed tiles stay. The fill takes a terrain's connected cells
  whatever tiles they have.
* **Deleting a terrain keeps its painted tiles.** Marking a tile that's in another terrain moves it.
* **When no tile fits exactly,** a missing edge at the border is better than an edge inside the terrain.
* **The Sandbox's tileset has a terrain, Ground:** grass, its two corners, and dirt.

## D-222 Terrains choose the tile that fits (2026-12-16, TODO 1.10)

* **A terrain is a name and some tiles,** each with the neighbors it's drawn for: any of the eight around it. It's kept in the
  tileset picture's import settings, beside its sprites, so each map that uses the picture has it, and so does a shipped game.
* **Painting one** picks the tile whose neighbors match the cell's, then does the same for terrain cells around it. The result
  depends only on which cells are painted, not on the order.
* **A corner counts only between two sides that do,** which leaves 47 arrangements. A tileset doesn't need them all: the
  closest tile stands in, and sides matter more than corners. Nine tiles for a patch, or 16 for sides alone, work.
* **Tiles with the same neighbors are variants.** Which one a cell gets comes from where it is, so it's always the same. One
  chosen by hand stays while it fits.
* **A tile belongs to one terrain,** and only its own terrain counts as a neighbor. Tiles are numbers in the tileset's grid, so
  maps that cut the same picture into another grid can't share its terrains.
* **The editor and scripts use the same code.**

## D-221 A brush can be a block of tiles (2026-12-16, TODO 1.10)

* **Drag over several tiles** in the Tile Palette, or with the picker over the map, and the brush, rectangle and fill paint
  that block. The palette now shows the tiles in the tileset picture's own rows, so a block there is the block you see.
* **A stroke moves by whole blocks** from where it began: a dragged tree gives a row of trees, not slices of one. The
  rectangle repeats the block from its bottom left corner, the fill from the clicked cell.
* **Empty cells in a block paint nothing,** so a picked tree keeps what's behind it.

## D-220 Rulers and a pixel grid in the 2D view (2026-12-16, TODO 1.9)

* **The pixel grid** draws faint lines between the art's pixels, by the 2D view's own pixels per unit. It fades in as a pixel
  grows from 6 to 10 screen points. Smaller than that, the lines would hide the art. It works with or without the Grid.
* **Rulers** run along the top and left edges, in world units, the same numbers as a Transform's position. Labels go from
  quarters of a unit up close to tens and hundreds far out. Up close there's a tick for each art pixel.
* **Both are on at first,** and each has its own switch in Show and in Preferences. The rulers move the toolbar and tool strip
  in by their own width, and clicks on them don't reach the scene.

## D-219 Parallax moves the picture, not the object (2026-12-16, TODO 1.8)

* **Parallax 2D** gives an object, and everything under it, a Scroll: how much it passes by as the camera moves. It works when
  the game is drawn. Transforms never change, so nothing is saved by accident, undo stays clean, and scripts and physics see
  the object where it was placed.
* **It's drawn where it was placed when the camera looks straight at it.** So a level's background is laid out where the player
  will see it, and the Scene view needs no camera to show it. The Game view and the player show the parallax.
* **The nearest one counts.** An object with its own Parallax 2D isn't also moved by one above it.
* **Repeat** draws the sprites and tiles again wherever the view is, at most 128 times each way. The distance is the size of
  the object's own sprite or tiles, or Repeat Size. Particles, lights and water move but don't repeat.
* **Pixel-perfect cameras** move it by whole screen pixels, so a layer keeps its place on the pixel grid and doesn't shimmer.
* **Not moved:** 3D meshes, and the shapes of Shadow Caster 2D. Shadows are cast from where the caster was placed.
* **The samples use both components** instead of their own camera scripts. Meadow Dash keeps its `CameraFollow`, the same in
  three languages, because it shows how to write one. The Sandbox sky picture now repeats without a step.

## D-218 The camera follows as a component, in whole pixels from its target (2026-12-16, TODO 1.8)

* **Camera Follow 2D** sits beside the Camera: a target, an offset, smoothing, a dead zone and bounds. It moves the camera's
  own position, so scripts, sounds and the Scene view see where it is, and a script can still move it.
* **After everything else has moved:** it runs after `on_late_update`. A script that reads the camera's position there gets
  last frame's.
* **Smoothing is in seconds** and the same at any frame rate. The first time, and in a new scene, it goes straight there.
* **Bounds are the level's corners,** not limits on the camera's position, so they hold at any window size and zoom. A level
  smaller than the view is shown in the middle.
* **Pixel-perfect cameras** keep a whole number of screen pixels to the target while they move. Rounding the camera and the
  target apart made the target shiver by a pixel.
* **Adding it in the Inspector** adds a Camera in 2D mode if there's none, and picks the object tagged Player.

## D-217 Tiles are drawn in blocks that stay on the GPU (2026-12-16, TODO 1.7)

* **A tile layer stores its cells in blocks of 32 x 32.** A block's sprites are made when it first comes into view and kept,
  on the GPU too, until one of its tiles or the tileset changes. Moving the map or the camera changes nothing.
* **32** because a screen of 16-pixel tiles at 1080p then shows about a dozen blocks a layer. Smaller ones mean more draw
  calls, larger ones more to write again for one changed tile.
* **A block is one entry in the list of sprites**, so layers, orders and water treat it like any other. In a layer sorted by
  Y it is one entry for each row, as sprites can stand between two rows. That costs up to 32 draw calls a block.
* **The GPU buffer** starts with 64 blocks (4 MB) and doubles when more are in view, up to 4,096. Blocks out of view give up
  their place only when it's needed.
* **Several tilesets: one for each layer.** A layer's own Tileset and grid replace the tilemap's; empty, as in old scenes,
  uses the tilemap's. Mixing sets within a layer would need a texture for each tile and split its blocks. The Tile Palette
  shows the set of the layer being painted.
* **Tile edges meet exactly,** as neighbors share the same whole-number corners before the map's place and scale apply.

## D-216 Tile ground is an outline for bodies and boxes for queries (2026-12-16, TODO 1.6)

* **Why:** where two boxes meet, bodies catch on the hidden corner. Measured on a row of 1 x 1 boxes, a ball at 60 units a
  second jumped 2.6 units and a box sliding without friction stopped dead. Tiles were merged into bigger boxes, but walls
  and places where one layer takes over from another still had such corners. (`physics-design.md` found no catching for a
  sliding box; this is the case it missed.)
* **Bodies meet the outline:** all of a tilemap's collision layers together, traced into loops, as Box2D chain shapes. They
  know their neighbors, so there is nothing to catch on.
* **Queries see the merged boxes,** because an outline is hollow. Rays, overlaps and the character mover work as before.
* **Smaller solid boxes inside,** 0.1 units in from the edge (less for small tiles), push out what ends up in the ground,
  such as a crate where a script sets a tile. Alone, the outline would let it fall through.
* **One body for each tilemap,** not one for each layer, so walking from one layer to the next is one contact.
* **Show > Colliders** draws the outline.

## D-215 A 2D character is moved, not pushed (2026-12-16, TODO 1.5)

* **Our own mover** (`engine/physics`, `Character.h`), made of shape casts: a step goes sideways along the ground, then
  slides along what it meets, up to five times. Box2D's mover solves planes for capsules only and has no steps, ground
  or platforms, so most of this would have been ours anyway.
* **A gap of 0.01 units** is kept to everything. That is what keeps it from catching on the seams between tiles. A box gets
  slightly rounded corners for the same reason.
* **Velocity is relative to the ground.** Standing on a platform, a velocity of 0 rides along, so a script never adds the
  platform's speed itself. Jumping off keeps that speed.
* **Slopes and steps:** ground steeper than Max Slope is a wall. Ledges up to Step Height are climbed when there is room on
  top, and followed down, so walking down stairs or a slope never leaves the ground.
* **Gravity Scale 0 means no ground:** a top-down character only slides along walls.
* **The component** is Character Controller 2D. It needs a Collider 2D and a Rigidbody 2D, whose Body Type counts as
  Kinematic whatever it says, so triggers, layers and interpolation work as for any body. Adding it in the Inspector adds
  both. It moves in each physics step, after the platforms know where they are going.
* **An entity's `velocity` is the controller's** when it has one, so scripts and path walkers work the same on both kinds.
* **No collision events with walls and floors:** Box2D reports none between bodies that aren't Dynamic. `onGround`, `ground`
  and `onWall` say what it touches.

## D-214 Sorting layers are named and listed in the project; Y-sorting belongs to a layer (2026-12-16, TODO 1.4)

* **The project lists the layers**, back to front (`sorting_layer.Name = order` or `= y`). Sprites, tile layers, particle
  emitters, 2D water and world canvases name one; empty, or a name the project doesn't have, is Default.
* **What decides, in turn:** the layer, the order, then, in a layer sorted by Y, what's lower in front. The order comes before
  Y so that one object can still be put over or under everything else in its layer.
* **By name, not by number,** so layers can be moved and added without changing scenes. The cost: renaming one doesn't follow
  into scenes. The Inspector shows a name that isn't there in red.
* **Y-sorting is a layer's setting**, not a sprite's: things only sort by Y against each other if they all do. Y Sort Offset
  says where a sprite's or emitter's feet are when its pivot isn't there. A tile sorts by its bottom edge, so something
  drawn over several tiles in height belongs in a sprite.
* **Nothing changes without layers.** A layer is added to the order as a multiple of 2^32, and Default is 0, so old projects
  compare the same numbers as before. Water's two orders are within its own layer.

## D-213 Sprites are found by grid or by gaps, and carry a collision shape (2026-12-16, TODO 1.3)

* **Grid** slicing takes a cell size, margin and spacing, and leaves out empty cells. **Gaps** finds groups of touching
  visible pixels, joins those whose rectangles overlap, and puts them in reading order. Both make plain frames (D-210).
* **A frame's collision shape** is a `texture.shape` line in the `.meta`: corners in the frame's pixels. It can be fitted
  to the visible pixels (convex, about eight corners), then changed by hand.
* **Colliders copy it.** A Collider 2D added to a sprite whose frame has a shape starts as that polygon, and "Use
  Sprite's Shape" in the Inspector takes it again. It doesn't follow the sprite's animation: a body whose shape changes
  every few frames pushes itself out of walls and loses its contacts.
* **The Sprite Slicer panel** opens beside the Scene view from a texture's Inspector. Slicing replaces every frame: keeping
  hand-made ones among new cells would renumber both. Each change is one undo step on the texture's `.meta`, the same as
  the Inspector's fields. While the panel has the keyboard, Delete never reaches the scene's selected object.

## D-212 Polygon colliders are cut into convex pieces; events count bodies, not pieces (2026-12-16, TODO 1.2)

* **Collider 2D** gets a Polygon shape: corners in order, either way round, convex or not. Box2D only takes convex
  polygons of up to eight corners, so physics cuts the outline into triangles and joins those that stay convex.
* **An outline that can't be used** (fewer than three corners, crossed edges) gets no shape, a warning in the Console
  when Play starts, and `statusError` as its outline's color in the Scene view.
* **Collision and trigger events are per pair of bodies:** one enter when the first shapes touch, one exit when the last
  part. Before, every shape reported its own, which a collider made of pieces would show. Tile layers gain from it too:
  walking across their merged rectangles is now one contact.
* **The Edit Shape tool** edits it as a polygon shadow (D-142). Changing a collider to Polygon in the Inspector starts
  from its box. A Shadow Caster with Use Collider takes the outline.
* Not a chain shape: those have no inside, so triggers and moving bodies couldn't use them.

## D-211 Small textures are packed together while running, not into files (2026-12-16, TODO 1.1)

* **Textures up to 256 x 256** share pages of up to 1024 x 1024, so sprites, tiles and UI images from different files
  draw in one batch. `stb_rect_pack` (already part of the pinned stb) places them.
* **When:** a texture first gets one of its own, so nothing waits for packing. Once no small texture has arrived for 30
  frames, those loaded since are packed together, one page a frame. The TODO said "at import", but import sees one file
  at a time, and a page of files that aren't used together would only waste memory.
* **What code sees:** `CachedTexture::region` is where the image is in `texture`, and `inTexture()` converts a
  rectangle. Both can change between frames, so a texture handle isn't kept. Previews in the editor stay separate.
* **Two pixels of border** repeat each image's edge, so smooth sampling never shows a neighbor.
* **A changed file** gets its own texture again and is packed with the next ones; its old place stays empty until
  everything in that page is gone.

**Would change if:** texture compression arrives; packing would then belong in the packaging step. *Changed:* games
use pages packed when they're built (D-274); the editor still packs while running.

## D-210 Sprite frames are import settings of their texture (2026-12-16, TODO 1.1)

* **A frame** is a rectangle in the file's pixels, a pivot and an optional name, kept as a `texture.frame` line in the
  texture's `.meta`. They describe the image without changing it, so editing one doesn't import the pixels again, and
  Max size doesn't move them.
* **Who uses them:** a Sprite Renderer, UI Image, particle emitter or animation clip with a 1 x 1 grid. First Frame and
  Frame Count then count the texture's frames. With a larger grid nothing changes: the cells are frames with their pivot
  in the middle, so existing scenes look the same and no migration is needed.
* **The pivot** is where the object is: the sprite turns, scales and flips around it. 0, 0 is the bottom left corner, as
  world y points up. UI images and particles have their own placement and ignore it.
* **One function** (`scene::placeSprite`) answers for drawing, picking, the Rect tool and shapes fitted to a sprite.
* **Off-screen** sprites and particles are skipped in 2D, as tiles were (D-140), with a world unit to spare. A water
  reflection in view keeps what it reflects. The 3D view still draws every sprite.
* **Frames are numbers in the Inspector** for now, next to a picture of them; drawing them on the image is the slicer's
  job (TODO 1.3).

## D-209 Placed sounds use the engine's own volume and pan, not miniaudio's spatializer (2026-12-16, TODO 0.17)

* **Audio Source** gets a Space (Everywhere, Position 2D, Position 3D), near and far distances, a falloff and a pan.
  Everywhere is the default, so existing games sound the same.
* **Listener:** the first enabled Audio Listener, else the game camera. With neither, placed sounds play at full volume.
* **Why not miniaudio's spatializer** (the TODO's approach): its falloffs don't reach silence at the far distance except
  the linear one, a sound passing close by jumps from one side to the other, and its depth can't be ignored for 2D.
  `audio::place()` is a few lines, gives the same answer on every system, and is easy to test.
* **At most 80% to one side**, because hearing a sound in one ear only is unpleasant on headphones. *Now the default of
  each sound's Pan Strength (D-273).* A sound closer than
  the near distance moves toward the middle.
* **Once a frame,** after physics and late updates. A sound that starts is placed before its first sample.
* Distances are world units; the object's scale doesn't change them. No Doppler effect, reverb, or sound blocked by walls.
* The TODO made this depend on 0.4; nothing here needed it.

## D-208 The Profiler times named scopes and render passes, only while it's on screen (2026-12-16, TODO 0.15)

* **CPU:** `core/Profiler.h` records the `AYANA_PROFILE_SCOPE`s of one thread's frame. It's always built in and works
  next to Tracy; with no frame open a scope is one thread-local read. Each scope belongs to a group (game, physics,
  render, wait, other), and a group's time leaves out what's inside it from other groups, so scripts' fixed updates
  count as the game's even though physics calls them.
* **GPU:** `rhi::Device::setTimings / gpuTimes` time each render pass by its `debugName`: timestamp queries on Vulkan,
  counter samples at stage boundaries on Metal. Results come three frames later. Where the GPU can't (some virtual
  machines), the panel says so. The TODO made this depend on the render graph (0.7); the passes that exist already have
  names, so it doesn't wait for it, and the graph's passes will show up the same way.
* **Metal's pass times** add the vertex and the fragment stage. Tile-based GPUs overlap passes, so the sum can be
  more than the frame's GPU time; the panel shows both.
* **Memory:** `Device::memory()` adds up the live textures and buffers as allocated, instead of keeping counters that
  could drift, plus what the process has from the GPU in all.
* **The panel** (mockup 06) is closed until Window > Profiler. It records while it's shown; a click on a frame stops
  recording so it stays. Waiting for the display isn't in the bars: with it, every frame would look full. The editor's
  own time is a fourth, gray color the mockup doesn't have. GPU and Memory are views of the panel, not tabs of their own.

## D-207 A packaged game is the player, one pack file and compiled code (2026-12-16, TODO 0.14)

* **File > Build Game** and `ayana-build PROJECT` make `<Name>.app` on macOS, or a folder on Windows and Linux, in
  `<project>/Builds/<system>`. It's for the system it's made on, so
  each system's is made there (CI tests all three). The package holds the
  player, `game.pak`, the C++ module, the C# code compiled with NativeAOT (so no .NET is needed) and the third-party
  notices. `packaging/` is for the editor and the tool only.
* **The pack** (`core/Files.h`) is a plain list of files and their bytes, not compressed: pictures and sounds already
  are. A mounted pack acts as a folder at its own path, so whatever reads a game's files with `readFile()` works with
  both, and the player has no second way of loading.
* **What's in it:** every asset a game can load, with its `.meta` file. C# and C++ source stays out; Lua is included as
  text. It isn't encrypted: that would only slow down someone who wants the files.
* **Replacing:** a new package is finished first, then takes the old one's place. Anything there that isn't a package
  is an error.
* **The player that ships** is the one next to the tool, so a Debug build of Ayana packages a Debug player.
* **Signing** is ad hoc on macOS, enough to run. A downloaded game needs the developer's certificate and notarization,
  which aren't done yet, nor are icons.

## D-206 Textures and models load on worker threads; what's drawn never shows a stand-in (2026-12-16, TODO 0.12)

* **Workers** read, decode and cache (D-205's import functions); the main thread makes the GPU resources, about 8 MB
  of textures and one model a frame. The player preloads its first scene this way too.
* **Scripts** ask with `assets.preload(path)` and watch `assets.progress(path)`. It follows scenes, prefabs, UI
  documents, animators and clips to the textures and models they name. This replaces the `load_async` D-178 put off:
  `scene.load` itself still switches after the frame, so its order of events doesn't change.
* **No placeholder.** The TODO asked for one. Drawing an asset that isn't ready waits for it instead, as before:
  a stand-in would flicker in every game that doesn't preload, and make screenshots and tests depend on timing.
* A file that changes while it loads is dropped and read again. Only the editor makes thumbnails of textures now.
* `macos-tsan` / `linux-tsan` build with the thread sanitizer.

## D-205 Import settings live in .meta files, results in Library/Cache (2026-12-16, TODO 0.11)

* **Settings** are `key value` lines after the guid in the asset's `.meta` file: `texture.filter smooth`,
  `texture.max_size 1024`, `model.scale 0.01`. Defaults aren't written, and unknown keys are kept, so an older
  editor doesn't lose a newer one's settings. Compression and atlases add theirs when they arrive.
* **Editing:** picking a texture or model in Assets shows its settings in the Inspector; picking an object brings the
  object back. Each change is one undo step on the `.meta` file, and the asset counts as modified, so only it is
  imported again.
* **Results** (decoded and resized images, parsed models) go to `<project>/Library/Cache`, named by the hash of the
  source and the settings that affect it. They can't go stale, so nothing tracks them; a damaged one fails its hash
  and is made again. A model's result also lists the hashes of the `.bin` files a `.gltf` uses. The editor trims the
  folder to 1 GB, oldest use first. It can be deleted at any time.
* `texture.max_size` changes memory, not size in the world: sprites still follow the file's size.
* Smooth filtering samples across cell edges, so sheets that use it need a gap between frames.
* The import functions use only what they're given, so worker threads can call them (TODO 0.12).
