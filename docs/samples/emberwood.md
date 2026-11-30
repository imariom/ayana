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
guard the clearings: they wind up (turning reddish) before they lunge, and take two hits. Five hearts; if you fall,
you wake in the village. The chest in the south-west clearing heals you.

## How it's built

| Piece | Where |
|---|---|
| Art, sounds, map and scene | `tools/emberwood-assets/` (Python + Pillow; fixed seeds, "Ember36" palette, a 5×7 font for the banners). Generated files are committed |
| Gameplay | `samples/emberwood/Assets/Scripts/` (10 scripts: player, wolves, pickups, chest, shrine, camera and HUD, banners, firelight, canopy fade) |
| Y-sorting | `World.Order(footY)`, used by the generator for scenery and by moving scripts |
| Collision | a hidden "Bounds" tile layer round the forest, boxes at the feet of houses, trees' neighbours, fences |
| Test | `tests/playtest/test_emberwood.py` (ctest `emberwood`): a sword fight that must be identical twice, the whole quest on a test copy, and the generator's determinism when Pillow is installed |

Regenerate the assets (only needed when changing the generator):

```sh
python3 -m venv .venv && .venv/bin/pip install -r tools/emberwood-assets/requirements.txt
.venv/bin/python tools/emberwood-assets/build.py
```

The scripts are deterministic: movement and combat use the frame's time step, one seeded `Random` (`World.Random`)
and no wall clock, so a headless run repeats exactly.

## Planned: better visuals

[emberwood-visuals-plan.md](emberwood-visuals-plan.md) plans 2D lighting, bloom and particles in the engine, then new
art and a new map. It's waiting for the owner's OK.

## Not in this basic version

The full brief ([emberwood-plan.md](emberwood-plan.md)) needs engine features that don't exist yet
([emberwood-gaps.md](../emberwood-gaps.md)): dialogue and quest text (a game UI), a minimap, real 2D lights and
shadows (the glows here are translucent sprites), particles, hit-stop, input actions, the bow, bombs and potions,
and NPCs. The banners are pre-drawn images, because there's no text rendering yet.
