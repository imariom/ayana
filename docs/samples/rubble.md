# Rubble: destruction

A wall that breaks where it's hit (D-293). Open `samples/Rubble` in the Project Hub and press Play, or
`ayana-player --project samples/Rubble`. A cannon fires a ball every second and a half, somewhere else on the wall each
time: a hole opens there, its pieces fall and settle, dust rises, and the rest of the wall stands until the next ball.

* **The Wall** has a Collider 3D and a Breakable: 64 pieces, broken by anything faster than 5 units a second, the pieces
  within 0.9 of the hit coming loose. **The Pillar** breaks the same way; **the Crates** move, so a hard enough knock
  breaks one apart whole.
* **The Dust** object is a Particle Emitter 3D that emits nothing by itself: each Breakable names it, and a break moves
  it there and puffs. Scene Lights is on and Shadow is 0.6, so the cloud shades the ground and itself (D-456).
* **Scripts/cannon.lua** only spawns balls and sends them off; breaking needs no script. A script can also break
  something where it likes: `wall:break_at(point, push)`.
* It's written by `tools/samples/gen_rubble.py`; the `sample_rubble` test checks the files are what it writes and that
  playing it runs without an error.
