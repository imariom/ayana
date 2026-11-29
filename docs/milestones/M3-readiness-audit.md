# M3 readiness audit (M0 to M2)

> **Closed at the end of M3:** every item below that was Partial or Missing is done. See
> [M3.md](M3.md#m3-b-readiness) for each item's implementation and tests.

Audited on 2026-11-29 at commit `2133fe2`, by reading the code. It checks what M3 and M3-B
([ROADMAP.md](../ROADMAP.md), readiness items a to g; D-043 to D-048) can build on, and what M3 has to fix
first.

**Baseline:** the macOS debug build has no warnings, and `ctest` passes 20 of 20 tests. That includes the
GPU tests on Metal and Vulkan and the editor and player smoke tests. CI last passed on macOS, Linux and
Windows at `73a71a1`. From `89ea31a` to `e414762`, GitHub didn't start the jobs because of the account's
billing. The repo was then made public, and CI runs again from the commit that corrected this paragraph.

## Audit

| Area | Status | Where | What's missing |
|---|---|---|---|
| Reflection | Partial | `tools/reflect/ayana_reflect.py`, `engine/reflect/`, `cmake/Reflection.cmake` | Fields, attributes, enums and component operations work. There is no JSON manifest. Member functions are skipped and doc comments aren't captured. There is no C# side. |
| Command / undo | Partial | `editor/app/EditorCommands.{h,cpp}`, `editor/panels/HistoryPanel.cpp` | Undo covers scene edits only. Not undoable: Project Settings (`editor/app/ProjectSettings.cpp`), asset file operations (`editor/app/AssetOps.cpp`), and the prefab file that Apply writes (from reading the code). A step is whatever changed until the edit ends. There is no way to group edits into one step on purpose. |
| Luau runtime and hot reload | Present (Lua) | `engine/scripting/src/ScriptSystem.cpp`: `reload`, `reloadAll`, a 1 s budget per call, a paused script after an error | Errors are plain log strings. There are no Luau type definitions and no reload status events. |
| Play in editor | Present | `editor/app/EditorApp.cpp`: `play`, `playFromCamera`, `stop`. Keep Values After Play and LIVE edits work. | The player has no headless mode. Scripts and the scene run on frame time (`runtime/main.cpp`, frame loop); only physics uses a fixed step. |
| Text scenes and assets with stable GUIDs | Present | Scene files v2 (`engine/scene`, D-034), `.meta` sidecars from the asset database, scripts included (`samples/Sandbox/Assets/Scripts/*.lua.meta`) | Nothing. |
| Console and log | Partial | `LogEntry` in `engine/core` (sequence, level, time, message), `editor/panels/ConsolePanel.cpp` | Entries have no file, line, column or code fields. Rows can't be clicked to open a location. |
| Docking panels following STYLE.md | Present, 2 violations | `editor/panels/`, `editor/app/Theme.cpp` | Two hard-coded colors for the tile brush preview in `editor/panels/SceneViewPanel.cpp` (the tint and the outline). Animation and Profiler are still placeholders. |
| Editor event bus | Missing | none | No event bus exists. |

## What M3 has to fix first

1. **Reflection manifest (items a and b):** add functions and doc comments to the generator and have it
   write the JSON manifest. The hand-written Lua entity API (`position`, `apply_impulse`, …) must be
   described in the manifest too. Everything else in M3 and M3-B depends on this.
2. **Undo (item c):** add a way to group several edits into one named step, and extend undo beyond the
   scene to project settings, asset operations and prefab files.
3. **Structured errors (item e):** give log entries an optional record (file, line, column, severity, code,
   message), have Lua errors fill it in instead of only logging a string, and make Console rows clickable.
4. **Event bus (item f):** add an editor event bus, then publish the script reload status on it.
5. **Headless player (item d):** add `--headless`, `--max-seconds` and `--report json`. Run scripts and the
   scene on a fixed timestep, and make `time()` and random numbers deterministic.
6. **Theme tokens:** replace the two hard-coded colors in `SceneViewPanel.cpp` with tokens.
7. **C# platformer template:** the Hub's "2D Platformer" template is the Lua Sandbox
   (`editor/app/ProjectHub.cpp`), so the C# version is new work.
