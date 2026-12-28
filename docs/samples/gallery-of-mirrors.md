# Gallery of Mirrors: reflections, traced or not

A hall with mirrors in golden frames, brass columns, a mirrored ball and a floor of polished marble (D-385). The camera is behind the explorer, so the explorer's face is only seen in the
mirrors. Open `samples/GalleryOfMirrors` in the Project Hub and press Play, or `ayana-player --project samples/GalleryOfMirrors`. **WASD** walks, **Shift** runs, and dragging or **Q** and **E** look around.

* **1: traced.** Each mirror shows the hall as it is now, also what's behind the camera: the explorer, the visitor who walks from work to work, the mobile that turns.
* **2: from the screen.** What's in the picture is still there. For the rest the mirrors show the Reflection Probe, which is blurred and from the start of the game.
* **3: only the probe.** The floor loses nearly all of it too.
* **They're one setting each,** Traced Reflections and Screen Reflections in the camera's Post Processing 3D. `Scripts/compare.lua` changes them.
* **1 and 2 look the same** on a computer that can't trace: an older card, Vulkan on a Mac, or Direct3D 12 for now. Screen reflections stand in there.
* **A mirror in a mirror is a plain color.** A ray bounces once, and what the second mirror shows is an average.
* **The Copper and Blue mirrors** only have another color. The Satin one has a roughness of 0.22, which blurs what's far from it.
* **It's drawn at two thirds of its size** (3D Size), as half of the picture mirrors something. **F** draws all of it. On an Apple M5, Release, at 2560 x 1440, a frame takes about 22 ms, and 41 with F; without
  tracing it's within the screen's 16.7. At the smaller size, a shadow that moves fast can be grainy for a moment.
* The works and the furniture are made of the built-in shapes. It's written by `tools/samples/gen_galleryofmirrors.py`; the `sample_galleryofmirrors` test checks the files are what it writes, the keys and the walk.
