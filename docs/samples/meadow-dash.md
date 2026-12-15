# Meadow Dash

![Meadow Dash's first level](../images/meadow-dash-level.png)

A small three-level platformer, **written three times: in Lua, C# and C++**. The three versions play the same, frame
for frame, and CI checks that they do. It's the sample game for gameplay scripting (M3-G); the plan is in
[M3-G-sample-game-plan.md](../milestones/M3-G-sample-game-plan.md). It uses the Sandbox's art and sounds.

## Play

Make a project for the language you want, then open it in the editor or play it:

```sh
python tools/samples/export_sample.py samples/MeadowDash lua    MeadowDash-Lua
python tools/samples/export_sample.py samples/MeadowDash csharp MeadowDash-CSharp   # needs the .NET SDK
python tools/samples/export_sample.py samples/MeadowDash cpp    MeadowDash-Cpp      # needs a C++ compiler
ayana-editor --project MeadowDash-Lua
ayana-player --project MeadowDash-CSharp --build-scripts
```

| Key | Action |
|---|---|
| A / D, arrows, left stick | run |
| Space, W, Up, pad A (Settings can rebind it) | jump |
| Mouse button, right trigger | throw a pebble toward the mouse |
| Escape, pad Start | pause |

Pick up the coins, knock slimes out with pebbles or jump on them, and reach the door. Falling or walking into a
slime costs one of three lives. The door saves your progress, so **Continue** on the menu starts from the level you
reached. Settings has the volumes, fullscreen, English or Portuguese, and the jump key. It's kept between runs.

## What each part shows

| Script | What it does | Scripting features |
|---|---|---|
| `Menu` | the main menu | buttons calling script methods, save data, `screen.fade`, `scene.load`, `scene.load_additive`, music |
| `Settings` | the settings menu, added over the menu or the pause menu | sliders and a toggle, volume groups, `display`, `text.set_language`, `input.last_pressed` and `rebind` |
| `Level` | each level's start, and the score | `scene.load_additive` (the HUD), events (`points` in, `score` out), state that lasts between levels |
| `Hud` | score, lives, level name, pause menu | `ui.set_text`, a tween on a UI field, `game.pause` / `resume`, events |
| `Player` | the hero | input actions, raycasts, the Animator 2D and its clip events, `scene.instantiate`, `camera.shake`, `input.rumble`, collisions |
| `Coin` | pickups | tweens (an endless yoyo, a fade with `on_done`), triggers |
| `Slime` | enemies | `walk_to` across the tilemap |
| `Pebble` | thrown stones | triggers, `destroy(delay)` |
| `Door` | the level's end | waiting (Lua `run` / `wait`, C# `await`, C++ timers), save data, `scene.load` |
| `CameraFollow` | the camera | `on_late_update`, `game.view_size` |

**How state lasts between levels:** Lua keeps the score and lives in `game.state`, C# in a static class (`GameState.cs`)
and C++ in inline globals (`GameState.h`). Scripts of every language talk through **events**.

**UI methods are named per language:** Lua `new_game`, C# `NewGame`, C++ `newGame`. The scenes say
`{{method new_game}}`, and the export fills in the language's spelling (D-192).

## How it's built

| Piece | Where |
|---|---|
| Scenes, prefabs, animator, strings, settings | `tools/samples/gen_meadow_dash.py`: the levels are text maps in it. It writes `samples/MeadowDash/project/` |
| Scripts | `samples/MeadowDash/lua/`, `csharp/`, `cpp/` (the same names in each) |
| A project for one language | `tools/samples/export_sample.py` |
| Test | `samples/MeadowDash/case.json`, played by `tests/gameplay/run_parity.py` (ctest `sample_MeadowDash`): the whole game with injected input, every language giving the same report. `editor_check_sample` plays the Lua export in the editor |
