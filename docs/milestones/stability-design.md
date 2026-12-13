# Polish phase 6, stability, speed and docs: findings and design

> **Status:** approved (D-148), with the owner's answers to the three questions:
> - the sanitizer job runs on every push;
> - every editor check runs in CI;
> - large scenes aim at what the industry considers excellent: 50,000 moving sprites at 60 fps in the player, 20,000
>   while playing in the editor.
> The steps below include those answers.
> **Done** (2026-12-13): 6.1 (D-149: S1 to S3, the damaged-files test, Lua compiled once per file; D-150: fonts
> checked before stb_truetype reads them, damaged images, models, sounds, project files and layouts); 6.2 and 6.3
> (D-151 to D-155: sanitizers on every push, every editor check passes or fails on its own in `ctest`); 6.4 (D-156:
> quitting in Fullscreen Panel or Focus Mode); 6.5 (D-157: frame stats, speed budgets, a long editing session);
> 6.6 (D-158: a first run, window sizes and UI scale); 6.7 (the docs). What is checked now:
> [../STABILITY.md](../STABILITY.md).

The plan ([polish-plan.md](polish-plan.md), phase 6) asks for:
- the fragile-input and memory-error checks over the whole engine;
- editor checks that pass or fail, run by CI, moved out of `EditorApp.cpp`;
- the Fullscreen Panel bug (finding 6);
- speed: Emberwood at a steady 60 fps in Release on the M1, in the editor and the player;
- Getting Started on a clean checkout, and docs and samples that match the engine;
- the audit's "Not yet checked" list: damaged or hand-edited files, missing assets, very large scenes, long sessions,
  window resizing and display scaling, a first run on a clean account.

## How it was checked (at `03459a4`, macOS, M1)

* **Sanitizers:** a build with AddressSanitizer and UndefinedBehaviorSanitizer (`build/asan`), running the whole
  `ctest` suite except `debugger_wait` and `emberwood`. Leak detection is off: macOS on Apple silicon doesn't support it.
