# Windswept: cloth

A cape, a flag and a curtain, moved by 3D physics (D-292). Open `samples/Windswept` in the Project Hub and press Play, or
`ayana-player --project samples/Windswept`. The explorer takes a tour by itself (motion matching, as in Stroll) until you
push the left stick or WASD.

* **The Cape** is a child of the Explorer with a Joint Follower on its Spine and a Cloth pinned along its top edge: it
  follows the walk and swings out when the explorer turns or runs. **The Back** is a kinematic capsule on the same
  joint, which the cape falls against.
* **The Flag** is pinned along its left edge by the pole and flies in a wind of 4 units a second; **the Curtain** hangs
  from two hooks in the gateway and stirs in a breeze. Change their Wind, Gusts and Stiffness in the Inspector.
* It's written by `tools/samples/gen_windswept.py`; the `sample_windswept` test checks the files are what it writes and
  that playing it runs without an error.
