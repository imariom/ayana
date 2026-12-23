# Cave: 2D global illumination

A dark cave of three chambers, lit by its crystals (D-297). Open `samples/Cave` in the Project Hub and press Play, or
`ayana-player --project samples/Cave`.

* **The Cave Light object** has a Global Illumination 2D component (Intensity 2.5, Bounce 0.7). Turn it off: only the
  torch lights anything, and the crystals glow in the dark by themselves.
* **The crystals** are emissive sprites: each lights its chamber in its own color, cyan or pink, and the light stops at
  the rock walls (Shadow Casters 2D), so each chamber keeps its own color.
* **The torch** is a 2D light with shadows; its light bounces off the rock it falls on, warming the wall near it.
* It's written by `tools/samples/gen_cave.py`, pictures and all; the `sample_cave` test checks the files are what it
  writes and that playing it loads them without an error.
