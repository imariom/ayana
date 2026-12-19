# Sandfall: simulated pixel worlds

A world of 1024 x 1024 cells where everything is sand, water, fire, wood or stone and behaves like it (D-298). Open
`samples/Sandfall` in the Project Hub and press Play, or `ayana-player --project samples/Sandfall`.

* **The World object** has a Pixel World component (Hills, seed 4): stone hills under dunes of sand, a lake, and trees
  of wood. Change the seed for other hills, or Terrain to Empty for a blank world.
* **Its script, `weather.lua`,** pours sand from three spouts and water into the lake (`paint_cells`), and finds the
  trees (`pixel_at`) to set them alight one by one: they burn down into smoke.
* **The crates** are ordinary 2D bodies: they land on the stone and sand, and the ones that fall far enough break the
  ground where they hit.
* It's written by `tools/samples/gen_sandfall.py`, its crate picture too; the `sample_sandfall` test checks the files are
  what it writes and that playing it runs without an error.
