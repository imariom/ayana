# Milestone 3, the remaining 3D must-haves: plan

> **Status:** started 2026-12-17. The tasks, with what counts as done, are 3.1 to 3.14 in [TODO.md](../../TODO.md).

**Goal:** a 3D game with animated characters that find their way, believable light, and levels too large to draw whole.

## What's already there

Some of TODO.md's notes are older than Milestone 2:

* **3.3 Transparent meshes** are mostly done: Transparent and Additive materials sort from back to front, receive light and fog, and cast no
  shadow (D-238, D-247). What's left is mixing them with sprites and particles, which are drawn before all of them now, and a test.
* **3.1:** the sky, the light from around and the fog are a component (D-255), so an HDR picture becomes one more kind of sky in it.
* **3.4:** bloom and sun shafts exist. Exposure, grading, ambient occlusion and temporal anti-aliasing don't.
* **3.7:** the 2D Animator has the state machine, parameters, events and the panel that 3D is to share.

## Order

| Step | Task | Why here |
|---|---|---|
| 1 | 3.13 Cache world matrices | Skeletons, shadows and large levels all ask for them |
| 2 | 3.3 Transparent meshes with sprites and particles | Small, and the sky's reflections should be right on glass |
| 3 | 3.1 Skyboxes and image-based lighting | Changes how every surface looks, so before the effects on top |
| 4 | 3.2 Shadows for point and spot lights | |
| 5 | 3.6 Skinned animation | The largest gap for games. Its meshes must work with the shadows above |
| 6 | 3.7 Blending, state machines, root motion | |
| 7 | 3.8 Inverse kinematics | |
| 8 | 3.9 Navmesh and pathfinding | Characters that walk by themselves need 3.7 to look right |
| 9 | 3.14 The 3D editor view | Larger levels start here |
| 10 | 3.5 Texture compression | With 3.10, work at import |
| 11 | 3.10 Level of detail | |
| 12 | 3.11 Compute and indirect drawing | |
| 13 | 3.12 Occlusion culling | Needs 3.11 |
| 14 | 3.4 Post-processing | Last: temporal anti-aliasing needs the motion of everything above, skeletons included |

## Rules for the whole milestone

* Milestone 2's rules stay: 2D doesn't change, every rendering step has a pixel test on Metal and Vulkan, and someone looks at a picture.
* **New libraries,** each with the task that needs it, at its latest stable version: one for skeletons (3.6: ozz-animation, MIT, or our own
  sampler), Recast and Detour (3.9, zlib), bc7enc_rdo (3.5, MIT) and meshoptimizer (3.10, MIT).
* **The Lost Gate is the testbed.** It must still win its test after each step, and get no slower without a reason.
