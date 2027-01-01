# Curios: materials made of nodes

Five things on pedestals, each drawn by a material graph (D-374) and no line of code written by hand. Open `samples/Curios` in the Project Hub and press Play,
or `ayana-player --project samples/Curios`. Double-click a `.shader` file in `Materials` to see its graph.

* **Force Field:** a Rim node lights its edge, and a band moves up through it: Position, minus Time, then Fraction. It's see-through where neither is.
* **Lava:** Clouds, cut with a Smooth Step, are the cracks; Pulse makes them breathe.
* **Hologram:** lines across the world's height, brighter towards its edge. The same graph draws sprites too.
* **Jelly:** Move Corners pushes each corner along its Normal, by a Sine Wave of its height.
* **Burning:** Clouds against a number that comes and goes: under it there's a hole (Alpha, with Holes on), and just over it the edge glows. Its shadow stays
  whole, as a shadow keeps the shape its material gives it.
* **Smoke** rises from the crate. A Point Light in the fire lights it from below, and it throws a shadow (Scene Lights, and Shadow, of its Particle Emitter 3D; D-456).
* Each has settings, such as `tint` or `heat`, which its material shows in the Inspector.
* It's written by `tools/samples/gen_curios.py`, which describes the graphs; the editor's own writer adds the code. The `sample_curios` test checks that the files
  are what it writes and that the scene plays without an error; the editor's tests compile the graphs.
