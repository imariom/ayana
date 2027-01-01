# Lookout: a day of weather

A cabin in the hills, where a day takes four minutes and the weather changes by itself (D-369). Open `samples/Lookout` in the Project Hub and press Play, or
`ayana-player --project samples/Lookout`. Choose the weather yourself with **1** to **7**; take over the explorer with **WASD** or the arrows.

* **The Weather object** has the component Weather and Time. It turns the Sun, and changes the light, the sky and the fog that the scene set. Its Day Length is 4, its Change Time 6.
* **`Scripts/weather.lua`** only says what's next: `self.Weather.kind = "Rain"`. The change itself, the puddles and their drying are the component's.
* **Under the porch it stays dry.** Whatever casts shadows is a roof: neither rain nor snow falls below it, and the ground there isn't wet or white.
* **The lamps** are lit by `Scripts/lamp.lua`, when `Daylight` is low or it pours.
* **The sound of the rain** is as loud as `Raining` says, and thunder follows when `Flash` jumps up, a little later, as it's further away.
* **Tracks in the snow** (D-445): press **7**, wait until the ground is white, and walk. The Weather object's Track Depth is 0.1. Wait longer, and the snow fills them.
* **Drops on glass** (D-446): the pane before the yard has a material whose Rain Drops is 1. Press **5** and look at the yard through it.
* **The explorer** doesn't get white in the snow: weather stays off animated characters, as decals do.

It's written by `tools/samples/gen_lookout.py`; the `sample_lookout` test checks the files are what it writes, that the explorer walks, and that it rains.
