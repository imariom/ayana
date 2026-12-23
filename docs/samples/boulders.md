# Boulders: virtualized geometry

A valley of 900 rocks, each of 1.3 million triangles (1.2 billion in all), drawn as virtualized geometry while a camera
glides low between them (D-289). Open `samples/Boulders` in the Project Hub and press Play, or
`ayana-player --project samples/Boulders`.

* **Every rock is a Mesh Renderer with Mesh: Rock,** the built-in rock, made on a worker thread the first time one is
  drawn (a few seconds; until then the rocks aren't drawn). Each is scaled and turned its own way, with its own grey.
* **Near rocks are drawn in full detail, far ones in a few clusters each.** The GPU picks, every frame and for every
  rock, the clusters whose detail the pixels need. Turn on the Scene view's statistics to see how many clusters and
  triangles that is; it stays near two million however many rocks there are.
* **How far off a simpler cluster may be** is half a pixel, as for the whole-mesh levels of detail (D-267): never
  enough to see it change.
* **The 16 standing stones are a model of the project's own** (D-362), `Models/stone.glb`, with a color picture and a normal map. In
  its import settings **Geometry** is **Virtual**. It has only 43,000 triangles, as a larger file doesn't belong in the repository: use a scan
  of a few million the same way.
* It's written by `tools/samples/gen_boulders.py`; the `sample_boulders` test checks the files are what it writes and
  that playing it loads them without an error.
