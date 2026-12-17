# The Lost Gate

![The Lost Gate](../images/lost-gate.png)

Ayana's 3D sample: a low-poly autumn forest to explore, all gameplay in C#. The Project Hub has it as the **3D Adventure** template. It
needs an editor built with the .NET SDK and 3D physics.

## Play

| Key | Action |
|---|---|
| WASD / arrows / left stick | walk (forward is where the camera looks) |
| Mouse / right stick | look around |
| Space / A | jump |
| Shift / right trigger | run |
| Escape / Start | pause |

Find the five star shards, then walk through the gate in the ruins. Two shards can only be reached on the floating stones. The lantern burns
down; the lantern posts fill it again, and you wake up at the last one if it goes out. The stream is too cold to stand in. The compass's
blue mark shows where the gate is.

## How it's built

| Piece | Where |
|---|---|
| The explorer | `Explorer.cs`: a [Character Controller 3D](../SCRIPTING.md#3d-physics-d-252). The figure under it is an [animated model](../SCRIPTING.md#animated-3d-models-d-261): `explorer.animator` blends standing, walking and running by the speed, **Foot Placement** puts the boots on slopes and steps, and the head looks at a shard close by. `Footsteps.cs` plays a sound at the clips' step events |
| The lantern | A **Joint Follower** keeps it at the right hand; the script swings it |
| The camera | `FollowCamera.cs`: behind the explorer, turned by the mouse or the stick, swinging round by itself after a while. It casts a sphere, so it comes closer instead of going through rocks; trees are on the collision layer **Scenery**, which it looks past |
| Floating stones | `MovingStone.cs`: Kinematic bodies moved in `OnFixedUpdate`; the controller rides them |
| Shards, lantern posts, the gate | `StarShard.cs`, `LanternPost.cs`, `Gate.cs`: trigger colliders |
| The game | `LostGate.cs`: the shards, the oil, coming back from the water, the HUD and the menus. The others find it with `LostGate.Find()` |
| Falling leaves | `FallingLeaves.cs`: 54 small meshes that follow the camera round, as particles are 2D only |
| Light | A low sun with shadows, a point light in each lantern, and a **Sky and Fog** with sun shafts (D-255). Bloom on the camera |
| Ground | One mesh, also the collider. Edges of the world are four walls that aren't seen |
| Models, sounds, pictures, scene | `tools/lostgate-assets/`. `explorer.py` gives the pack's still figure its skeleton and clips. Generated files are committed |
| Test | `tests/playtest/test_lostgate.py` (ctest `lost_gate`): the keys, the stream, and the whole game, which a pilot script plays twice with the same result |

Turn off LostGate's **Show Title** (on the object "Game") to play at once.

## Regenerate the assets

Only needed when changing the generator. It needs the Polyland pack's folder:

```sh
python3 -m venv .venv && .venv/bin/pip install -r tools/lostgate-assets/requirements.txt
.venv/bin/python tools/lostgate-assets/build.py --pack ~/Downloads/Polyland_Assets
```

This writes the scene again, so changes made to it in the editor are lost.

## Speed

Release, 2560 × 1440 with anti-aliasing on an Apple M5: half the frames take under 6.6 ms on Metal and 7.1 ms on Vulkan, 118 and 129 frames a
second on average (without vsync). 1 in 100 took over 20 ms, but so did those of an almost empty scene in the same window.
