# M3-G: Gameplay scripting, what a whole game needs

> **Status:** all 19 steps done (D-175 to D-191), 2026-12-14; the "Done when" game below is Meadow Dash
> (samples/MeadowDash, [its plan](M3-G-sample-game-plan.md), D-192 to D-194), done 2026-12-15. Planned (D-169 to D-174), 2026-12-14. The owner asked what scripting lacks next to Unity, Unreal and
> Godot, and to plan it with every part in **Lua, C# and C++**. It runs next, then M3-B1 (Ayana Assist): the owner
> agreed (D-169). Done: step 1 (this plan), step 2 (the parity harness: `api_parity` and one `gameplay_<case>`
> test per folder in `tests/gameplay/`) step 3 (game time, pause and quit, D-175) step 4 (timers and events, D-176), step 5 (waiting, D-177), step 6 (scenes, D-178;
> `load_async` deferred), step 7 (prefabs, objects and pools, D-179), step 8 (save data, D-180), step 9 (raw input, D-181), step 10 (input actions, D-182), step 11 (camera and screen, D-183), step 12 (tweens, D-184), step 13 (music and volume, D-185), step 14 (debug drawing, D-186), step 15 (2D physics, D-187), step 16 (tilemaps, D-188), step 17 (pathfinding, D-189), step 18 (sprite animation, D-190) and step 19 (game settings and localization,
> D-191): every step of the plan.

## Why

Ayana's script API (67 functions, every reflected component, 12 lifecycle callbacks) covers one scene's gameplay
well, in three languages from one definition. A whole game needs more: a menu that loads the first level, a pause
menu, saving progress, mouse and gamepad, music that carries on between levels, a camera that shakes. The big
engines all do these from scripts. Today Ayana can't load a scene from a script at all: `game.restart()` only
reloads the current one.

## The rule: three languages, every step (D-169)

* Every new function is an `AYANA_FUNCTION` in `engine/scripting/include/ayana/scripting/Api.h`. The generator
  gives it its Lua binding, its C ABI entry, and its C# and C++ wrappers (D-053, D-054). Nothing is written by hand
  for one language only, except the idiomatic layer on top (below).
* **Each step ships with a parity test:** the same small game logic written three times, in Lua, C# and C++, run as a
  headless playtest (D-055). The three reports must be identical. `tests/gameplay/` holds one project per step with
  `lua/`, `csharp/` and `cpp/` variants. CI already has .NET on every platform and builds C++ modules.
* **Idiomatic in each language.** Same names and behaviour, each language's own shapes:

| | Lua | C# | C++ |
|---|---|---|---|
| Names | `scene.load("Scenes/Level2.scene")` | `Scene.Load("Scenes/Level2.scene")` | `ayana::scene::load("Scenes/Level2.scene")` |
| Callbacks | functions | delegates (`Action`, lambdas) | `std::function` / lambdas |
| Waiting | `wait(1.5)` inside `run(function() ... end)` | `await Wait.Seconds(1.5)` | callbacks (`timer::after`); coroutines later |
| Events | `events.on("coin", fn)` | `Events.On("coin", fn)` / `event` | `events::on("coin", fn)` |
| Values | Luau types | `Vector3`, `Entity`, `string` | `Vec3`, `Entity`, `std::string` |

* SCRIPTING.md shows every new part in all three languages; `docs/api/csharp.md` stays generated.

## Callbacks across languages (D-170)

Timers, events, tweens' "when done" and scene-loaded handlers call back into scripts. The engine never holds a
language's function:

* A script registers a callback and gets a **token**. The engine stores `(language, script handle, token)`; the
  language's runtime keeps the actual function (a Lua reference, a C# delegate, a C++ `std::function`) under it.
* The engine calls back through one new protocol entry, `ayana_invoke(script, token, value)` (Lua: the same in
  `ScriptSystem`). It runs in the frame order the scheduler already owns (D-096): timers and events are delivered at
  the start of the update, before `on_update`, in the order they were raised.
