# Reef: sprite mesh deformation

Kelp that sways and fish that bend as they swim: sprites with meshes and bones (D-299). Open `samples/Reef` in the
Project Hub and press Play, or `ayana-player --project samples/Reef`.

* **Each kelp** has a Sprite Skin with four bones up its stalk, each hanging from the one below, and an Animator 2D
  playing `sway.anim`: each bone turns a little more than the one below, a little later, so the stalk waves. Their
  Animator speeds differ, so they don't sway together.
* **Each fish** has four bones: Body, Head ahead of it, Tail behind and Fin at its end. `swim.anim` turns the tail and fin
  back and forth and squeezes the body a little. Its animator has two states on that clip, Swim and Dart (at 2.6 times
  the speed), and goes to Dart while the `speed` parameter is above 2.
* **Its script, `fish.lua`,** swims it across and back, darting now and then (`set_anim_float("speed", ...)`), flips it
  at the edges, and tilts its head the way it's rising with `turn_bone("Head", ...)`, on top of the clip.
* **In the editor**, select a fish and look at its Sprite Skin: Make Again makes its mesh from its outline; Bones and
  Weights turn on the Scene view's tools. Pick `swim.anim` in Assets to see its tracks in the Animator panel, and the
  selected fish posed at the playhead.
* It's written by `tools/samples/gen_reef.py`, its pictures and meshes too; the `sample_reef` test checks the files are
  what it writes and that playing it runs without an error, and `editor_check_skin` edits a fish's mesh, bones and weights.
