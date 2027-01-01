# Windswept: cloth

A cape, a flag, a curtain and a paper screen, moved by 3D physics (D-292, D-462). Open `samples/Windswept` in the Project
Hub and press Play, or `ayana-player --project samples/Windswept`. The explorer takes a tour by itself (motion matching, as
in Stroll) until you push the left stick or WASD.

* **Space** throws the stone through the paper screen, and **C** cuts the curtain. Until you press one of them, both happen
  by themselves, every ten seconds. They're mended six seconds later.
* **The Cape** is a part of the explorer's own model. Its Cloth has Part set to `Cape` and Pinned to Painted: the points
  that are painted black, along the shoulders, follow the skin. Stays Within keeps the rest near the back. **The Back** is a
  kinematic capsule on the spine, which the cape falls against.
* **The Screen** is a model too, painted black along its rim, with Tears At at 1.15. `Scripts/show.lua` throws the stone.
* **The Curtain** hangs from two hooks in the gateway and stirs in a breeze. The script cuts it with `cut_cloth`, and mends
  it by switching its Cloth off and on.
* **The Flag** is pinned along its left edge by the pole and flies in a wind of 4 units a second. Change its Wind, Gusts and
  Stiffness in the Inspector.
* It's written by `tools/samples/gen_windswept.py`, which also makes the cape and the screen; the `sample_windswept` test
  checks the files are what it writes and that playing it runs without an error.
