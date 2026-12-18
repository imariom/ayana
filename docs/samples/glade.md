# Glade: HD-2D

![Glade](../images/glade.png)

Pixel-art sprites standing lit in a small 3D meadow at dusk, as in HD-2D games: they face the camera, take the light
of a low sun and two lanterns, cast shadows, and are shaded by their normal maps; depth of field keeps the player
sharp and blurs what's nearer and further. Open `samples/Glade` in the Project Hub, or `ayana-player --project
samples/Glade`.

It's written by `tools/samples/gen_glade.py`, which also makes the normal maps from Meadow Dash's sprites (the
`sample_glade` test checks the files are what it writes). What it shows:

* **Lit sprites** (D-280): a Sprite Renderer's **In 3D** is **Facing Camera**: a quad in the 3D light, turned upright
  toward whichever camera draws it, cut out where the picture is see-through, casting a shadow of its shape. **Lit**
  stands it as the object is turned instead.
* **Normal maps** (D-278): each sprite's **Normal Map**, laid out as its sheet, with the picture's import settings
  saying **Holds: Normal map**. They're made from the sprites' shapes: rounded toward the edges, with a little of
  each pixel's brightness.
* **Depth of field** (D-281): the Post Processing object's **Depth of Field**, **Focus Distance** (the player is 18.4
  units from the camera) and **Focus Range**.
* A narrow lens (24 degrees) from above, the warm low sun and fog, ambient occlusion and bloom.
