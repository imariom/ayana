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
| Scenery, effects, HUD art | `scenery.py`, `fx.py`, `ui.py` (hearts, ember slots, and the panel and button plates the UI 9-slices) |
| Game UI | `build.py`'s `build_ui`: the HUD, banner and prompt, title screen, pause menu and end menu, as [UI canvases](../UI.md) at 480 × 270 in whole steps, with Inter for the words (D-112); they appear with tweens (D-124). The wolves' health bars are world-space canvases (D-126) |
| Layout and effect settings | `build.py` |
| Gameplay | `samples/emberwood/Assets/Scripts/` (player, wolves, pickups, chest, shrine, firelight, canopy fade, and `GameManager` for the state and the UI: Start, Escape to pause, banners and prompts, the HUD) |
| How scripts share | `GameManager` (on the object "Game") holds the game's state and random generator. The others find it and the player once, with [`GetScript`](../SCRIPTING.md#scripts-finding-each-other) (`World.Game()`, `World.Player()`), and ask for the wolves when they need them (`World.Wolves()`). No static state, so everything carries through a hot reload |
| Night, fire and magic | The engine's [2D effects](../SCRIPTING.md#2d-lights-and-particles) (D-088): the camera's night color and bloom, Light 2D, particle emitters, emissive and additive sprites |
| Shadows and the pond | The campfire, torches and lamps cast [2D shadows](../SCRIPTING.md#2d-lights-and-particles) (D-147). The casters are the houses, the well, fences, clutter, rocks, the chest, the hero and the wolves (from the boxes at their feet), and the trunks of the trees near the paths. The pond is a **Water 2D** ellipse that mirrors what stands beyond it, with ripples; it leaves out the ground (Reflect From Order) |
| Y-sorting | The **Standing** [sorting layer](../SCRIPTING.md#2d-lights-and-particles) sorts by Y (D-214); each sprite's **Y Sort Offset** says where its feet are. **Effects** is drawn over it: the slash, fireflies, bursts and health bars |
| Collision | a "Collision" tilemap with an invisible "Bounds" layer round the forest and pond, and boxes at the feet of houses and props |
| Test | `tests/playtest/test_emberwood.py` (ctest `emberwood`): Start on the title screen, a sword fight that must be identical twice, the HUD's hearts and the pause menu, the whole quest (to the end menu) on a test copy, and the generator's determinism when Pillow is installed |

The ground is a single painted picture, not tiles, so its edges can wind. To see tile painting at work, use the
Sandbox sample. The UI is ordinary objects under its canvases: open the UI Designer to see and change it. Turn off
GameManager's **Show Title** (on the object "Game") to play at once.

Regenerate the assets (only needed when changing the generator):

```sh
python3 -m venv .venv && .venv/bin/pip install -r tools/emberwood-assets/requirements.txt
.venv/bin/python tools/emberwood-assets/build.py
```

The scripts are deterministic: movement and combat use the frame's time step, one seeded `Random` (the game
manager's) and no wall clock, so a headless run repeats exactly. The camera is a Camera Follow 2D, which
moves after physics, so it follows where the hero is, not where the hero was.

## Not in this basic version

The full brief ([emberwood-plan.md](emberwood-plan.md)) needs engine features that don't exist yet
([emberwood-gaps.md](../emberwood-gaps.md)): dialogue and quest text, a minimap, shadows cast by
lights (the shadows here are painted), hit-stop, input actions, the bow, bombs and potions,
and NPCs.
