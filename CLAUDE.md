# Ayana: notes for AI assistants

Ayana is a C++20 2D/3D game engine and editor (Metal and Vulkan; macOS, Linux, Windows). Start with
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) (modules and boundaries), [docs/ROADMAP.md](docs/ROADMAP.md)
(milestones), [docs/DECISIONS.md](docs/DECISIONS.md) (why things are the way they are),
[docs/STYLE.md](docs/STYLE.md) (code style) and [docs/design/STYLE.md](docs/design/STYLE.md) (UI style).

## Build and the regression baseline

```sh
cmake --preset macos-debug            # once (linux-debug / windows-debug elsewhere)
cmake --build --preset macos-debug    # must finish with zero warnings
ctest --preset macos-debug            # unit, GPU (Metal + Vulkan) and editor / player smoke tests
```

**The regression baseline** is a clean build plus a full `ctest` pass. Run it before and after each step,
and don't start a step on a red baseline. For editor UI changes, also run the scripted editor checks that
cover the area (`ayana-editor --debug-edit`, `--debug-layouts`, `--debug-prefab`, ...; `ctest -L editor` runs
them all; see docs/STABILITY.md) and look at a `--screenshot`.

## Working rules

* Plan first for a new milestone. Then work in small steps: build, test, and commit each one with a clear
  message. Never leave the build broken.
* Zero warnings at `-Wall -Wextra -Wpedantic`. CI adds `-Werror`.
* Dependencies: the latest stable version, pinned exactly in `cmake/Dependencies.cmake`. Permissive licenses
  only (MIT, BSD, zlib, Apache-2.0; D-003). Ask before adding anything else.
* No console SDK code or NDA API names in this repository. Console backends live in private repos (D-001,
  ARCHITECTURE.md).
* When something is ambiguous, make a sensible choice, record it in docs/DECISIONS.md, and continue.
* Pushing needs the project owner's approval.

## AI and scripting rules

These apply to Ayana's own AI features (M3-B: Assist, the code editor's AI actions, Flow) and to any AI
assistant working on this repository.

* **Proposals only.** The AI never changes the project silently. Every change is a Proposal that is
  previewed, then accepted or rejected (D-044).
* **Everything is undoable.** An accepted Proposal applies as one named undo step. Every editor change,
  including script component edits, goes through the command / undo system (`editor/app/EditorCommands`).
  Add new kinds of change to it; don't write around it.
* **No hidden code generation.** Generated code is visible and readable: Flow's Luau in its split view,
  stubs and the reflection manifest as build outputs. Nothing generated is hidden from the user or run
  without them seeing it.
* **The AI is editor-only.** AI code, providers, keys and prompts never reach `ayana-player`, the engine
  libraries or a shipped game (D-043). Project data is sent to a provider only after explicit opt-in (D-046).
* **Follow docs/design/STYLE.md** for every panel, card and dialog, Assist and Flow included.
* **Theme colors are tokens.** Every color comes from a named token in `editor/app/Theme.cpp` / `Theme.h`.
  Never hard-code a color in a panel. If a mockup and STYLE.md disagree on something STYLE.md doesn't
  cover, ask.
* **Run the regression baseline before and after each step** (above).
