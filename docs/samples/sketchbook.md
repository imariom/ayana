# Sketchbook: a page drawn by a script

Three pages to draw on, pixel by pixel (D-375). Open `samples/Sketchbook` in the Project Hub and press Play, or `ayana-player --project samples/Sketchbook`. Draw with the left mouse
button and erase with the right one. The wheel sets the brush, **1** to **3** turn the page, **Z** undoes and **C** clears.

* **A page is a texture that a script makes:** `texture.create("page 1", 96, 60)`. The small pages at the side show the same textures, so they change along.
* **Only what's different is drawn:** `dot` in `Scripts/book.lua` leaves a pixel alone that has its color already. A stroke draws from the last place to this one, so a quick one has no gaps.
* **The colors are a data file,** `Data/colors.json`, read with `json.decode(assets.read_text(...))`. Change a color there, and the drawings have it.
* **The lighthouse is a data file too:** `Data/lighthouse.txt`, a row of digits for each row of pixels. It draws itself the first time.
* **What you draw is kept** when the brush is lifted, with `save.write`, in the same text as the lighthouse.
* It's written by `tools/samples/gen_sketchbook.py`. The `sample_sketchbook` test checks the files are what it writes, draws a stroke with the mouse, starts again and finds it, and
  erases and undoes one.
