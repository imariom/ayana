# Inkwood: a wood of curves, and a wanderer on bones

A wanderer goes through a wood at dusk with a lantern, over hills and on a raft across a ravine, and gets seven fireflies (D-378, D-379). Open `samples/Inkwood` in the Project Hub and press
Play, or `ayana-player --project samples/Inkwood`. **A** and **D** walk, **Space** jumps. The lantern reaches for a firefly that's near.

* **The wood is drawn from shapes**, not pictures: the ground, the three rows of pines, the moon, the stars, the stones and the lights are all **Shape 2D**. Their edges stay sharp at any size.
* **The ground** is two closed curves with a grass picture along the edges that look up (`from 35 to 145`), and a **Collider 2D** of shape Outline, so that what's seen is what's walked on. Select
  Ground and move its points to make other hills. The grass and the sky are the only pictures beside the wanderer's.
* **No walk is drawn anywhere.** `Scripts/wanderer.lua` keeps each foot where it was put until the body has gone past it, then swings it to its next place on the ground (`physics.raycast`).
  `reach_for` bends the knees, and the hips go down on a slope until the lower foot stands.
* **The lantern's arm** reaches for the nearest firefly with `reach_for`, the head looks at it with `look_toward`, and `turn_bone` lets the lantern hang and the scarf blow.
* **The raft** goes along the curve Track with `path_length` and `path_position`.
* The skeleton is in the JSON that Spine writes, made by the script below and not by Spine.
* It's written by `tools/samples/gen_inkwood.py`. The `sample_inkwood` test checks the files are what it writes, that all the fireflies can be got, the raft, the ravine and both ends.
