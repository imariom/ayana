# Atrium: real-time global illumination

A gallery with three tall windows, a red wall and a green one, lit by light that bounces (D-290). The sun turns slowly,
so its patches of light sweep over the floor; a warm lamp lights the far corner. Open `samples/Atrium` in the Project Hub
and press Play, or `ayana-player --project samples/Atrium`.

* **The Bounced Light object** has a Global Illumination component: a box of probes 16 x 6 x 14 around the room, 0.6
  apart. Select it to change them; turn it off to see the room with the flat ambient light instead.
* **Look beside the coloured walls:** the floor and the pillars nearest the red wall are tinted red, those by the green
  one green. Where the sun falls on the floor, the ceiling above it brightens.
* **The Sun Light turns** (a Rotator, 4 degrees a second); the bounced light follows it within a second.
* It's written by `tools/samples/gen_atrium.py`; the `sample_atrium` test checks the files are what it writes and that
  playing it loads them without an error.