* **Damaged files:** a new harness corrupts five sample files (Sandbox Main, Physics and Effects scenes, Coin.prefab,
  the C# platformer's scene). With a fixed seed, it flips bytes, cuts, repeats or truncates ranges, inserts stray
  brackets, quotes and keywords, and swaps numbers for extremes (NaN, infinity, 1e30, the integer limits). Each version
  must either be refused with a message, or load, save, load again and run three frames. 3,000 versions ran under the
  sanitizers.
* **Missing and broken project files:** a Sandbox copy with its textures and the player script deleted, then with
  `project.ayana` empty and filled with garbage, opened in the editor and the player.
* **Speed:** Release build. Time per frame is the difference between a 300-frame and a 1,500-frame run, so startup
  is left out. The display runs at 60 Hz.
* **Memory:** peak memory of 600- and 4,000-frame runs in Release (and up to 6,000 in Debug), plus heap snapshots and
  memory-region maps of a running Debug editor.
* **Large scene:** Sandbox's Main scene with 20,000 extra sprites.
* **Clean checkout:** a fresh `git clone`, configure, build and full `ctest`, in the scratchpad.

## Crashes and undefined behaviour

| # | What happens | Found by | Effect |
|---|---|---|---|
| S1 | `extractFontFace` (Font.cpp) keeps a pointer into its output buffer, grows the buffer, then writes through the pointer: **use after free** | ASan, `text` test | Choosing a face other than the first from a `.ttc` collection. Many macOS system fonts are collections. Today it may work by luck, give a corrupt font or crash. |
| S2 | A particle **Rate** large enough (1e30 from a file; very large typed values) **hangs forever**: the pending count never goes down, because subtracting 1 from it changes nothing | the harness (it hung) | The editor freezes on opening such a scene, or as soon as someone types the value. **Fixed in the working tree:** the pending count is capped at one emitter's worth. |
| S3 | A shadow caster point that is NaN (a damaged file) turns into an `int`: undefined behaviour | UBSan, harness | Usually harmless on ARM, but undefined. The fix: refuse non-finite points when building outlines. |

Everything else ran clean under the sanitizers: 47 of 49 `ctest` tests pass, and the two failures are S1 and S3.

Of the 3,000 damaged files, 2,591 were refused, every one with a message naming the line. The other 409 loaded,
saved, reloaded and ran without any further problem. The scene format holds up well.

## Missing and damaged project files

* **Missing textures:** the player and the editor warn and draw without them. **Missing script:** a Console error,
  and play goes on. Both are good.
* **Garbage or empty `project.ayana`:** both apps open the project with default settings, **but say nothing**. If
  the start scene can't be read, nothing tells the user why the project opened on an empty scene.

## Speed (Release, M1)

| Case | Frame time | Notes |
|---|---|---|
| Emberwood, player | **6.0 ms (167 fps)** | No frame cap in `--frames` runs |
| Emberwood, editor, editing | **16 ms (60 fps)**: the display's rate | The CPU part is 5.5 ms; the rest is waiting for vsync |
| Sandbox +20,000 sprites, player | **23 ms (43 fps)**, 550 MB | About 22 KB of memory per sprite entity |
| Sandbox +20,000 sprites, editor | 16 ms (60 fps), 530 MB | Not playing, so no physics or scripts |

**The 60 fps target is met for Emberwood** in both apps, with headroom. Not measured yet:
- **steadiness**, meaning the worst frames rather than the average, which "steady 60 fps" is about;
- Emberwood **playing inside the editor**;
- where the time goes in the large scene.

## Memory over long sessions

* **Release, from 600 to 4,000 frames:** the player stays at 176 MB, the editor on Sandbox at 117 MB, and the editor
  on Emberwood goes from 193 to 196 MB. **No leak found.**
* **Debug** grows from 127 to 204 MB over 6,000 frames, but the heap doesn't grow (75.9k to 76.7k blocks). The
  growth is the program's own code being paged in (`__TEXT` grew by 7 MB in 30 s), plus allocator slack.
* **Not covered:** the runs left the editor idle. A long *editing* session (hundreds of edits, undo and redo, play and
  stop) wasn't measured.

## Editor checks

* There are **41 `--debug-*` checks**. Each drives the editor for some frames and **logs** what it did. **None sets an
  exit code**, so a person has to read the log; CI runs none of them.
* `ctest` runs four editor tests (smoke_editor, editor_recovery, editor_commands, smoke_player).
* `EditorApp.cpp` is 2,458 lines. Some checks are still in it; the rest are in `Debugging.cpp` (1,401 lines).
* Some checks change the project they run on (`--debug-prefab` changed the real Sandbox in phase 5), so as tests they
  must run on a copy.

## Fullscreen Panel (finding 6)

Fullscreen Panel replaces the dock layout with a one-panel layout, and keeps the old one in memory
(`m_fullscreenRestore`). Quitting saves whatever is docked to `editor-layout.ini`, so the next launch has one panel,
and the old layout is lost. Focus Mode hides panel areas the same way and will be checked for the same problem.

## First run on a clean account

The editor keeps its settings, recent projects and layout in `SDL_GetPrefPath` (`~/Library/Application Support/Ayana/
Editor` on macOS). That folder **can't be redirected**: macOS ignores `HOME`. So a first run (Emberwood copied to
`~/Ayana Projects` and opened, D-087) can only be tried by deleting the owner's own settings. It isn't tested anywhere.

## Window resizing and display scaling

Not checked. There's no scripted check that resizes the window or changes the scale factor.

## Docs that don't match the engine

* **README:**
  * "Polish (in progress)" lists only game UI. Physics (phase 4) and effects (phase 5) aren't there.
  * The sample section doesn't mention the Physics and Effects scenes.
