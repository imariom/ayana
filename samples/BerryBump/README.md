# Berry Bump

A small game for two on one screen, written three times: in Lua, C# and C++. What it shows and how to play it is in [docs/samples/berry-bump.md](../../docs/samples/berry-bump.md).

| Folder | What's in it |
|---|---|
| `project/` | The project. Its scene names scripts with `{{script Name}}` placeholders |
| `lua/`, `csharp/`, `cpp/` | The game's scripts, once per language, with the same names |
| `case.json` | The playtest: input that plays a whole round |

`tools/samples/gen_berrybump.py` writes `project/`. Change the island there, run it, and commit what it writes.
