<picture>
  <source media="(prefers-color-scheme: dark)" srcset="editor/assets/branding/logo-full.svg">
  <img alt="Ayana" src="editor/assets/branding/logo-full-light.svg" width="360">
</picture>

Ayana is a 2D/3D game engine and editor written in C++20. Long-term targets are Windows, Linux/Steam Deck,
macOS, consoles, iOS, Android and the Web. It renders with Metal (macOS), Vulkan (Linux, Windows, and macOS
through MoltenVK for development) and Direct3D 12 (Windows).

It makes complete 2D and 3D games: an editor on macOS, Windows and Linux, gameplay in Lua, C# and C++ with hot reload, physics,
animation, game UI, sound, and one-step builds of a finished game. **[FEATURES.md](FEATURES.md) lists every feature, what each still
lacks, and what is still to be built.**

![Ayana editor](docs/design/mockups/dark/01-main-editor.png)
*Target design (mockup). Run the editor to see the current state.*

## Requirements

All platforms: CMake 3.28+, Ninja, Python 3.9+ (build-time code generation, D-032), and internet access on the first configure (CPM downloads pinned
dependencies into `.cache/cpm`).

* **macOS** (Apple Silicon, the main development platform): macOS 14+ with Xcode or the Command Line Tools,
  `brew install cmake ninja`. Renders with Metal. For the Vulkan backend (`--rhi vulkan`, through MoltenVK):
  `brew install molten-vk vulkan-loader`.
  Optional: Apple's Metal Toolchain (`xcodebuild -downloadComponent MetalToolchain`), so that games you build start faster the first time.
* **Linux** (Vulkan): clang, the SDL3 X11/Wayland development packages, ALSA/PulseAudio headers and a Vulkan
  driver. The exact Ubuntu 24.04 package list is in [tools/linux/Dockerfile](tools/linux/Dockerfile).
* **Windows** (Vulkan and Direct3D 12): Visual Studio 2022+ (MSVC) and a GPU driver with Vulkan 1.3. Configure from a
  Developer Command Prompt so CMake finds `cl.exe`. Direct3D 12 (`--rhi d3d12`) is built too.

**Optional, for C# scripting (M3):** the .NET SDK version in [global.json](global.json), currently 11.0.100.
Install it without admin rights with Microsoft's script:
`curl -fsSL https://dot.net/v1/dotnet-install.sh | bash -s -- --version 11.0.100`. It goes into `~/.dotnet`,
where CMake finds it. Without the SDK, everything else builds, and configure prints "C# scripting OFF"
(D-049).

## Build and run

```sh
cmake --preset macos-debug
cmake --build --preset macos-debug
ctest --preset macos-debug                  # unit tests + GPU smoke tests (add -LE gpu to skip those)

./build/macos-debug/bin/ayana-editor        # the editor: the Project Hub (recent projects, templates)
./build/macos-debug/bin/ayana-editor --project samples/Sandbox   # straight into a project
./build/macos-debug/bin/ayana-player        # the Sandbox's start scene, standalone
```

Use `macos-release` for an optimized build. On Linux and Windows use the `linux-debug` / `linux-release` and
`windows-debug` / `windows-release` presets the same way; binaries land in `build/<preset>/bin`.

On macOS, this makes an `Ayana.app` to start from Finder or keep in the Dock (D-234):

```sh
cmake --build --preset macos-release
cmake --install build/macos-release --component ayana-app --prefix ~/Applications
```

It's signed for your own machine only: one that others download needs an Apple certificate and notarization.

To reproduce the Linux CI job on any machine with Docker (software Vulkan through lavapipe, Xvfb for the
window): `tools/linux/build-and-test.sh`.

To find memory errors and undefined behaviour, build with AddressSanitizer and UndefinedBehaviorSanitizer, as CI
does on every push:

```sh
cmake --preset macos-asan && cmake --build --preset macos-asan
ulimit -s 65520 && ctest --preset macos-asan   # sanitizer stack frames are larger than usual
```

On Linux use `linux-asan`, or `AYANA_SANITIZE=1 tools/linux/build-and-test.sh` in Docker.

## The sample game

