# Atrium: light that bounces, and reflections

A gallery with three tall windows, a red wall and a green one, lit by light that bounces (D-290). The sun turns slowly,
so its patches of light sweep over the floor; a warm lamp lights the far corner. Open `samples/Atrium` in the Project Hub
and press Play, or `ayana-player --project samples/Atrium`.

* **The Bounced Light object** has a Global Illumination component: a box of probes 16 x 6 x 14 around the room, 0.6
  apart. Select it to change them; turn it off to see the room with the flat ambient light instead.
* **Look beside the coloured walls:** the floor and the pillars nearest the red wall are tinted red, those by the green
  one green. Where the sun falls on the floor, the ceiling above it brightens.
* **The Reflections object** has a Reflection Probe as large as the room (D-358): the polished floor and the metal ball mirror the walls and the
  windows by it. Keep Up to Date is on, as the sun moves. Its Post Processing 3D has Screen Reflections, which add what's in the picture, such
  as the plinth in the floor. Turn off one, then the other.
* **The beams at the windows** are the sun in the fog (D-359): the Sky object has Light in Fog at 8, and Fog Patches make it look like dust.
* **The mosaic on the floor and the crack between the windows** are decals (D-360): a material in a box, with its own bumps and its own shine. Select
  Mosaic and move it with W: it slides over the floor, and onto the plinth.
* **1, 2, 3 and 4 set how large the picture is drawn** (D-363) before it's brought to full size: full, three quarters, two thirds, half. A script on
  Reflections sets the Post Processing's 3D Size. **5** sets a Target FPS of 120 (D-459): as small as that takes. Turn on the statistics to see the frame time.
* **The Sun Light turns** (a Rotator, 4 degrees a second); the bounced light follows it within a second.
* It's written by `tools/samples/gen_atrium.py`; the `sample_atrium` test checks the files are what it writes and that
  playing it loads them without an error.
