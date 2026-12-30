# Fireflies: a game made only with Flow

A garden at night, and eight fireflies in it (D-432). Each one you catch lights a lantern. Once they all glow, the gate opens. Every script is a graph: nobody typed a line of code. Open
`samples/Fireflies` in the Project Hub and press Play, or `ayana-player --project samples/Fireflies`.

**WASD**, the arrows or a gamepad's stick walk. Go near a firefly to catch it, and leave through the gate at the end.

## Its graphs

They're in `Assets/Flow`. Double-click one to see it, with its code beside it.

* **`Walk`** moves the player, turns the model to where it goes, and changes between its Walk and Idle animations. It stops at the stones around the lawn.
* **`Firefly`** flies in a circle, higher and lower. When the player is near, it sends the message `caught` and shrinks away. Each one's **pace** is set in the Inspector.
* **`Garden`** counts. For each `caught` it sends `lit` with the number so far, and at eight, `all_lit`.
* **`Lantern`** waits for its own number in `lit`, then grows and glows.
* **`Leaf`** is half of the gate, and slides aside at `all_lit`. **`Way Out`** says good night to who walks through, and starts over.
* **`Follow`** keeps the camera behind the player.
* **`Near`** and **`Say`** are nodes of the sample's own: `Near` asks whether something is close, and `Say` shows words for a while. The others use them as one node.

## Things to try

* Press the eye in the Flow panel, then Play, to see `Garden` count.
* Choose **C#** or **C++** at the top of the panel. The graph does the same in each, and the objects in the scene go on running it.
* Change `far` on **Near** in `Firefly`, or give the fireflies another pace.

The sample's scripts are in Lua, since that runs in every build of Ayana. It's written by `tools/samples/gen_fireflies.py`, which has the graphs as text; `ayana-flow` writes their scripts. The `sample_fireflies`
test checks that the files are what it writes, and plays a whole round with the graphs in Lua, C# and C++: all three end the same.
