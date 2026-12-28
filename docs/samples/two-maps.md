# Two Maps: one level from Tiled, one from LDtk

A meadow made as a Tiled map, and the caves behind it made as an LDtk world, in one scene (D-376). Open `samples/TwoMaps` in the Project Hub and press Play, or
`ayana-player --project samples/TwoMaps`. Run with **A** and **D** or the arrows, jump with **Space**, and find the way out at the end of the caves.

* **The maps are placed like prefabs:** `Maps/meadow.tmx` and `Maps/caves.ldtk`. Open one in its own program, change it and save: the scene has the change.
* **Both have the same tiles,** `Maps/tiles.png`.
* **What's solid** in the meadow is each layer with the property `collision`. In the caves it's what's painted with the value `walls` in the layer Walls.
* **The slopes** have their collision shape drawn on their tiles, in `Maps/tiles.tsx`.
* **Coins and slimes are this project's prefabs.** An object with the class `Coin`, or an LDtk entity called Coin, becomes `Prefabs/Coin.prefab`. Each slime's `speed` comes from the map.
* **The way out** is a rectangle called Exit in the LDtk world: a trigger, with its name as its tag.
* It's written by `tools/samples/gen_twomaps.py`, and running that again writes over changes to the maps. The `sample_twomaps` test checks the files are what it writes, and plays from the
  start to the way out.
* The LDtk file follows the schema of LDtk 1.5.3. Neither map has been opened in its own program yet.
