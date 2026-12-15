# M3-G sample game: Meadow Dash

> **Status:** done 2026-12-15 (D-192 to D-194): steps 1 to 5 below, on branch `m3g/sample-game`. Planned 2026-12-15. This is the M3-G plan's "Done when" game
> ([M3-G-gameplay-scripting-plan.md](M3-G-gameplay-scripting-plan.md#done-when)), built on branch
> `m3g/sample-game`.

## What it is

**Meadow Dash** is a small three-level platformer, **written three times (Lua, C#, C++)**, that plays the same in
each. It reuses the Sandbox's art, sounds and font (tileset, hero, slime, coin, Inter), so it needs no new assets.

* **Main menu** (`Menu.scene`): Continue (only when there's a save), New Game, Settings, Quit. New Game and
  Continue fade out, then load the level. The music starts here and carries on through every level.
* **Three levels** (`Level1` to `Level3.scene`), each a tilemap with coins, slimes, pits and a door at the end.
  * The hero runs and jumps with the keyboard or a gamepad (the `move` and `jump` input actions). It aims with the
    mouse and throws pebbles at slimes (`fire`).
  * The hero's Animator 2D plays idle, run and jump, and a clip event plays the footsteps.
  * Coins bob with a tween. Picking one up emits an event that the HUD answers.
  * Slimes patrol between two points with `walk_to`. Touching one from the side hurts the hero: the camera shakes,
    the pad rumbles, and a life is lost.
  * The door saves progress, fades out and loads the next level. The score and lives survive the load
    (`game.state`).
  * After level 3, a "You win" banner shows, the save is cleared, and the game goes back to the menu.
* **HUD and pause menu** (`Hud.scene`, loaded additively by each level): score, lives and the level name, from
  events. Escape or the pad's Start button pauses (`game.pause()`). From the pause menu: Resume, Settings and Quit
  to the menu.
* **Settings** (`Settings.scene`, loaded additively from the main menu or the pause menu, then unloaded):
  * volume sliders (master, music, effects) and fullscreen;
  * the language (English and Portuguese, `Localization/en.strings` and `pt.strings`);
  * "Rebind jump", which waits for a key (`input.last_pressed`, `input.rebind`).
  * Settings are kept in save data.

## Layout

The sample has the same layout as a parity case, so the same harness tests it:

```
samples/MeadowDash/
  README.md
  case.json        the playtest: injected input that plays the whole game through, and what it must report
  project/         the project (assets, scenes and settings); scenes hold {{script Name}} placeholders
  lua/  csharp/  cpp/    the game's scripts, once per language, with the same names
```

* `tools/samples/gen_meadow_dash.py` writes the scenes and prefabs from short text maps of the levels. Scene
  files are verbose, and the levels are easier to read and change as maps.
* `tools/samples/export_sample.py samples/MeadowDash lua <dir>` writes a project for one language. You can open
  it in the editor or play it in the player.
* **UI methods differ by language** (D-108: "the name is written as in the script"). So a scene can also hold
  `{{method new_game}}`, which becomes `new_game` in Lua, `NewGame` in C# and `newGame` in C++. Each language
  keeps its own naming.

## Steps

Each step ends with a clean build, a full `ctest` and a commit.

1. **Harness and level 1 in Lua.** `run_parity.py` learns `{{method}}`, a report prefix other than `parity:`
   (the game prints `game: ...`), and running a sample. The generator, the copied assets and level 1 with the
   hero, coins and the door. A playtest that finishes level 1. A CTest entry.
2. **The whole game in Lua.** Menu, HUD, pause, settings, levels 2 and 3, slimes, pebbles, save and Continue, the
   two languages. The playtest plays through the whole game: the menu, a pause, a rebind, all three levels and
   the win.
3. **C#.** The same scripts in C#; the playtest gives the same report as Lua.
4. **C++.** The same in C++; CTest runs all three.
5. **Export, editor check and docs.**
   * `export_sample.py`.
   * An editor check that opens the Lua export and plays it (`--debug-sample`).
   * `docs/samples/meadow-dash.md` and the README's samples list.
   * A screenshot.

## Done when

* All three languages finish the playtest with the same report, in CI.
* The editor check plays the game.
* The M3-G plan's "Done when" list is met item by item; step 5 checks it off in this file.

### Checked off

* A main menu that loads level 1 behind a fade, with Continue when there's a save: `Menu`.
* A pause menu (`game.pause()`) with volume sliders and a controls menu that rebinds "jump": `Hud` and `Settings`.
  Settings opens from the pause menu and from the main menu.
* Keyboard or gamepad through input actions, aiming with the mouse: `Player` (pebbles thrown toward the mouse).
* A door loads the next level; the music carries on, and the score survives: `Door`, `Level`. Loads are deferred to
  the end of the frame (D-178); `load_async` is still to come.
* Timers, events and tweens drive pickups and the HUD, and the camera shakes on a hit: `Coin`, `Level`, `Hud`,
  `Player`.
* The three variants' headless playtests give identical reports: CTest `sample_MeadowDash`. An editor check plays
  it: `editor_check_sample`.
