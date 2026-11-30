# Emberwood: First Night

![Emberwood](../images/emberwood-village.png)

Ayana's default sample: a small top-down action RPG, all gameplay in C#. It opens on the editor's first launch (as
your own copy in `~/Ayana Projects/Emberwood`), and the Project Hub has it as the **Top-Down RPG** template. It needs
an editor built with the .NET SDK.

## Play

| Key | Action |
|---|---|
| WASD / arrows / left stick | move |
| Space or J | sword (turns to the nearest wolf in reach) |
| R | play again after winning |

Find the three ember shards in the forest clearings, then bring them to the shrine north of the village. Wolves
guard the clearings: they wind up (flashing red) before they lunge, and take two hits; a bar over each shows
its health. Five hearts; if you fall,
you wake in the village. The chest in the south-west clearing heals you.

## How it's built

| Piece | Where |
|---|---|
| Art, sounds, map and scene | `tools/emberwood-assets/` (Python + Pillow, fixed seeds). Generated files are committed |
| Colors and drawing helpers | `palette.py`: a dark-to-light color ramp per material |
| Characters | `characters.py`: the hero is placed pixel by pixel; wolves are shaped, lit and given spirit flames |
| Ground | `ground.py` paints one image: grass, winding paths, cobbles, the pond, the forest floor and soft shadows |
| Scenery, effects, HUD | `scenery.py`, `fx.py`, `ui.py` (the banners use a 5×7 font drawn there) |
| Layout and effect settings | `build.py` |
| Gameplay | `samples/emberwood/Assets/Scripts/` (10 scripts: player, wolves, pickups, chest, shrine, camera and HUD, banners, firelight, canopy fade) |
| How scripts share | `GameManager` (on the object "Game") holds the game's state and random generator. The others find it and the player once, with [`GetScript`](../SCRIPTING.md#scripts-finding-each-other) (`World.Game()`, `World.Player()`), and ask for the wolves when they need them (`World.Wolves()`). No static state, so everything carries through a hot reload |
| Night, fire and magic | The engine's [2D effects](../SCRIPTING.md#2d-lights-and-particles) (D-088): the camera's night color and bloom, Light 2D, particle emitters, emissive and additive sprites |
| Y-sorting | `World.Order(footY)`, used by the generator for scenery and by moving scripts |
| Collision | a "Collision" tilemap with an invisible "Bounds" layer round the forest and pond, and boxes at the feet of houses and props |
| Test | `tests/playtest/test_emberwood.py` (ctest `emberwood`): a sword fight that must be identical twice, the whole quest on a test copy, and the generator's determinism when Pillow is installed |

The ground is a single painted picture, not tiles, so its edges can wind. To see tile painting at work, use the
Sandbox sample. The HUD and banner objects sit at the map's corner while editing; the camera script moves them
into place in Play.

Regenerate the assets (only needed when changing the generator):

```sh
python3 -m venv .venv && .venv/bin/pip install -r tools/emberwood-assets/requirements.txt
.venv/bin/python tools/emberwood-assets/build.py
```

The scripts are deterministic: movement and combat use the frame's time step, one seeded `Random` (the game
manager's) and no wall clock, so a headless run repeats exactly. The camera moves in `OnLateUpdate`, after
physics, so it follows where the hero is, not where the hero was.

## Not in this basic version

The full brief ([emberwood-plan.md](emberwood-plan.md)) needs engine features that don't exist yet
([emberwood-gaps.md](../emberwood-gaps.md)): dialogue and quest text (a game UI), a minimap, shadows cast by
lights (the shadows here are painted), hit-stop, input actions, the bow, bombs and potions,
and NPCs. The banners are pre-drawn images, because there's no text rendering yet.
