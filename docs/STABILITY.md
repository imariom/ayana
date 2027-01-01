# Stability: what is checked, and how

Ayana is checked by about 90 automated tests, run with `ctest` on every machine and by CI on every push. This
page says what they cover, where they run and what speed the engine is held to. The reasons behind each choice are
in [DECISIONS.md](DECISIONS.md) (D-148 to D-158).

## Running the checks

```sh
cmake --build --preset macos-debug
ctest --preset macos-debug           # everything: unit, GPU, editor and player tests
ctest --preset macos-debug -LE gpu   # only the tests that need no window or GPU
ctest --preset macos-debug -L editor # only the scripted editor checks
```

On Linux and Windows use the `linux-debug` and `windows-debug` presets. A clean build has no warnings at
`-Wall -Wextra -Wpedantic`, and CI treats warnings as errors.

## What the tests cover

| Kind | What it proves | Examples |
|---|---|---|
| **Unit tests** | The engine's parts on their own: math, the entity store, reflection, scene files, prefabs, physics, particles, shadows, game UI, Lua, C# and C++ scripting | `scene`, `physics_scene`, `ui`, `script_list`, `csharp_scripts` |
| **Damaged files** | A damaged or hand-edited scene, prefab, image, model, sound, font, project or layout file is refused with a message, or loads and runs. Thousands of corrupted versions, with a fixed seed so a failure can be repeated | `damaged_files`, `script_safety` |
| **GPU tests** | The 2D renderer draws the same picture on Metal and on Vulkan, 3D meshes have the colors their lights and materials give, and every mip level, layer and cube face is uploaded, sampled and rendered to, and depth is rendered and compared as shadow maps need | `render2d_gpu`, `render2d_gpu_vulkan` |
| **Headless playtests** | A game plays the same way every time: a fixed step, scripted keys, and a JSON report of what happened | `playtest`, `playtest_csharp`, `playtest_cpp`, `platformer_cs`, `sample_MeadowDash` and `sample_BerryBump` (one game in Lua, C# and C++, the same report from each; the second for two players) |
| **Player and samples** | The player opens each sample and runs it with no errors | `smoke_player`, `emberwood`, `lost_gate` |
| **Scripted editor checks** | More than 40 runs of the real editor, each one doing what a user does and checking the result. Any check that doesn't hold, and any error logged that the run didn't expect, fails it | below |

### Scripted editor checks

Each check starts the editor with `--debug-<name>` on a copy of a project, so it can save files. It records what
it observes, prints every failure and exits with an error code when something is wrong. The areas:

* **Editing:** selection, duplicate, delete, copy and paste, the move and rect tools, named undo steps and the
  History panel; prefabs (Apply, Revert, instances following); scene files saved and opened again; undo of file
  operations.
* **3D view:** picking by triangle, framing, turning around the selection, local and world axes, the tool strip, and lights.
* **2D tools:** tile painting, lights, particle effects, colliders, shadow shapes and water.
* **Panels:** the Inspector, what follows the selection (icon colors, More, the Scene view's tools), menus, the Assets and FileSystem panels, the command palette, tabs, the UI Designer
  and its Inspector, Assist, fonts, the Profiler.
* **AI agents (Ayana MCP):** an agent connecting over the real socket, the allow prompt, a Proposal's card, Accept as
  one undo step named after the agent, undo, Reject, and the run tools (`--debug-mcp`). `mcp_relay` drives the same
  through `ayana-mcp`, starting before the editor.
* **Play mode:** Play and Stop, the platformer played through, Meadow Dash from its menu (keys pressing game UI, a
  level added with its HUD, pause), the Console, scripts reloading while playing, script cards.
* **C# and C++:** building on open, hot reload while playing, the debugger, compile errors you can click.
* **Layout:** Focus Mode and Fullscreen Panel restoring the layout, also when you quit in either; dragging
  splitters; panel sizes.
* **Panels' own windows:** a panel leaves the editor's window by its tab's menu or by dragging, moves, and docks again by
  either; dialogs, layouts, the interface scale and a restart with one out.
* **Window sizes:** the window from below its minimum size up to 3840 x 2160, at interface scale 100% and 200%;
  every panel stays inside it.
* **First run:** with no settings, the editor copies the Emberwood sample, builds it and opens it; the next start
  shows the Project Hub.
* **A long session:** 600 edits, undone and redone, and Play and Stop again, in a loop; memory must stop growing.

## Where they run

| Machine | What runs |
|---|---|
| **macOS** (CI) | Debug build and the tests that need no GPU; a Release build with warnings as errors |
| **Linux** (CI) | Debug build, the unit tests, then the GPU tests and every editor check on software Vulkan (lavapipe) in a virtual display |
| **Linux, sanitizers** (CI) | Everything above built with AddressSanitizer and UndefinedBehaviorSanitizer, which stop at the first memory error or undefined behaviour |
| **Linux, thread sanitizer** (CI) | The job system's, importers' and audio's unit tests built with ThreadSanitizer, which stops at the first data race. `macos-tsan` also runs the background loading tests on a real GPU (`ctest --preset macos-tsan -R '^(jobs\|import\|render2d_gpu)$'`) |
| **Windows** (CI) | Debug build and the tests that need no GPU |
| **Your machine** | `ctest` runs everything, Metal and Vulkan included |

The .NET SDK is installed on every CI machine, so the C# tests run everywhere.

## Speed budgets

The editor and the player measure themselves with `--frame-stats out.json`: frame times (mean, median, 99th
percentile, worst), frames per second, and memory, after a short warm-up and with vsync off. The `perf_budgets`
test runs four cases and fails when one misses 60 frames a second (16.6 ms):

| Case | Held to | Measured (Release, Apple M1) |
|---|---|---|
| Emberwood in the player | 99% of frames under 16.6 ms | mean 8.3 ms, 99% under 9.8 ms |
| Emberwood playing in the editor | 99% of frames under 16.6 ms | mean 3.8 ms, 99% under 12.3 ms |
| 20,000 moving sprites playing in the editor | 99% of frames under 16.6 ms | mean 11.6 ms, 99% under 14.5 ms |
| 50,000 moving sprites in the player | the mean under 16.6 ms | mean 15.4 ms |

Timing depends on the machine, so the budgets run only in a Release build configured with
`-DAYANA_PERF_TESTS=ON` (the `macos-release` preset has it), not in CI:

```sh
cmake --preset macos-release && cmake --build --preset macos-release
ctest --preset macos-release -L perf
```

## Download size and startup

`tools/perf/measure_package.py` packages Meadow Dash (Lua, 2D) and The Lost Gate (C#, 3D) from a Release build and
measures each game's size, on disk and zipped as it's downloaded, and its startup: from the system creating the process
to the end of the first frame, for the first launch after packaging and the later ones (D-276). CI's macOS job runs it
after its Release build and puts the table in the job summary; it fails over the limits in
`tools/perf/package_limits.json`. Locally it's `package_limits` in `ctest -L perf`.

| Game | Download | On disk | Startup, first launch | Startup, later launches |
|---|---|---|---|---|
| Meadow Dash (CI's macOS runner) | 5.5 MB (limit 7) | 15.3 MB (limit 18) | 2.5 s (limit 5) | 0.8 s (limit 1.5) |
| The Lost Gate (CI's macOS runner) | 10.6 MB (limit 13) | 27.1 MB (limit 32) | 3.8 s (limit 8) | 1.7 s (limit 3.5) |

## Known limits

* Timing budgets aren't checked in CI: shared CI machines vary too much for a fixed limit.
* macOS and Windows CI machines have no GPU, so the editor checks run in CI only on Linux. They run on macOS on
  every developer machine.
* The sanitizers look for memory errors and undefined behaviour, not leaks: leak detection is off (Apple silicon
  doesn't support it, and the presets keep both platforms alike). The long-session check watches memory growth
  instead.
* A display's own scaling can't be changed from a program, so the window checks change the editor's interface scale
  instead. It goes through the same layout code.
* At interface scale 200% on a small laptop screen, a few toolbar controls touch: the screen is too small for that
  much interface.
