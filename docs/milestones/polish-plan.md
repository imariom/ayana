# Polish milestone: plan

> **Status:** waiting for the owner's OK. No code has changed.

**Goal (the owner's):** make the engine as it is today excellent, **without new big features**. It comes before
M3-B.

**"Done" means:** a new user can open the editor, learn from the samples and make a small 2D game without meeting
a dead control, a misleading message, a crash or a stale doc. Automated checks prove as much of that as they can.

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

**Not yet checked** (phase 1 does this): damaged or hand-edited project and scene files, missing assets, very
large scenes, long editing sessions (memory), window resizing and display scaling, and a first run on a clean
user account. In the debug editor, Emberwood (713 objects) showed about 50 fps in a screenshot; that is one
reading, not a measurement.

## Phases

Each step: regression baseline, build, test, commit, push. Fixes come with a test that fails without them.

### 1. Break it on purpose (find what's left)
* Damaged inputs: truncated and garbled `.scene`, `.prefab`, `project.ayana`, `.meta`; missing and renamed
  assets; broken PNG and WAV files. Rule: **never crash, say what's wrong, never destroy the user's file.**
* Run the tests and editor checks under AddressSanitizer and UndefinedBehaviorSanitizer.
* Measure, in Release: editor and player frame time, startup, Play start, undo on Emberwood, memory over a long
  scripted editing session.
* A walkthrough as a new user: Hub, each template, create objects, script, Play, save, reopen.
* Output: a findings list ranked by severity, added to this document. **You see it before phase 2.**

### 2. Make the checks real
* The scripted editor checks assert their results and exit non-zero on failure; a wrong project gives a clear
  message.
* Register them in CTest, with their project setup, and run them on Linux CI (virtual display) and locally on
  macOS.
* Move them out of `EditorApp.cpp`.

### 3. Fix correctness
* Everything severe from phase 1.
* The three bugs in finding 6.
* C# string arguments without allocations (G11), with an allocation test.

### 4. Finish the surface
* Create menu: Light 2D and Particle Emitter, undoable, with sensible starting values.
* Stale messages fixed. Greyed-out items: your decision below.
* A pass over every panel, dialog, menu and tooltip against [design/STYLE.md](../design/STYLE.md), in all three
  themes and at several window sizes and interface scales, with screenshots.
* Error messages that say what happened and what to do.

### 5. Speed
* Fix what phase 1's measurements show. Targets, in Release on the M1: Emberwood at a steady 60 fps in editor and
  player; no visible stall on undo, save or Play.

### 6. Docs and first impression
* Follow Getting Started on a clean checkout and fix every wrong step.
* README, scripting docs and samples match what the engine does; old limitation lists are updated.
* The website matches, if you want it included.

## Not in this milestone
M3-B (Assist, code editor, Flow), M4 and M5 features; shadows, reflections and further effects (to be listed on
the roadmap); the Animation and Profiler panels' contents; keyboard shortcut editing; isolating crashes in C++
modules.

## Decisions for the owner
1. **Greyed-out items and empty panels.** Recommended: **hide** what isn't built (the 21 items, and the Animation
   and Profiler tabs from the default layout). They make the editor look unfinished. This changes D-026
   ("every control works or says when it arrives") to "every visible control works". The alternative is to keep
   them as a preview of the roadmap.
2. **Windows and Linux.** CI can build and run software-rendered checks, but "top notch" there needs a run on real
   hardware. Do you have a machine you can try them on? Without one, the docs should call both untested on real
   GPUs.
3. **Website:** include it in phase 6?
