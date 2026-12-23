# Hollow: sound with space

A music box plays in a hut, and a spring runs in a cave (D-366). Open `samples/Hollow` in the Project Hub and press Play, or
`ayana-player --project samples/Hollow`. The explorer walks a round by itself; take over with **WASD** or the arrows. It's best with headphones.

* **Outside the hut** the music is dull: a ray from the Music Box to the listener hits a wall, and its Audio Source has **Wall Muffle** 1. The door slides aside as you come
  near, and the music clears.
* **In the hut**, the Hut Zone gives a short, dull echo, as a room with a rug does.
* **In the cave**, the Cave Zone's echo lasts almost four seconds. Listen to the drops, and to the explorer's steps: they're a placed sound too, so they echo as well.
* **The Ears** object has the Audio Listener. It follows the explorer's head but doesn't turn, so that left in the picture is left in the headphones.

It's written by `tools/samples/gen_hollow.py`; the `sample_hollow` test checks the files are what it writes, and that the explorer gets through the door and into the cave.