`samples/Sandbox` opens with **Scenes/Main.scene**, a small platformer. Press **Play** (⌘P):

* **A / D** or the arrows run, **Space / W / Up** jump. Collect coins, **land on slimes** to stomp them (touching
  them from the side sends you back to the start), and reach the door on the far right.
* While playing, edit anything (it's discarded on Stop), type Lua into the Console
  (`scene.find("Player").position = vec(30, 4, 0)`), or edit a script in `Assets/Scripts` and save: it reloads
  in place.

Its other scenes (File > Open Scene, or double-click one in Assets):

* **Scenes/Physics.scene:** the platformer's player walks past a one-way plank, a moving platform over a pit, a
  zone with its own gravity, and a fast ball fired at a thin moving wall.
* **Scenes/Effects.scene:** a 320 x 180 picture with each particle preset, tiles with relief, a lamp casting shadows from crates, a moving box and the
  player, an explosion on **E**, and water that mirrors what stands beside it.
* **Scenes/Showcase3D.scene:** the 3D side: a PBR cube and sphere and glTF models. The scripting API is documented in [docs/SCRIPTING.md](docs/SCRIPTING.md); the C#
API reference is [docs/api/csharp.md](docs/api/csharp.md).


The same game in **C#**: the Project Hub's "2D Platformer (C#)" template (`samples/PlatformerCS`) has its gameplay
in `Assets/Scripts/*.cs` (`PlayerController`, `CoinPickup`, `Slime`, `Goal`, `CameraFollow`, `Hud`). It needs an
editor built with the .NET SDK, and it plays exactly like the Lua version (the `platformer_cs` test checks).

## The 3D sample: The Lost Gate

![The Lost Gate](docs/images/lost-gate.png)

A low-poly autumn forest to explore, in C#: a third-person character, floating stones to ride, star shards to find, and a gate to open. It's the
Project Hub's **3D Adventure** template. See [docs/samples/lost-gate.md](docs/samples/lost-gate.md).

## HD-2D: Glade

![Glade](docs/images/glade.png)

Pixel-art sprites standing lit in a small 3D meadow at dusk: they face the camera, take the light, cast shadows and
have normal maps, and depth of field blurs what's out of focus. See [docs/samples/glade.md](docs/samples/glade.md).

## The default sample: Emberwood

![Emberwood](docs/images/emberwood-village.png)

A small top-down action RPG in C#, with generated pixel art: the editor opens it on first launch, and it's the
Project Hub's **Top-Down RPG** template. `ayana-player --project samples/emberwood` plays it. See
[docs/samples/emberwood.md](docs/samples/emberwood.md).

## Meadow Dash: one game in Lua, C# and C++

A three-level platformer with a menu, settings, a pause menu, save data and two languages, written three times. The
versions play the same, and CI checks that they do. `python tools/samples/export_sample.py samples/MeadowDash lua
MeadowDash-Lua` makes a project to open or play (also `csharp` or `cpp`). See
[docs/samples/meadow-dash.md](docs/samples/meadow-dash.md).

## Editor basics

* **Project Hub:** where the editor starts. Recent projects (search, sort, ⋮ for Show in Finder / Remove), **New
  Project** from a template (2D Platformer, 3D Adventure, 3D Showcase, or an empty 2D / 3D project) and **Open...**. File >
  Project Hub, or the project menu in the top bar, comes back to it.
* **Top bar:** project / scene menu, Play · Pause · Step, search (⌘K), Assist, Undo History and layouts. 2D / 3D is on the
  Scene view's toolbar, and ⌘1–3 hide the left / bottom / right panels. On macOS the menus are in the system menu bar.
* **Time travel:** while Play is paused, the Play banner's timeline goes back through the last 30 seconds: the scene
  shows as it was, the selected object's path is drawn, and Resume goes on from now (D-284).
* **Crash recovery:** the editor keeps a copy of unsaved work and offers to restore it after a crash or force
  quit. It never changes your scene files ([details](docs/SCRIPTING.md#the-recovery-copy-d-093)).
* **Assist:** asks an AI model (OpenAI or Anthropic, with your own key) about the open project. It suggests changes
  as cards; nothing changes until you accept one, and one undo takes it back. Off until you turn it on for a
  project ([details](docs/AI-ASSIST.md)).
* **Command palette (⌘K / Ctrl+K, or click Search):** one search over every menu command (with its shortcut),
  scene objects (select and frame), assets (scenes and prefabs open) and the docs. Start with `>` `@` `#` `?`
  (or press Tab) to search only commands, objects, assets or docs; ↑ ↓ and Enter run.
* **Selection:** click to select (an orange line goes around it); **⌘/Ctrl-click** adds or removes, **Shift-click** in the Hierarchy selects a
  range. Delete, duplicate, copy / paste, the move gizmo and Inspector edits apply to every selected object.
* **Scene view:** **Q W E R T** = select, move, rotate, scale and rect tools (Rect: drag corners / edges to
  resize, Alt from the center, Shift keeps the aspect); **F** frames the
  selection; the **Snap** chip sets grid steps (Ctrl inverts while dragging). 3D: hold the **right mouse button**
  and use **W A S D Q E** to fly, **Alt + left drag** to turn around the selection, the **middle button** to slide and
  the **wheel** to come closer; **X** (or LOC / WLD in the tool strip) turns the gizmo with the object or along the world. 2D: **right/middle drag** pans, the **wheel** zooms, the left tool strip paints
  tiles (with the Tile Palette: drag over several to paint them as a block).
* **Hierarchy:** drag to reparent or reorder, double-click / F2 to rename, right-click for create / duplicate /
  delete. Filter with words, `t:sprite` or `tag:enemy`.
* **Inspector:** edit components, **Add Component**, the ⋮ menu removes one, the checkbox disables it. An object
  can have any number of scripts, each a card with its own `properties`; reorder them from the ⋮ menu or by
  dragging. In Play mode the ⋮ menu's **Keep Values After Play** keeps the values when you press Stop.
* **Prefabs:** right-click an object > **Create Prefab** saves it to `Prefabs/` and links it; drag a `.prefab`
  into the scene to place an instance. The Inspector shows the prefab with **Open**, **Apply** (write this
  instance to the prefab; other instances follow) and **Revert**; an accent bar marks overridden fields.
  Double-click a prefab to edit it like a scene. The Sandbox's coins and slimes are prefab instances.
* **Assets:** drag textures, models, sounds, prefabs and scripts onto the Scene view, the Hierarchy or Inspector fields;
  right-click for Import, Rename, Delete, New Folder / Scene / Script, Show in Finder.
* **FileSystem** (next to Assets): the whole project folder as it is on disk, with an icon for each file type:
  `Assets/`, `Source/` (C++ modules), `project.ayana`, `Library/` (the editor's cache, shown faint). Double-click
  opens a file (scenes in the editor, code in your script editor); right-click for Show in Finder and Copy Path.
  `.meta` files and dotfiles are hidden unless the eye in its header is on. New C++ Behaviour selects the new
  file here, since `Source/` isn't an asset folder.
* **Files:** File > New / Open / Save / Save As (⌘N, ⌘O, ⌘S). Undo / Redo (⌘Z, ⇧⌘Z) cover all scene edits;
  the **History** panel (next to the Console) lists every step and jumps to any of them.
* **Layouts:** View > Layout: Default, 2D, Animation, Scripting, Profiling (⌥1–5), or save your own.
  **Focus Mode** (⇧⌘F) hides the panels around the viewport; **Fullscreen Panel** (⇧Space) lets the panel
  under the mouse fill the window. Both toggle back.
* **Play mode:** Run > **Play From Camera** plays from the Scene view's viewpoint. Fields you change in the
  Inspector while playing get an amber outline; the banner's **Keep selected changes** keeps them on Stop.
* **Project Settings** (File menu): the project name, start scene and **collision layers**: name up to 16
  layers and tick which ones collide. Objects pick their layer in the Inspector.
* **Preferences** (⌘, / File > Preferences): theme (Dark gray, Light gray, Match system), accent color,
  interface scale, density, code font size, startup, autosave, snapping, external editors, graphics backend and
  more, saved per user in `editor-settings.txt`. View > Theme switches themes too.

### Useful options

| Option | Effect |
|---|---|
| `--project <dir>` | Open another project folder (default: `samples/Sandbox`) |
| `--scene <asset path>` | Open a scene instead of the project's start scene (editor and player) |
| `--screenshot out.png --frames N` | Render N frames, save the window to a PNG and exit (editor and player; muted) |
| `--theme dark-gray\|light-gray`, `--size 1440x900`, `--layout <name>` | Start-up theme, window size, layout |
| `--pref key=value`, `--preferences <page>` | Override one preference (as in `editor-settings.txt`); open Preferences on a page (0–9) |
| `--default-layout` | Ignore the saved layout |
| `--chrome custom` | macOS: try the Windows / Linux top bar (borderless window, inline menus) |
| `--no-native-menus` | macOS: draw the menus in the window instead of the system menu bar |
| `--write-sample-scenes` | Regenerate the Sandbox scenes from `engine/scene/src/SampleScenes.cpp` |
| `--project <folder>` / `--hub` | Open that project directly / start in the Project Hub |
| `--upgrade-project` | Create missing `.meta` files and resave every scene in the current format (D-034), then exit |
| `--debug-*` | Scripted checks, run by `ctest` (`--debug-platformer`, `--debug-edit`, `--debug-prefab`, ...; see [docs/STABILITY.md](docs/STABILITY.md)) |
| `--settings-dir <dir>`, `--projects-dir <dir>` | Keep the editor's settings / new projects in another folder (a clean first run) |
| `--frame-stats out.json` | Editor and player: write frame times, memory and startup time when the app exits (vsync off) |
| `--shaders DIR` | Editor built from source: reload this folder's shaders live, not the engine's `shaders/` (D-277) |
| `ayana-player --headless ...` | A deterministic playtest without a window or GPU, reported as JSON (below) |
| `ayana-player --host [PORT]`, `--join ADDRESS`, `--server [PORT]` | A multiplayer game without its menu; the server has no window and runs until it's stopped (`docs/SCRIPTING.md`, Multiplayer) |
| `-DAYANA_ENABLE_TRACY=ON` (CMake) | Enable Tracy profiling |
| `-DAYANA_WARNINGS_AS_ERRORS=ON` (CMake) | Treat warnings as errors (used in CI) |

### Building a standalone game

**File > Build Game** in the editor, or `ayana-build path/to/project`, makes a game for the system you're on:
`<Name>.app` on macOS, a folder on Windows and Linux, in the project's `Builds/` folder. It runs on a computer without
Ayana, .NET or the project. Build Ayana in Release first (`macos-release`, ...) for a fast, small player. On macOS,
a game others download also needs your Apple certificate and notarization, which Ayana doesn't do yet. See D-207.

`ayana-build path/to/project --version 1.2 --zip --check 10` also zips the game and plays it for ten seconds without a window, and fails if there were
errors. `ayana-build path/to/project --setup-ci github` writes a GitHub Actions workflow that does this for macOS, Windows and Linux (D-384).
`ayana-build path/to/project --add-package https://host/talk.git#v1.2.0` adds a package, also from a folder or a `.zip` (D-405).
Four [gameplay packages](docs/GAMEPLAY.md) are in `packages/`: stats and abilities, items, quests and dialogue.
A package, or the project, can also [add to the editor](docs/EXTENSIONS.md) in Lua: panels, menu items, tools (D-407). Players can add [mods](docs/MODS.md) to a
finished game that allows them (D-408).

### Headless playtests

`ayana-player --headless` plays a scene with no window, GPU or audio. It runs at a fixed 1/60 s step with a
simulated `time()` and a seeded `math.random`, so the same options always give the same result. It writes a
JSON report: frames, every log line (script errors with file and line), and the values you asked to watch.

```sh
ayana-player --headless --max-seconds 4 --seed 3 \
    --hold d@0.2-2.5 --hold space@3.0-3.1 \
    --watch Player.position --watch Player.script.properties --watch '=game.state.score' \
    --report json            # or --report-file out.json
```

* `--hold KEY@START[-END]` holds a key (script key names: `d`, `space`, `left`, …) between two times, in
  seconds.
* `--watch` takes three forms:
  * `Name.path`: an object's property or component field (`Player.position`, `Player.SpriteRenderer.fps`);
  * `Name.script.var`: a variable of the object's script;
  * `=expr`: any Lua expression.
* Exit code: 0 ran cleanly, 1 errors were logged, 2 couldn't run. The log goes to stderr; stdout has only
  the report. See D-055.

## Repository layout

```
cmake/            CMake helpers: dependencies (CPM), warnings, shaders, backend registration, patches
engine/core       types, asserts, logger, memory, job system, time, frame stats, profiling hooks
engine/math       vec/quat/mat4
engine/ecs        the entity-component store (sparse sets, Guids)
engine/reflect    component reflection (tables generated by tools/reflect)
engine/assets     project file, asset database, image and glTF import
engine/audio      audio playback (miniaudio)
engine/physics    2D physics (Box2D)
engine/platform   Platform interface + sdl3/ implementation
engine/rhi        Render Hardware Interface + metal/, vulkan/ and d3d12/ (webgpu/ reserved)
engine/render     cameras, meshes, forward + 2D sprite renderer, texture and model caches
engine/scene      scene (entities + components), tilemaps, scene files, prefabs, 2D physics system, particles,
                  2D shadows, game UI, sample scenes
engine/scripting  Luau scripting, the C# host and C++ gameplay modules
managed/          the C# engine API (Ayana.Engine) and runtime (Ayana.Runtime)
sdk/module        the SDK C++ gameplay modules build against
editor/           editor app (Dear ImGui): top bar, layouts, commands, panels
runtime/          ayana-player
packaging/        making standalone games: the library and ayana-build
shaders/          Slang shaders, compiled at build time
packages/         gameplay packages: ayana.stats, ayana.items, ayana.quests, ayana.dialogue (docs/GAMEPLAY.md)
samples/Sandbox   the sample project (scenes, scripts, art, sounds, models)
samples/LostGate  a small 3D adventure in C# (docs/samples/lost-gate.md)
samples/Glade     HD-2D: lit pixel-art sprites in 3D, with depth of field (docs/samples/glade.md)
samples/Expanse   a world of 100 cells streamed in around a flying camera (docs/samples/expanse.md)
samples/Boulders  900 rocks of 1.3 million triangles each and a model of its own, as virtualized geometry (docs/samples/boulders.md)
samples/Atrium    a gallery lit by light that bounces, as the sun turns; upscaling on the keys 1 to 4 (docs/samples/atrium.md)
samples/Contraption  a ball's course of doors, bridges, a lift and a seesaw, one of each 3D joint (docs/samples/contraption.md)
samples/Threshold a cutscene: cameras, doors, fires, a walk and sounds on one timeline (docs/samples/threshold.md)
samples/Hollow    a music box behind a door and a spring in an echoing cave: sound with space (docs/samples/hollow.md)
samples/Highland  a mountain valley to walk around: one Terrain with painted grass, rock, snow and gravel, and a meadow that sways (docs/samples/highland.md)
samples/Lookout   a cabin where a day takes four minutes: rain, storms, snow, night and lamps, on one Weather and Time (docs/samples/lookout.md)
samples/DustRelay one to four explorers carry power cells through a dust storm, each on their own computer (docs/samples/dust-relay.md)
samples/Workbench parcels to sort on belts that are a package with a panel and a tool of its own; takes mods, two included (docs/samples/workbench.md)
samples/NightWatch  an explorer sneaks past guards that see, hear and search, for three star maps (docs/samples/night-watch.md)
samples/Caravan   an outpost in the desert with quests, conversations, a bag, a shop and abilities, from four packages (docs/samples/caravan.md)
samples/Curios    a force field, lava, a hologram, jelly and a burning crate, each a material made of nodes (docs/samples/curios.md)
samples/Fireflies a garden at night whose lanterns light as you catch fireflies, made only with Flow graphs (docs/samples/fireflies.md)
samples/Sketchbook  three pages to draw on: textures made by a script, colors from a data file, drawings kept in saves (docs/samples/sketchbook.md)
samples/TwoMaps   a meadow made in Tiled and caves made in LDtk, played as one level (docs/samples/two-maps.md)
samples/Hexfield  an island that's another one each time, on hexagons or diamonds, and gems to find on it (docs/samples/hexfield.md)
samples/Inkwood   a wood of vector shapes at dusk, and a wanderer on bones whose feet find the ground (docs/samples/inkwood.md)
samples/GalleryOfMirrors  a hall of mirrors, traced by the graphics card or not, to compare (docs/samples/gallery-of-mirrors.md)
samples/MarketDay  a square with a crowd, a shopping list, and settings that let more people play (docs/samples/market-day.md)
samples/Surfaces  lacquer, velvet, wax and leaves, each beside the same thing plain (docs/samples/surfaces.md)
samples/Stroll    the explorer steered by the stick, moved by motion matching (docs/samples/stroll.md)
samples/Windswept a cape, a flag and a curtain in the wind (docs/samples/windswept.md)
samples/Rubble    a wall that breaks where a cannon hits it (docs/samples/rubble.md)
samples/Waterside a lake that ripples and a basin poured full of 50,000 particles (docs/samples/waterside.md)
samples/Breeze    the explorer with 20,000 strands of hair, walking in a breeze (docs/samples/breeze.md)
samples/Countryside a forest painted onto hills, a meadow and a fenced road, placed by rules (docs/samples/countryside.md)
samples/Cave      a dark 2D cave lit by its glowing crystals, light that bounces (docs/samples/cave.md)
samples/Sandfall  1024 x 1024 cells of sand, water, fire and stone; crates that break the ground (docs/samples/sandfall.md)
samples/Lamplight a small 2D game: a lantern, and a shade who walks on the shadows it throws (docs/samples/lamplight.md)
samples/Reef      kelp and fish that bend on their bones: Sprite Skins played by clips (docs/samples/reef.md)
samples/emberwood the default sample: a top-down action RPG in C#
samples/PlatformerCS  the platformer with its gameplay in C#
samples/MeadowDash    a three-level platformer written in Lua, C# and C++ (export one with tools/samples/)
samples/BerryBump     a game for two on a split screen, in Lua, C# and C++; the creatures' faces and bodies are morph targets (docs/samples/berry-bump.md)
tools/            generators for the sample art, sounds and models
tests/            doctest unit tests, GPU and smoke tests, scripted editor checks, perf budgets
docs/             ARCHITECTURE, DECISIONS, ROADMAP, SCRIPTING, STYLE (code), milestones/, design/
```

## Documentation

* [docs/tutorials/first-2d-game.md](docs/tutorials/first-2d-game.md): **start here**: build a 2D platformer from an
  empty project, step by step
* [docs/STABILITY.md](docs/STABILITY.md): what the tests and CI check, and the speed budgets
* [docs/milestones/M3.md](docs/milestones/M3.md): what M3 delivered, how it was verified, known limitations
* [docs/milestones/M2.md](docs/milestones/M2.md): what M2 delivered, how it was verified, known limitations
* [docs/milestones/M1.md](docs/milestones/M1.md): the same for M1
* [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): module boundaries, frame flow, RHI design, adding backends
* [docs/SCRIPTING.md](docs/SCRIPTING.md): scripting in Lua, C# and C++
* [docs/AI-AGENTS.md](docs/AI-AGENTS.md): AI agents (Claude Code, Codex, ...) in the editor through Ayana MCP
* [docs/AI-ASSIST.md](docs/AI-ASSIST.md): Ayana Assist, the editor's own AI panel (OpenAI or Anthropic, with your key)
* [docs/UI.md](docs/UI.md): game UI and the UI Designer
* [docs/DECISIONS.md](docs/DECISIONS.md): decisions and their reasons
* [FEATURES.md](FEATURES.md): every feature, built or still to build
* [docs/ROADMAP.md](docs/ROADMAP.md): milestones M1–M6, as first planned
* [docs/STYLE.md](docs/STYLE.md): code style · [docs/design/STYLE.md](docs/design/STYLE.md): UI style guide

## License

Ayana is licensed under the [MIT License](LICENSE). Third-party components and their licenses are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
