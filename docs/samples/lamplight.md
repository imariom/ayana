# Lamplight: a game of light and shadow

Ember has a lantern. Gloam, a shade, can walk on shadows. Bring both to the gate before the oil runs out. Open `samples/Lamplight` in the
Project Hub and press Play, or `ayana-player --project samples/Lamplight`.

| Key | |
| --- | --- |
| A, D or the arrows | Walk |
| Space | Jump |
| Tab | Lead the other one |
| E | Put the lantern down or take it; pull a lever |
| Q | Shut the lantern to save oil, or open it |

**The way through:** walk Ember near the first crate, so that its shadow lies across the pit. Lead Gloam over the crate and the shadow to the lever: a
bridge rises for Ember. At the second crate, put the lantern down two steps before it. From below, the light throws the shadow upwards, and
Gloam climbs it to the cliff. The lever there starts the lift for Ember.

How it's made (D-357):

* **Shadows to stand on:** each crate has a Shadow Caster 2D and a Solid Shadow 2D on the collision layer Shadows, which only Gloam's layer, Shade,
  collides with (`project.ayana`). The lantern is a Light 2D with Shadows.
* **The scripts** share what they know in `game.state`. `game.lua` has the rules, `walker.lua` moves both characters, `lantern.lua` holds the light,
  and `lever.lua` and `mover.lua` work the bridge and the lift.
* **Gloam** is drawn by the project's own shader, `Shaders/shade.shader`. The script tells it how much light falls on Gloam (`lighting.at`).
* **The night:** the camera's ambient color, Post Processing, a Haze 2D in front of each layer of hills, another as mist, and three Light 2D cones
  that shine through `leaves.png`, with beams.
* **The drizzle** is a Weather and Time (D-447): the lantern lights the drops, and it's dry behind the crates. Its Time of Day is noon, as the
  camera's ambient light makes the night already.
* The scene, pictures and sounds are written by `tools/samples/gen_lamplight.py`; the scripts and the shader by hand. The `sample_lamplight` test plays
  it to the end with keys, and checks falling, losing and starting again.
