# Hexfield: another island each time

A traveler goes up to four steps a turn to find five gems on an island, on a board of hexagons or of diamonds (D-377, D-380). Open `samples/Hexfield` in the Project Hub and press Play, or
`ayana-player --project samples/Hexfield`. Click a yellow cell to go there. **N** makes another island, **Tab** shows this one on the other board, and **A** lets the traveler go by itself.

* **The island** is made by `Scripts/island.lua`: smooth noise (`levels.noise_at`) is the height of each cell, lower towards the edge. What it is, is written into a plan with `levels.set`,
  and then laid onto the tilemap. The same seed gives the same island: change `seed` on the object Game.
* **The two boards** are tilemaps whose **Grid** is Hexagonal and Isometric. The script doesn't know which one it is on: `cell_neighbor` says what's beside a cell.
* **The marks** come from walking outwards from the traveler, a step at a time. `path.find` finds the way that it walks by itself.
* **Trees and mountains** are taller than their cells, and stand on a sorting layer that's sorted by Y, so the traveler goes behind them and in front.
* **The blocks** show their sides, as their picture is taller than a cell and Tile Offset moves it down.
* **The sea is solid** through a layer of see-through tiles, so that finding a way goes around it.
* It's written by `tools/samples/gen_hexfield.py`. The `sample_hexfield` test checks the files are what it writes, that the traveler gets to all the gems on both boards, and the clicks.
