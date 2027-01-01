# Highland: a landscape

A valley with a lake between mountains, on one Terrain (D-367). Open `samples/Highland` in the Project Hub and press Play, or
`ayana-player --project samples/Highland`. The explorer walks the trail by itself; take over with **WASD** or the arrows.

* **The Valley** object has the Terrain: 256 by 256 units, up to 80 above the object and 20 below. Its Ground file, `Terrain/valley.terrain`, holds 257 heights along each
  side, how much of each of eight layers lies at each (grass, rock, snow, gravel, sand, moss, scree and heather), and the cave. Select it and pick a brush in the Scene view's tools to change it.
* **The layers** are pictures that repeat, each with a normal map. Where they meet, the brighter parts of the pictures stand out first, so stones show through the grass's
  edge. On cliffs the pictures are put on from the side, so nothing is stretched.
* **The cave** (D-468) is part of the same Terrain. A side path leads into it; its walls show the layer Rock, as Cave Walls says, and get darker further in, so there are lanterns. Pick the Cave brush to dig on.
* **What grows there** is the Valley's Foliage (D-368): grass, tall grass and daisies on the layer Grass, heather on Heather, and only where it isn't too steep. Nothing says where a plant stands; the sprout
  brush in the Scene view's tools grows more of a kind or clears it. They sway in the Foliage's Wind and bend away from the explorer.
* **The explorer walks on it** because the Valley's Collider 3D has the shape Terrain.
* **Their steps** ask `ground:terrain_layer(position)` what they're on, in `Scripts/walk.lua`, and sound higher on gravel than on grass. The Console says when it changes, and when there's a roof above.
* **The camera** asks `ground:terrain_point(position)` in `Scripts/follow.lua`, and stays above the hills. A ray from the explorer's head keeps it on this side of the cave's walls.

It's written by `tools/samples/gen_highland.py`; the `sample_highland` test checks the files are what it writes, and that the explorer gets from the gravel onto the grass and
back, and into the cave and out.
