# Polish milestone: plan

> **Status:** phases 1 to 6 are done (D-091 to D-158): scripting, game UI, physics
> ([physics-design.md](physics-design.md)), effects ([effects-design.md](effects-design.md)) and stability
> ([stability-design.md](stability-design.md), [../STABILITY.md](../STABILITY.md)). Phase 7, the Windows pass, is
> next: the owner runs it.

**Goal (the owner's):** make the engine as it is today excellent. The owner's main concerns are **effects,
particles, physics and scripting**, and they want two additions: a **game UI editor** (extremely important) and a
**mock AI panel**.

The game UI editor is a large new system, not polish. It's included because the owner asked, and it's probably the
biggest single part of this milestone. Everything else strengthens what exists. M3-B and M4 wait.

**"Done" means:** a new user can make a small 2D game, with menus and a HUD, without meeting a dead control, a
misleading message, a crash or a stale doc. Automated checks prove as much of that as they can.

## Decided by the owner
1. **Hide unbuilt UI,** and bring each piece back when it's built (list at the end).
2. **Windows:** the owner has a Windows machine. Testing on it is **the last step**, after everything is built.
3. **Website:** a later milestone.
4. **Several scripts per object:** yes, as an ordered, Unity-like list.
5. **Game UI:** can use fonts installed on the computer and imported font files.
6. **Effects:** include 2D shadows and reflections.
7. **Game UI:** the UI Designer design and mockups are approved; Inter (OFL) is the default game font (D-100).

## Where it stands (audit at `dc8389e`, macOS on an Apple M1)

**Good:**
* Debug and Release builds have no warnings, and all 39 tests pass in both. CI passed for `dc8389e`.
* 24 of the editor's scripted checks ran. With the right projects, none crashed, and the errors they logged are
  deliberate (they test error reporting). Because they only log, this run didn't verify every logged value.
  `--debug-hub` and the window-chrome and docking probes weren't part of it.
* No TODO or FIXME comments in the engine, editor or runtime.

**Weak:**

| # | Finding | Evidence |
|---|---|---|
| 1 | **Particles and 2D lights can't be created from the menus.** Create > Particle System is greyed out though emitters exist; there's no Light 2D entry. They're reachable only through Add Component | `EditorMenus.cpp` |
| 2 | **21 menu items are greyed out** (build and packaging, point and spot lights, materials, shaders, UI canvas, help links and more) | `later(...)` in `EditorMenus.cpp` |
| 3 | **Stale messages:** "arrives later in M1" when opening some assets; build targets labelled "(M2)" | `AssetsPanel.cpp`, `TopBar.cpp` |
| 4 | **Animation and Profiler are empty panels** | `EditorApp.cpp` |
| 5 | **The editor checks can't fail.** They only log, so CI runs none of them beyond the smoke tests, and a regression shows only if someone reads the log. `csharp`, `hotreload` and `cpp` hit an engine assertion (a crash) when given the wrong project | this audit |
| 6 | **Known bugs and gaps in existing features:** raycasts ignore collision layers; changing a layer during Play doesn't update physics; quitting in Fullscreen Panel saves the one-panel layout | `M2.md` |
| 7 | **Script garbage:** every string passed from C# to the engine allocates (`Input.Pressed("space")` every frame) | `M3.md`, gap G11 |
| 8 | **Platforms:** the editor has never run on a real Windows or Linux GPU; C# debugging is verified only on macOS | `M2.md`, `M3.md` |
| 9 | **`EditorApp.cpp` is 2,299 lines,** mixing the editor with its scripted checks | line count |
| 10 | **Old limitation lists** still describe things since fixed (M1: interim scene format, whole-scene undo copies) | `M1.md` |

**Not yet checked** (the break-it passes in phases 2 to 6 do this): damaged or hand-edited project and scene files, missing assets, very
large scenes, long editing sessions (memory), window resizing and display scaling, and a first run on a clean
user account. In the debug editor, Emberwood (713 objects) showed about 50 fps in a screenshot; that is one
reading, not a measurement.

## Phases

Every step: regression baseline, build, test, commit, push. Each fix comes with a test that fails without it.
Each feature area (2 to 5) **starts by trying to break what exists** (damaged data, edge cases, measurements) and
ends with a demonstration you can try. **You see each area's findings and design before I build it.**

| Order | Phase | Why here |
|---|---|---|
| 1 | Tidy the surface, mock AI panel | Small and visible |
| 2 | Scripting | Game UI needs better events and script-to-script access |
| 3 | Game UI | The most important addition |
| 4 | Physics | |
| 5 | Effects and particles, shadows and reflections | |
| 6 | Stability, speed and docs | A last pass over everything |
| 7 | Windows | The owner's choice: after everything is built |

Testing Windows last means problems that only show there are found late. CI keeps building and testing on Windows
(without a graphics card) after every step, which catches compile errors early.

### 1. Tidy the surface, mock AI panel
* Hide the 21 greyed-out items and the Animation and Profiler panels (this changes D-026 to "every visible control
  works").
* Create menu: Light 2D and Particle Emitter (restores "Particle System" as the real thing).
* Fix stale messages.
* **Assist panel, mock:** a docked chat panel following [design/STYLE.md](../design/STYLE.md): example prompts,
  replies from fixed scripts, a thinking state, and a proposal card with Accept and Reject. It is **clearly marked
  "Preview"**, calls no AI service, sends nothing anywhere and **never changes the project**. Editor only. I'll
  show you a screenshot to adjust. Making it real is M3-B.

### 2. Scripting
**Done** (2026-11-30, D-093 to D-099).
* **Findings and design:** [scripting-design.md](scripting-design.md), approved.
* **Several scripts per object.** Today: at most one Lua, one C# and one C++. Proposed: each object has an ordered
  list of scripts, any language, the same one more than once if wanted. The Inspector shows each as its own card:
  add, remove, reorder, enable. Undo, prefabs, hot reload, collision callbacks and headless tests follow.
  **Existing scenes still open** and are converted.
* **Scripts finding each other:** `GetComponent<Health>()` for a script, and the same in Lua and C++.
* **Fixed-step update** (`OnFixedUpdate`) for steady physics and gameplay.
* No memory allocations when C# passes text to the engine.
* Break-it pass: script errors, infinite loops, destroying objects inside callbacks, hot reload during Play.

### 3. Game UI

**Done** (2026-11-30, D-102 to D-112): everything below, and Emberwood's UI. Guide: [../UI.md](../UI.md).
* **First, mockups and a design for your approval:** [../design/ui-designer.md](../design/ui-designer.md)
  (approved, D-100). The steps: [game-ui-plan.md](game-ui-plan.md).
* **Fonts:** from the project, from those installed on the computer, or imported, with their licensing shown.
* **Runtime:** a UI canvas that scales to any screen; panels, images (stretchable borders), text (real fonts,
  through `stb_truetype`, already a dependency), buttons and progress bars, then toggles, sliders, text input
  and scrolling lists; anchors and row, column and grid layouts; mouse, keyboard and gamepad navigation.
* **UI Designer panel:** a canvas where you drag, resize and snap elements, with an element tree, anchor presets,
  preview resolutions, undo and reusable prefabs.
* **Scripting:** click and change events; setting text, values and visibility from C#, Lua and C++.
* **Proof:** Emberwood gets a real HUD, title and pause menus and shrine prompts, replacing its picture banners.
* Delivered in stages you can try: text and images; layout and the designer; buttons and navigation; the rest.

### 4. Physics (2D)
**Done** (2026-12-12, D-129 to D-136).
* **Findings and design:** [physics-design.md](physics-design.md), approved (D-129).
* The two known bugs: raycasts ignore collision layers; changing a layer during Play does nothing.
* **Gravity is fixed in the code** at -20: make it a project setting.
* Scripts can only cast rays: add overlap checks (what's inside this circle or box).
* Check fast objects passing through walls, stacking, jitter at high frame rates, moving platforms and collider
  editing in the Scene view. Joints and polygon colliders are listed as findings, for you to decide.

### 5. Effects and particles
**Done** (2026-12-12, D-137 to D-147): everything below. Sandbox's Effects scene and Emberwood show it.
* Particle editing: restart and pause the preview, and ready-made starting points (fire, smoke, sparks, rain,
  magic).
* Missing basics: fading in, a middle color and size over a particle's life, particle rotation, circle-shaped
  spawning, one-shot effects.
* Lights and bloom: edge cases, many lights, large views, performance.
* **2D shadows:** lights cast shadows from houses, trees, characters and tiles (the rest of gap G1), with soft
  edges, per-light and per-object switches, and editable shapes in the Scene view.
* **2D reflections:** water that mirrors what stands beside it, with ripples. Both are shown in Emberwood, and both
  are off by default, so existing projects don't change.

### 6. Stability, speed and docs
**Done** (2026-12-13, D-148 to D-158). Design: [stability-design.md](stability-design.md); what is checked:
[../STABILITY.md](../STABILITY.md).
* The fragile-input and memory-error checks over the whole engine; editor checks that pass or fail, run by CI, and
  moved out of `EditorApp.cpp`; the remaining bug in finding 6 (Fullscreen Panel).
* Measure and fix speed. Target, in Release on the M1: Emberwood at a steady 60 fps in editor and player.
* Getting Started on a clean checkout; README, scripting docs and samples match the engine.

### 7. Windows
* I write the steps and a checklist (build, tests, editor, Emberwood, C# scripting, UI and fonts, display scaling).
* You run it and send me the logs and screenshots; I fix what fails, and you check again.

## Not in this milestone
The website; M3-B's real AI, code editor and Flow; M4's 3D and M5's packaging; the Animation and Profiler panels;
keyboard shortcut editing; isolating crashes in C++ modules; physics joints and polygon colliders (D-129).

## Several scripts per object: other engines
| Engine | Behaviour |
|---|---|
| Unity | Any number of script components on an object, including the same one twice |
| Unreal | An actor has one class, plus any number of components with their own logic |
| Godot | One script per node; you add child nodes for more |

Ayana's per-language limit comes from its entity system (one component of each type), not from a design choice
anyone made for scripting.

## Open for the owner
* Nothing at the moment. (Phase 3's questions were answered on 2026-11-30: the [UI Designer
  design](../design/ui-designer.md) is approved, and Inter is the default game font, D-100.)

## Hidden until built (bring each back with its feature)
* **Menus:** Create Material, Find References, Shading Mode (Unlit, Wireframe), Play on Device, the whole Build
  menu (Build & Run, Build Settings, Cook Content, Platform, Package for Store, Clean Build Cache, Open Build
  Folder), Search Docs, What's New, Sample Projects, Report a Bug, Check for Updates, Point Light, Spot Light,
  Shader (Slang). Canvas came back in phase 3 as Create > UI. Particle System came back in phase 1 as Particle Emitter 2D.
* **Panels and layouts:** Animation (M4) and Profiler (M6), with the "Animation" and "Profiling" layout presets.
* **Top bar:** the Build & Run button (M5), the account button, and the run target's menu (other platforms and
  devices).
* **Project Hub:** Asset Store, Engine Versions and the console-modules card (M5).
* **Scene view:** the 3D view's Lit / Unlit / Wireframe menu.
