# Milestone 6, tools and reach: plan

> **Status:** started 2026-12-27, at the owner's request. The tasks, with what counts as done, are 6.1 to 6.11 in
> [TODO.md](../../TODO.md).

**Goal:** more people can make a game with Ayana, from more places, for more players. Milestones 1 to 5 were about what a game can
do and how it looks. This one is about how it's made (materials without code, levels from other editors or from rules), what a 2D
level can be made of, and where and for whom it runs.

## Order

The owner's. Where an item holds several features, each is a task of its own.

| Step | Task | Size | What it needs that isn't here |
|---|---|---|---|
| 1 | 6.1 Node-based material editor | XL | A canvas for nodes, which Flow can use later |
| 2 | 6.2 Files and textures from scripts | S | Nothing |
| 3 | 6.3 LDtk and Tiled import | M | Nothing: both are JSON or XML, documented |
| 4 | 6.4 Isometric and hexagonal grids | L | Cells and the world kept apart everywhere a tilemap is used |
| 5 | 6.5 Inverse kinematics for 2D bones, and Spine import | L | **The owner's word** on the Spine runtime's license, or a reader of our own |
| 6 | 6.6 Spline terrain, vector shapes and SDF shapes | L | A path type |
| 7 | 6.7 Procedural level generation | M | Works on 6.4's grids too |
| 8 | 6.8 D3D12 and console readiness | XL | **A Windows machine with a GPU** for the last word |
| 9 | 6.9 Game accessibility, analytics and build automation | L | Nothing |
| 10 | 6.10 Ray tracing | XL | Acceleration structures in the RHI |
| 11 | 6.11 Crowds | L | Animation on the GPU, by instance |

## Rules for the whole milestone

Those of [Milestone 5](look-plan.md#rules-for-the-whole-milestone) hold: what isn't used costs nothing and changes no pixel; Metal
and Vulkan alike, with a pixel test on both; costs measured in Release; scripts in all three languages; undo for every edit; a
sample, a manual page and a tutorial for each; one branch and pull request per task (`m6/<topic>`), merged when its CI passes. And:

* **What a tool writes can be read.** A graph's shader is a `.shader` file like one written by hand, and an imported map is a scene.
* **What couldn't be tried is said,** in the decision and in FEATURES.md, not left out.

## Risks, and what can't be tested here

* **6.5:** the Spine runtime isn't under a permissive license (D-003). It's asked about before it's used.
* **6.8:** there's no Windows machine here, and CI's has no GPU. WARP, Windows' software adapter, can run the tests in CI if it does
  what the renderer needs. Real GPUs stay untested until someone runs them. Console code never comes into this repository (D-001).
* **6.9:** analytics sends nothing unless the game's maker sets it up and its player agrees.
* **6.10:** only Metal's ray tracing runs on the reference Mac. Vulkan's is written against the specification and tried where a
  driver has it. DLSS has a license of its own, and isn't used without the owner's word.
