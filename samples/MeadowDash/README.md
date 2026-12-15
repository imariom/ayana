# Meadow Dash

A small three-level platformer, written three times: in Lua, C# and C++. Every version plays the same. It's the
sample game for gameplay scripting (M3-G); the plan is in
[docs/milestones/M3-G-sample-game-plan.md](../../docs/milestones/M3-G-sample-game-plan.md).

| Folder | What's in it |
|---|---|
| `project/` | The project: art, sounds, the hero's animator, prefabs, scenes and settings. Its scenes name scripts with `{{script Name}}` placeholders |
| `lua/`, `csharp/`, `cpp/` | The game's scripts, once per language, with the same names |
| `case.json` | The playtest: input that plays the whole game through |

The scenes are written by `tools/samples/gen_meadow_dash.py` from the level maps in it. Change a level there, run
it, and commit what it writes.

**Playing it:** the playtest makes a project for each language and plays it headless:

```sh
python tests/gameplay/run_parity.py build/<preset>/bin/ayana-player samples/MeadowDash --languages lua
```

**Controls:** A/D or the arrows to run, Space / W / Up or the pad's A to jump, and the mouse button or the right
trigger to throw a pebble toward the mouse.
