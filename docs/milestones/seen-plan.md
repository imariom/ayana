# Milestone 9, what is seen: plan

> **Status:** approved by the owner on 2026-12-31. The tasks, with what counts as done, are 9.1 to 9.16 in [TODO.md](../../TODO.md).

**Goal:** close the gaps that a player sees. Every task here comes from the last column of [FEATURES.md](../../FEATURES.md). What is heard, and how games play, come after it.

## Order

The first five are in the owner's order; the rest is what was recommended and approved.

| Step | Task | Size | Why here |
|---|---|---|---|
| 1 | 9.1 Game UI: turned elements, complex scripts, color emoji | L | The owner's first |
| 2 | 9.2 Water: foam, and fluids that meet colliders | L | |
| 3 | 9.3 Weather: tracks in snow, drops on windows, weather in 2D | M | |
| 4 | 9.4 Fog on particles, hair and unlit sprites | S | |
| 5 | 9.5 Motion blur, `.cube` looks, fading between looks | S | |
| 6 | 9.6 A camera into a texture, split screen, input for each player | M | The most new kinds of games; 9.15 can use it |
| 7 | 9.7 Morph targets | M | Characters with faces |
| 8 | 9.8 Hair and particle shadows, particles lit by lamps | M | Continues 9.4 in the same shaders |
| 9 | 9.9 Shadows of custom shaders, outlines on see-through meshes | S | Takes away visible errors |
| 10 | 9.10 Normal maps on tiles, a fixed resolution with bars | S | 2D |
| 11 | 9.11 A resolution that follows the frame time | S | The upscaling is there (D-363) |
| 12 | 9.12 Decals on animated characters | M | |
| 13 | 9.13 2D shapes: holes, gradients, lines that change width | M | |
| 14 | 9.14 Cloth from a model's own mesh, and tearing | L | |
| 15 | 9.15 Simple far models, crowds and world cells | L | |
| 16 | 9.16 Terrain: more layers, holes and caves | L | Changes saved terrain, so last |

## What the owner decided

* **Two libraries for 9.1:** HarfBuzz (letter shapes) and SheenBidi (direction). Both are in the player.
* **A game brings its own emoji font.** None is bundled: that would add some 10 MB to every game.
* **Input for each player comes with 9.6,** as split screen can't be played without it.
* **Samples:** each feature shows in one that exists. One new sample: a small split-screen game for two, after 9.7.

## Rules for the whole milestone

Those of [Milestone 5](look-plan.md#rules-for-the-whole-milestone), [6](tools-plan.md#rules-for-the-whole-milestone), [7](extend-plan.md#rules-for-the-whole-milestone) and
[8](write-plan.md#rules-for-the-whole-milestone) hold. And:

* **Off by default.** A game made before looks the same after.
* **One small pull request for each part** (a, b, c), merged when its CI passes.