* A callback belongs to the script that registered it: destroyed with it, dropped when its scene unloads, and
  cancellable by its handle. A hot reload keeps tokens; the new code's functions take over where the language can
  (C#: delegates to methods of reloaded classes), and the rest are dropped with a warning.
* **Values that cross languages** are one `Value`: nil, bool, number, string, vector, or entity. Lua tables stay
  in Lua; a game that wants structured data across languages uses JSON text (`json.encode` in Lua,
  System.Text.Json in C#, any library in C++).

## Scenes and what survives a load (D-171)

* `scene.load(path)` replaces the scene **after the current frame**, the way `game.restart()` does today (the
  player and the editor's Play mode already swap scenes safely there).
* `scene.load_additive(path)` adds a scene's objects; `scene.unload(path)` removes them. Each object remembers the
  scene it came from.
* `scene.load_async(path)` reads and prepares on a background thread and returns a handle with `progress` and
  `done`; `activate()` swaps it in at the next frame. For loading screens.
* **Objects that survive:** `entity.keep_on_load = true` (Unity's `DontDestroyOnLoad`) moves the object and its
  children into the next scene. `game.state` also survives.
* `on_scene_loaded(path)` on every script, after the new scene's `on_start`.
* In the editor, a load during Play loads into the Play session; Stop still restores the scene you were editing.
* Paths are scene assets of the project (`Scenes/Level2.scene`); anything else is a script error with the file and
  line.

## Save data (D-172)

* **`save.set(key, value)` / `save.get(key, default)` / `save.has` / `save.delete` / `save.flush()`**: a key-value
  store of `Value`s (like Unity's `PlayerPrefs`), written atomically on `flush` and when the game quits.
* **`save.write(name, text)` / `save.read(name)`**: whole save files (slots), any text, usually JSON.
* Where: the player writes to the OS's per-user data folder (`%APPDATA%`, `~/Library/Application Support`,
  `~/.local/share`) under the project's name. In the editor, Play mode uses `<project>/Library/SaveData`, so testing
  never touches the shipped game's saves; **Run > Clear Save Data** empties it.
* Lua gets `json.encode` / `json.decode`.

## Input actions (D-173)

* **Raw input** first: every key (F1 to F12, punctuation, numpad), the mouse (position in pixels and in the world,
  buttons, wheel), gamepads (buttons by name, both sticks, triggers, several pads, rumble), cursor visible / locked.
* **Actions:** Project Settings > Input names actions ("jump", "move") and binds them to keys, buttons and axes.
  Scripts ask `input.action_down("jump")`, `input.action_pressed`, `input.action_axis("move")` (a vector for 2D).
  Bindings are saved with the project; `input.rebind(action, binding)` changes one at runtime and keeps it in save
  data, for a controls menu.
* `input.axis("horizontal")` stays, as a built-in action.

## The order (D-174)

Foundations first, because later parts use them (callbacks before tweens, time before timers), then what a whole
game needs (scenes, saving), then input and feel, then the bigger systems.

## Steps

Each step: the functions in `Api.h`, the generated bindings, the idiomatic layer in each language, a parity test
in `tests/gameplay/`, SCRIPTING.md in three languages, a clean build, the full `ctest`, and a commit.

**G1: Foundations**

1. **Plan and decisions** (this document, D-169 to D-174).
2. **Parity harness:** `tests/gameplay/run_parity.py` builds and runs the three variants of a project headless and
   compares their reports. A manifest check fails when a function is missing from a language's wrapper. *Done.* It
   found C#'s `UI` shortcuts written apart from the engine (no slider clamp, `Show` / `Hide` without a result, a
   different text lookup order, and `docs/api/csharp.md` naming a `Ui` class that doesn't exist): they now call the
   engine's `ui_*` functions.
3. **Time and the game:** `game.delta()`, `game.unscaled_delta()`, `game.set_time_scale(s)` (0 stops, 0.3 is slow
   motion; physics, particles and animation follow it), `game.frame()`, `game.time()`, `game.pause()` / `resume()` /
   `paused()`, `game.quit()`. *Done:* in the `game` library, not `time` (D-175); parity case `tests/gameplay/time`.
4. **Callbacks, timers and events:** the token protocol (D-170), `timer.after(s, fn)`, `timer.every(s, fn)`,
   cancel; `events.emit(name, value)` / `events.on(name, fn)` / `off`, across languages. *Done* (D-176): events are
   delivered at once; C#'s class is `Timers`; parity case `tests/gameplay/callbacks`.
5. **Waiting:** Lua `run(fn)` with `wait(s)`, `wait_until(fn)`, `wait_frames(n)`; C# `async` methods with
   `await Wait.Seconds(s)` on the game loop (deterministic, main thread, cancelled with the script); C++ timers and
   callbacks (C++20 coroutines are listed for later). *Done* (D-177): built on the timers; C++ adds
   `timer::frames` and `timer::until`; parity case `tests/gameplay/waiting`.

**G2: A whole game**

6. **Scenes:** `scene.load`, `load_additive`, `unload`, `load_async` with progress, `keep_on_load`,
   `on_scene_loaded`, `scene.current`. In the player and in the editor's Play mode. *Done* (D-178), with
   `scene.is_loaded`; parity case `tests/gameplay/scenes`. `load_async` is deferred (D-178): scene files read in
   milliseconds, and the asset database isn't ready for a background thread.
7. **Prefabs and objects:** `scene.instantiate(prefabPath, position?, rotation?, parent?)`, `entity:destroy(delay)`,
   `entity:set_parent`, find by component; a small pool helper in each language. *Done* (D-179): find by component
   is `scene.find_with`; also `entity.exists`; parity case `tests/gameplay/objects`.
8. **Save data:** D-172, `json` for Lua, Run > Clear Save Data. *Done* (D-180): `save.remove` / `remove_file`
   rather than `delete` (a C++ keyword); parity case `tests/gameplay/save`.

**G3: Input**

9. **Raw input:** all keys, mouse, wheel, gamepads, rumble, cursor. *Done* (D-181): pads numbered 1 to 4, nil for any
   pad; the editor never locks the cursor; the headless player injects mouse, wheel and pads; parity case
   `tests/gameplay/input`.
10. **Actions and rebinding:** Project Settings > Input (STYLE.md), D-173, a controls-menu example in the parity test.
    *Done* (D-182): `action_axis` and `action_vector` instead of one function for both; rebinds in save data;
    parity case `tests/gameplay/actions`.

**G4: Feel**

11. **Camera:** `camera.screen_to_world`, `world_to_screen`, the active camera, zoom, `camera.shake(strength,
    seconds)`, `screen.fade(color, seconds)` for scene transitions. *Done* (D-183): `camera.main` / `set_main`;
    `screen.fade(alpha, seconds, color?)`; parity case `tests/gameplay/camera`.
12. **Tweens:** `tween.to(target, field, value, seconds, ease)` on positions and any component field, with easing
    curves, delays, loops and a "when done" callback. *Done* (D-184): options as a table / named arguments /
    designated initializers; `plays` (0: forever) and `yoyo`; `stop`, `finish`, `running`, `stop_all`; parity case
    `tests/gameplay/tweens`.
13. **Audio:** a music track that plays on across scene loads, crossfades, volume groups (master, music, effects,
    voice) for a settings menu, and the Audio Source's settings from code. *Done* (D-185): `music.*`,
    `audio.set_volume` / `volume` / `play_in`, an Audio Source Group, `sound_playing`; parity case
    `tests/gameplay/audio` and a no-device mixer test.
14. **Debug drawing:** lines, boxes, circles and text in the game and Scene views, for one frame or a few seconds;
    left out of release builds. *Done* (D-186): the `draw` library (Lua has `debug`); off in a release player unless
    `--debug-draw`; parity case `tests/gameplay/draw`.

**G5: Systems**

15. **2D physics, complete:** forces, torque, angular velocity, joints (hinge, spring, distance, rope; components in
    the Inspector too), shape casts, contact points and normals in collision callbacks, physics materials. *Done*
    (D-187): one Joint 2D with a Kind; contacts by index (`contact_with(other)` in callbacks); materials as named
    sets in Project Settings; parity case `tests/gameplay/physics`.
16. **Tilemaps:** get and set a tile, world and cell coordinates, flood fill, for destructible and generated levels.
    *Done* (D-188): methods on the map, layers by name, rectangle fill and clear; collision rebuilt once a frame;
    parity case `tests/gameplay/tilemaps`.
17. **Pathfinding 2D:** A* on a grid or a tilemap's solid tiles, with a path-following helper. *Done* (D-189):
    `path.find` (C# `Pathfinding.Find`), `entity:walk_to` / `walking` / `stop_walking`; parity case
    `tests/gameplay/path`.
18. **Sprite animation:** animation clips (an asset) and an Animator 2D state machine (idle, run, jump) with
    parameters set from scripts and events on frames. Its editor is a panel of its own (STYLE.md). *Done* (D-190):
    `.anim` and `.animator` text assets, the Animator panel, `on_animation_event`; parity case
    `tests/gameplay/animation`, editor check `--debug-animator`.
19. **Game settings and localization:** resolution, fullscreen, vsync and frame-rate cap from scripts; string
    tables by language (`text.get("menu.start")`), used by UI Text too. *Done* (D-191): `display.*` as requests the
    player applies; `Localization/<code>.strings` files, a default language in Project Settings, UI Text Key; parity
    case `tests/gameplay/settings`.

## Done when

A small three-level game, **written three times (Lua, C#, C++)**, plays the same in each:

* a main menu scene that loads level 1 behind a fade, with Continue when there's a save;
* a pause menu (`game.pause()`), with volume sliders and a controls menu that rebinds "jump";
* the player moves with keyboard or gamepad and aims with the mouse; a door loads the next level asynchronously,
  the music carries on, and the score survives (`keep_on_load`, `game.state`);
* timers, events and tweens drive pickups and the HUD; the camera shakes on a hit.

In CI, the three variants' headless playtests give identical reports, and an editor check plays it through.

## Not in M3-G

* **3D gameplay** (Jolt physics, character controller, navmesh, skinned animation): M4, which then extends this
  API to 3D.
* **Networking and multiplayer**, and **editor scripting** (custom Inspectors and tools): later milestones of their
  own.
* **Visual scripting**: Ayana Flow (M3-B3), whose nodes come from this same manifest, so everything here becomes a
  Flow node too.
