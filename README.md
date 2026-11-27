# Ayana

Ayana is a 2D/3D game engine and editor written in C++20. Long-term targets are Windows, Linux/Steam Deck,
macOS, consoles, iOS, Android and the Web. The first graphics backend is Metal. The engine is at milestone **M0**:
the editor runs and renders a lit, spinning PBR cube on an infinite grid.

![Ayana editor](docs/design/mockups/dark/01-main-editor.png)
*Target design (mockup). Run the editor to see the current state.*

## Requirements (macOS, Apple Silicon)

* macOS 14+ with Xcode (or the Command Line Tools) and a Metal-capable GPU
* CMake 3.28+ and Ninja: `brew install cmake ninja`
* Internet access on the first configure (CPM downloads pinned dependencies into `.cache/cpm`)

## Build and run

```sh
cmake --preset macos-debug
cmake --build --preset macos-debug
ctest --preset macos-debug                  # unit tests + GPU smoke tests (add -LE gpu to skip those)

./build/macos-debug/bin/ayana-editor        # the editor
./build/macos-debug/bin/ayana-player        # the same scene, standalone
```

Use `macos-release` for an optimized build. `linux-*` and `windows-*` presets exist. On those platforms only the
backend-agnostic modules (core, math, platform interface, RHI interface) and their tests build until the Vulkan
and D3D12 backends land.

### Editor controls

* **Hold right mouse button in the Scene view + mouse** to look around. While holding it, **W/A/S/D** move,
  **Q/E** go down/up, **Shift** is faster and the **mouse wheel** changes the speed. A gamepad also works
  (sticks and triggers).
* **View → Theme** switches between dark and light. The choice is saved per user. On macOS the menus are in the
  system menu bar, and the window's title row holds the traffic lights, search, project name and avatar.
* **View → Reset Layout** restores the default docking layout. Tabs can be dragged to re-dock panels.
* Console commands: `help`, `clear`, `theme dark|light`, `grid on|off`, `select <name>`, `quit`.

### Useful options

| Option | Effect |
|---|---|
| `--screenshot out.png --frames N` | Render N frames, save the window to a PNG and exit (editor and player) |
| `--theme dark\|light` | Start the editor in a theme |
| `--size 1440x900` | Window size in points |
| `--default-layout` | Ignore the saved layout |
| `--no-native-menus` | macOS: draw the menus in the window instead of the system menu bar |
| `-DAYANA_ENABLE_TRACY=ON` (CMake) | Enable Tracy profiling |
| `-DAYANA_WARNINGS_AS_ERRORS=ON` (CMake) | Treat warnings as errors (used in CI) |

## Repository layout

```
cmake/            CMake helpers: dependencies (CPM), warnings, shaders, backend registration
engine/core       types, asserts, logger, memory, job system, time, profiling hooks
engine/math       vec/quat/mat4
engine/platform   Platform interface + sdl3/ implementation
engine/rhi        Render Hardware Interface + metal/ (d3d12/, vulkan/, webgpu/ reserved)
engine/render     camera, meshes, forward renderer
engine/scene      minimal scene (placeholder for the ECS)
editor/           editor app (Dear ImGui), theme, panels
runtime/          ayana-player
shaders/          Slang shaders, compiled at build time
tests/            doctest unit tests + smoke tests
docs/             ARCHITECTURE, DECISIONS, ROADMAP, STYLE (code), design/ (UI style guide + mockups)
```

## Documentation

* [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): module boundaries, RHI design, adding backends and console modules
* [docs/DECISIONS.md](docs/DECISIONS.md): decisions and their reasons
* [docs/ROADMAP.md](docs/ROADMAP.md): milestones M1–M6
* [docs/STYLE.md](docs/STYLE.md): code style · [docs/design/STYLE.md](docs/design/STYLE.md): UI style guide

## License

Ayana is licensed under the [MIT License](LICENSE). Third-party components and their licenses are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
