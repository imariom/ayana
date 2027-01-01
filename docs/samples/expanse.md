# Expanse: world streaming

A world of 10 x 10 cells of 32 units, each its own scene in `samples/Expanse/Assets/World/cell_X_Z.scene`, streamed in
around a camera that flies a slow loop over all of it (D-288). Open `samples/Expanse` in the Project Hub and press Play,
or `ayana-player --project samples/Expanse`; the log says how many cells came in and went, and the most a frame spent on
it.

* **The World object** has a World Streamer: the folder of cells, their size (32), Load Distance (90) and Unload
  Distance (120). Select it to see the cells as a map in the Inspector: a click opens a cell's scene to edit; an empty
  square makes a new cell there.
* **Far Distance** (400) shows the cells beyond Load Distance as well, without loading them (D-467): their trees and rocks are
  there to the horizon, and their markers stand still until they come in.
* **Each cell** has its ground, ten trees, four rocks and a marker that turns. Fly away and back: the marker comes back
  turned as far as it had, not as its file says, as a cell that goes keeps how its objects were.
* It's written by `tools/samples/gen_expanse.py`; the `sample_expanse` test checks the files are what it writes and that
  playing it streams cells in.
