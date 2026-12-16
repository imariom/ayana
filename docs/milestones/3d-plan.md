# Milestone 2, minimum viable 3D: plan

> **Status:** started 2026-12-16. The tasks, with what counts as done, are 2.1 to 2.12 in [TODO.md](../../TODO.md).

**Goal:** a small 3D scene you can play, with textured models, shadows, physics and a controllable character.

## What Milestone 0 left ready

Material files with color, metal/rough, normal and emissive maps, cutout and mip levels (D-238); tangents and skin data in meshes
(D-237); texture arrays and shadow-map samplers in the RHI; named render passes with one post chain; a storage buffer of objects
(D-227); full 3D rotation in scripts; and a simulation made of systems (D-240). So 2.2 is mostly a matter of finishing.

## Order

Each step is a pull request or two, built, tested and looked at on Metal and Vulkan before the next.

| Step | Task | Why here |
|---|---|---|
| 1 | 2.1 Models: their textures, then their parts | Everything after it is easier to judge on real models |
| 2 | 2.2 Materials: occlusion, emissive strength, a reference picture | Small, and the reference picture guards the steps after it |
| 3 | 2.7 The camera: roll, orthographic 3D, screen point to ray | Small; shadows and the editor need its frustum and rays |
| 4 | 2.5 Culling and instancing | Shadows draw the scene several times, so this comes first |
| 5 | 2.3 Sun shadows | |
| 6 | 2.4 Point and spot lights | |
| 7 | 2.6 Multisample anti-aliasing | Changes the passes' targets: after the passes have settled |
| 8 | 2.11 Debug drawing in 3D, no grid in games | Needed to see what physics does |
| 9 | 2.8 3D physics (Jolt), an optional module | |
| 10 | 2.9 Character controller | |
| 11 | 2.10 The 3D editor view | Shows colliders, lights and cameras, so it comes after them |
| 12 | 2.12 The playable sample | Uses all of it |

## The sample game (2.12)

The owner's picture: a low-poly autumn forest at golden hour, seen from behind a small explorer with a lantern, on the way to ancient
ruins over a bridge. It's written in C#, with the owner's Polyland models. Besides 2.12's own list it needs three things from the
engine: colors in meshes (D-250), fog with the sun's glow in it, and an explorer whose arms and legs move without a skeleton, as
skinned animation is TODO 3.6.

## Rules for the whole milestone

* **2D stays as it is.** Its pixel tests pass unchanged, and a 2D game doesn't get slower or carry 3D physics.
* **Every rendering step has a pixel test** on both backends, and a picture that was looked at.
* **One new library:** Jolt Physics (MIT), with 2.8.

## Left for later

Shadows of point and spot lights, sky lighting, skinned animation, level of detail and compressed textures are Milestone 3.
