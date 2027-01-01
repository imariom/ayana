# Breeze: hair

The explorer from The Lost Gate with 20,000 strands of long hair, on Stroll's tour (motion matching, D-291) in a breeze
(D-295). Open `samples/Breeze` in the Project Hub and press Play, or `ayana-player --project samples/Breeze`; the left
stick or WASD steers it, as in Stroll.

* **The Hair object** is under the Explorer, with a Joint Follower on its Head joint and a Hair component: 20,000
  strands of 16 points, 0.34 long, from a scalp of 0.14 about the head. Select it to change their length, color, curl
  and stiffness, or the wind.
* **Light and shadow:** Scene Lights and Casts Shadows are on (D-456), so the hat shades the hair, and the hair the shirt.
* **Watch them move:** they swing as the explorer turns and stops, and the wind (1.6 across, 0.6 along, with gusts)
  blows them out behind.
* It's written by `tools/samples/gen_breeze.py`; the `sample_breeze` test checks the files are what it writes and that
  playing it loads them without an error.
