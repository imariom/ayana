# Stroll: motion matching

The explorer from The Lost Gate, moved by motion matching (D-291). Open `samples/Stroll` in the Project Hub and press
Play, or `ayana-player --project samples/Stroll`. Push the left stick, or WASD: halfway it walks, all the way it runs,
and it turns, starts and stops as a person does. Until you touch either, it takes a tour by itself.

* **The Explorer object** has an Animator 3D and a Motion Matching component. Motion Matching makes an hour of motion
  from the model's Idle, Walk and Run clips when the game starts (half a second, on a worker thread), and picks from it
  every tenth of a second. Its Walk Speed and Run Speed say how fast those clips go; Responsiveness, how quickly it
  takes up what it's asked.
* **Scripts/steer.lua** sets `self.MotionMatcher.desiredVelocity` from `input.axis`, each frame. That's all a game
  needs to do.
* **Scripts/follow.lua** keeps the camera behind it.
* It's written by `tools/samples/gen_stroll.py`; the `sample_stroll` test checks the files are what it writes and that
  playing it runs without an error.
