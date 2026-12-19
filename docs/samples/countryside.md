# Countryside: procedural content tools

The Lost Gate's hills with a forest, a meadow and a road on them, all placed by rules (D-296). Open
`samples/Countryside` in the Project Hub: the editor places everything when it opens the scene. Press Play, or
`ayana-player --project samples/Countryside`, and a camera circles it.

* **Forest** is a Scatter painted in four blobs: tall and small pines where the ground is gentle and low, maples where
  it's flatter and lower still, boulders on the steep parts, leaning with them. Select it, press **Paint** in its
  Inspector and drag over the hills to paint more forest (Alt erases); change a rule (a density, a slope) and it's
  placed again; Undo puts it back as it was.
* **Meadow** is a Scatter of grass and daisies over all of it, wherever it's gentle.
* **Road** is a Road through five points with fences along both sides. Move a point in its Inspector and it's laid
  again over the hills.
* It's written by `tools/samples/gen_countryside.py`; the `sample_countryside` test checks the files are what it writes
  and that playing it loads them without an error; the `editor_check_procedural` check makes and undoes changes to it.
