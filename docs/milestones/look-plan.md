# Milestone 5, the look: plan

> **Status:** started 2026-12-23, at the owner's request ("Go from stage 1 to last stage"). The tasks, with what counts as
> done, are 5.1 to 5.18 in [TODO.md](../../TODO.md).

**Goal:** games that look like themselves, and finished. Milestones 1 to 4 gave the engine simulation, light and detail. What
a game can't do yet is have a style of its own, and the last layer that makes a picture look made rather than assembled.

It started from a picture of the owner's: a boy with a lantern on a roof at night, and his shadow walking across the gap on
the shadow of a crate. Everything it needs is here, and nothing is here for it alone.

## What's already there

* **2D light:** a light buffer with soft shadows (outlines and distances worked out on the CPU, D-141), normal maps (D-278),
  global illumination (D-297) and bloom.
* **3D light:** clustered lights with shadows, light from the sky, probes for bounced light (D-290), and a depth and motion
  pass that effects can read.
* **Materials** as text files, and shaders that reload while the editor runs (D-238, D-277). Both stop short of a game's own
  shaders.
* **Jolt** has joints, axis locks and height fields that aren't used yet. **miniaudio** has filters and a node graph.

## Order

| Step | Task | Size | Why here |
|---|---|---|---|
| 1 | 5.1 Light and shadow as gameplay | M | The riskiest idea, and the game's core: known first |
| 2 | 5.2 A finished picture | M | Shows in every scene and picture after it |
| 3 | 5.3 Custom materials | L | What 5.4, and much of stage 2, is made of |
| 4 | 5.4 Ready-made styles | M | 5.3's first users |
| 5 | 5.5 2D atmosphere | M | The last piece of the picture |
| 6 | 5.6 A playable slice | M | Proves stage 1 |
| 7 | 5.7 Reflections | L | The largest gap in 3D |
| 8 | 5.8 Volumetric fog and light | L | Uses the lights' lists; mist hides what reflections can't |
| 9 | 5.9 Decals | M | Same lists |
| 10 | 5.10 Richer surfaces | M | After reflections, which clear coat shows off |
| 11 | 5.11 Models as virtualized geometry | L | Uses the material work before it |
| 12 | 5.12 Upscaling | L | Pays for 7 to 11, so once their cost is known |
| 13 | 5.13 3D joints and locked axes | M | Independent; small for what it gives |
| 14 | 5.14 Cinematic timeline | L | Stages all of the above |
| 15 | 5.15 Sound with space | M | Independent |
| 16 | 5.16 Terrain | XL | Then what grows and falls on it |
| 17 | 5.17 Foliage | L | On the terrain |
| 18 | 5.18 Weather and time of day | M | Drives nearly everything before it, so last |

## Rules for the whole milestone

* **What isn't used costs nothing and changes nothing.** A scene that doesn't ask for a feature draws the same pixels as before,
  and a test says so.
* **Metal and Vulkan alike,** without hardware ray tracing or mesh shaders, as in Milestone 4. Each rendering step has a pixel
  test on both, and someone looks at a picture.
* **A cost is measured** on the reference Mac, in Release, and written into the decision.
* **Scripts reach each one** in Lua, C# and C++ where a game would steer it. The Inspector shows it, with undo.
* **A sample** shows each, or an existing one does, written by a generator. Each gets a manual page and a tutorial in the
  documentation, linked from its task.
* **Libraries:** none is assumed beyond the pinned ones. FSR (MIT) is followed for 5.12 rather than linked, unless that turns
  out worse.
* **One branch and pull request per task** (`m5/<topic>`), merged when its CI passes.

## Risks

* **5.1:** a solid that changes shape under someone's feet. The prototype comes first, with tests that move the light under a
  standing character.
* **5.3:** the shader compiler has to come with the editor, and games must run without it.
* **The painted look** is the artist's, not the engine's. 5.6 uses drawn placeholders.