* **polish-plan.md:** the status line still says phase 5 is in progress.
* **M3.md and emberwood-gaps.md (G11):** they say the generated C# allocates a byte array for every string
  argument. That was fixed in D-098 (`Utf8Text` with `stackalloc`), but both still list it as open.
* **Getting Started on a clean checkout:** a fresh clone of `03459a4`, following the README's three commands. It
  configures in 140 s (downloading every dependency), builds with zero warnings, and passes all 49 `ctest` tests
  (`debugger_wait` left out, since it waits for a debugger). The commands work as written.

## Design: the steps

**6.1 Crashes and fragile input.**
* Fix S1, S2 and S3.
* Commit the damaged-files harness as the `damaged_files` test, at 400 versions per file (about 15 s in Debug).
* Add more harnesses of the same kind for the other readers: `.meta`, `project.ayana`, preferences and layouts, UI
  files, tilemaps, images, fonts and WAV. Images, fonts and WAV are fed truncated and bit-flipped copies of real files.
* `project.ayana` that can't be read gives a warning in the Console.
* Each finding gets a test that fails without its fix.

**6.2 Sanitizers in CI.**
* A `macos-asan` preset (address and undefined-behaviour sanitizers).
* A CI job on Linux, on every push, that builds it and runs the tests: Linux runners are the cheapest, and
  lavapipe makes even GPU tests possible.

**6.3 Editor checks that pass or fail.**
* Every check reports through one `check(condition, what)` call. A failed check makes the editor exit with code 1 and
  print what failed.
* Checks move out of `EditorApp.cpp` into `editor/app/checks/`, one file per area. `EditorApp` keeps only the option
  parsing and a table of names to check functions.
* Each check becomes a `ctest` test labelled `editor` (GPU, so Linux CI runs them under lavapipe), on a copy of the
  project made by the test.
* Checks that need .NET or a debugger keep their own labels and are skipped where those are missing.

**6.4 Fullscreen Panel and Focus Mode on quit.**
* On quit, if either mode is on, the saved layout is the one from before, written through the same code path as
  View > Layout.
* A check: turn the mode on, quit, start again, and expect the full layout.

**6.5 Speed and memory, measured by the tools themselves.**
* `--frame-stats` for the player and the editor: the mean, the 99th percentile and the worst frame, plus peak memory,
  as JSON.
* A `perf` test label, not run by CI by default. Its budgets: Emberwood under 16.6 ms at the 99th percentile in
  Release, in the player and while playing in the editor.
* A bunnymark-style scene (moving sprites) and the 20,000-sprite scene. Profile, fix what dominates, and find what
  costs 22 KB per entity. Target: 50,000 moving sprites at 60 fps in the player, 20,000 while playing in the editor.
* A scripted long editing session (`--debug-long-session`: 500 edits, undo and redo, ten play/stop cycles), which
  fails if memory keeps growing after the first round.

**6.6 First run and window size.**
* An `AYANA_SETTINGS_DIR` environment variable (and `--settings-dir`) for where the editor keeps its settings.
  Then a `first_run` test: an empty folder, so Emberwood is copied and opened.
* A `--debug-resize` check: resize from the minimum size up to 4K, at scale factors 1 and 2, with a screenshot at
  each size. It fails if a panel lays out off-screen or the window goes below its minimum.

**6.7 Docs.**
* README, polish-plan.md, M3.md and emberwood-gaps.md corrected.
* The Getting Started steps run on a clean clone, as written.
* A "Stability" page in docs listing what CI checks, for the website.

## Questions for the owner

1. **Sanitizers in CI:** add a Linux sanitizer job on every push (about 15 more minutes of CI)? The other choices are
   running it nightly, or not at all and only by hand.
2. **Editor checks in CI:** run all 41 on Linux CI (adds about 10 minutes), or only a core set (edit, layouts, prefab,
   play, scene-io, colliders, effects, water), with the rest by hand?
3. **Large scenes:** is 60 fps with 20,000 sprites a target for this phase, or is it enough to make sure Emberwood-sized
   scenes are fast and record the large-scene numbers?
