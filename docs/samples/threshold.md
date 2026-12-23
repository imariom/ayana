# Threshold: a cutscene

By night, the explorer walks up to a great door between fires that light as they pass, and it opens (D-365). Open `samples/Threshold` in the Project Hub and press
Play, or `ayana-player --project samples/Threshold`. **Space** skips it. After it you walk, with **WASD** or the arrows.

Everything in it is one timeline, `Timelines/opening.timeline`. Double-click it to open the Timeline panel, and drag along its ruler: the Scene and Game views show that moment.

* **Camera:** four shots, each a camera object that's switched off. The third blends in for a second and a half; the last, without a name, is the game's own camera.
* **Positions:** two of the cameras glide along, and the explorer walks.
* **The doors** each hang on an empty object at the hinge, whose rotation has two keys.
* **The light inside** is the `Light.intensity` of a Point light.
* **The fires** and the title are switched on by Active tracks.
* **Animation:** Walk, a fade to Idle, and then the animator's own again.
* **Events:** `show.lua` hears `doors_move`, and shakes the camera; `walk.lua` hears `timeline_finished`, and lets you walk.

It's written by `tools/samples/gen_threshold.py`; the `sample_threshold` test checks the files are what it writes, and that the cutscene gets to its end.
