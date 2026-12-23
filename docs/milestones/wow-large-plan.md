# Milestone 4, the larger WOW features: plan

> **Status:** planned 2026-12-18, at the owner's request ("plan the following, starting from 3D"). Nothing here is started.
> The tasks, with what counts as done, are 4.12 to 4.24 in [TODO.md](../../TODO.md). They come from 4.11's list.

**Goal:** the large features players notice: light that bounces, worlds without loading screens, characters that move
like people, and things that break, flow and sway. In 2D, the same ambition: light that bounces between sprites, worlds
made of simulated pixels, and sprites that bend.

Each is weeks to months of work for one person; several are research in the engines that have them. So each is its
own task with a first version that's useful on its own, and later steps written down rather than promised.

## What's already there

* **Compute and indirect drawing** (3.11), **occlusion culling within a frame** (3.12), **levels of detail made at
  import with meshoptimizer** (3.10), **loading in the background** (0.12) and **a cache of imported assets** (0.11):
  most of what streaming and virtualized geometry stand on.
* **Clustered forward lighting**, image-based light, cascaded and local shadows, a depth and motion pass, ambient
  occlusion and temporal smoothing (3.1 to 3.4): what global illumination adds to.
* **Skinned animation, blending, state machines, root motion and inverse kinematics** (3.6 to 3.8): what motion
  matching and hair and cloth attach to.
* **Jolt Physics** (MIT, pinned), which has **soft bodies** since version 4: cloth needs no new library.
* **2D:** a light buffer with soft shadows and normal maps (D-088, D-141, D-278), CPU particles, Box2D, tilemaps.
* Overlaps in the backlog: "Skeletal 2D animation and Spine import" (sprite mesh deformation does the first half; Spine
  stays apart, its license needs approval) and "Procedural level generation" (4.21 is the tools that would serve it).

## Order

3D first, as asked; within it, what others stand on first.

| Step | Task | Size | Why here |
|---|---|---|---|
| 1 | 4.12 GPU particles (3D) | M | Small next to the rest; destruction's debris and fluids' rendering use it |
| 2 | 4.13 World streaming | L | Large worlds before the features that fill them; uses background loading and the asset cache |
| 3 | 4.14 Virtualized geometry | XL | Clusters of triangles culled and chosen on the GPU; streaming feeds it |
| 4 | 4.15 Real-time global illumination | XL | Probes that light everything, traced against a simple copy of the scene; after 4.14, which that copy can come from |
| 5 | 4.16 Motion matching | L | The animation system is ready; it needs a database of motion, which tooling makes |
| 6 | 4.17 Cloth | M | Jolt's soft bodies, attached to skinned meshes |
| 7 | 4.18 Destruction | L | Fractured at import, broken by Jolt, its dust by 4.12 |
| 8 | 4.19 Fluids | XL | Particles simulated on the GPU (4.12), drawn as a surface; a cheaper height-field water first |
| 9 | 4.20 Hair | L | Strands on the GPU, after cloth's attachment to skinned meshes |
| 10 | 4.21 Procedural content tools | L | 3D's counterpart of 4.6's areas: scatter, splines, stamps |
| 11 | 4.22 2D global illumination | L | Radiance cascades over the 2D light buffer |
| 12 | 4.23 Simulated pixel worlds | XL | Cells that fall, flow and burn, in chunks, with Box2D shapes made from them |
| 13 | 4.24 Sprite mesh deformation | L | Meshes over sprites and bones, reusing 3D skinning |

## Rules for these

* **Metal and Vulkan, as they are.** No hardware ray tracing and no mesh shaders: neither is in the RHI, and software
  Vulkan in CI can't run them. What would use them is done with compute. A D3D12 backend later may add them as a faster
  path, never the only one.
* **Each has a first version that stands alone,** a sample or a scene in an existing sample, a pixel or behavior test on
  both backends, and a cost measured on the reference Mac. What it costs on software Vulkan decides whether CI runs it
  whole or small.
* **Libraries:** meshoptimizer (MIT, pinned) makes clusters too; Jolt's soft bodies are already in. Anything else is
  asked for first, as CLAUDE.md says.
* **Scripts reach each one** in Lua, C# and C++ where a game would steer it (streaming in, breaking, pouring, painting
  pixels); the editor shows each in the Inspector and its views, with undo, as every feature so far.
* **One branch and pull request per step,** each with its CI checked, merged as it passes (Milestone 4's rule).
