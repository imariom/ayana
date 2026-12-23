# Contraption: a course made of 3D joints

A ball rolls from left to right through one of each kind of 3D joint (D-364). Open `samples/Contraption` in the Project Hub and press Play, or
`ayana-player --project samples/Contraption`. It finds its way by itself, until you press **A** or **D**, or the left or right arrow: then you roll it.

* **The ball** is locked to its lane: its Rigidbody 3D has Lock Z, Lock Turn X and Lock Turn Y on, so it moves as in a 2D game, in a 3D world.
* **The door** is a Hinge with Spring Back: pushed open, it swings and shuts.
* **The bridge** is nine planks, each on a Hinge to the one before it. The ground on the far side holds the last.
* **The lift** is a Slider with limits and a motor. `lift.lua` turns the motor around when the ball is on it.
* **The lantern** hangs on a chain of Balls.
* **The pad** is on a Spring, and locked so that it only goes up and down.
* **The seesaw** is a Hinge with limits, about its middle.
* **The gate** is Fixed to the ground, with a Break Force: the ball knocks it off.
* It's written by `tools/samples/gen_contraption.py`; the `sample_contraption` test checks the files are what it writes, and that the ball gets to the end.
