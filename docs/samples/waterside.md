# Waterside: fluids

A lake and a basin (D-294). Open `samples/Waterside` in the Project Hub and press Play, or
`ayana-player --project samples/Waterside`.

* **The Lake** is a Water 3D: a height field 16 x 16 that rings where the balls drop into it (Scripts/drops.lua drops one
  every two seconds) and follows **the Raft** (a kinematic body, Scripts/raft.lua) in a wake. Its bed and banks are in it
  from the start, so they make no waves. Try its Wave Speed and Damping.
  Its **Foam** (D-443) lies along the banks, behind the raft and where a ball went in; set it to 0 to see the lake without.
* **The Water** is a Fluid: a spout pours 3,000 particles a second into **the Bucket** until there are 50,000, moved on
  the GPU and drawn as one surface. Make Particle Size smaller for a finer surface from the same number, or Pour Rate
  higher for a faster fill.
* **The Bucket** (D-444) is five boxes with a Collider 3D, turned by Scripts/bucket.lua: it fills, spills, tips over into
  the stone basin and comes back. The Water knows it by **Meets Colliders**; turn that off and it falls straight through.
* It's written by `tools/samples/gen_waterside.py`; the `sample_waterside` test checks the files are what it writes and
  that playing it runs without an error.
