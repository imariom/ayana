# Emberwood visuals: plan (stage 1, then stage 2)

> **Status:** done: stage 1 (D-088) and stage 2 (D-089). The owner asked to run through both without stopping at
> the approval gates, so they haven't judged either yet. Screenshots: before, in git history
> (`docs/images/emberwood-village.png` at `98bb492`); after stage 1,
> [../images/emberwood-stage1.png](../images/emberwood-stage1.png); after stage 2,
> [../images/emberwood-village.png](../images/emberwood-village.png).

**Why:** the owner played the basic version (D-087). It plays fine, but the fire effects and the overall look seem
beginner-level. The target mood is [the reference art](../design/reference/emberwood.png).

* **Stage 1** gives the engine 2D lighting, glowing sprites, bloom and particles.
* **Stage 2** redoes Emberwood's art and map to use them. The art is still drawn by code.

**Gameplay doesn't change:** movement, combat, wolf timings and the quest stay as they are.

## Stage 1: engine effects

### Rules

* **Existing projects look exactly the same.** Every new setting defaults to off. A GPU test compares pixels.
* **2D only.** The 3D renderer doesn't change.
* **Metal and Vulkan** both, through the existing RHI. No new dependencies.
* **General engine features.** Nothing is specific to Emberwood.
* **Fully editable.** New settings are reflected components and fields, so the Inspector, undo, scene files,
  prefabs and the C#, Lua and C++ bindings come from the existing manifest.

### How a 2D frame is drawn

1. **Light buffer** (half resolution, HDR): clear it to the camera's ambient color, then add each visible light.
2. **Sprites**, in the same order as today. Each one is multiplied by the light at its pixel, unless it's marked
   as emissive.
3. **Bloom:** blur only what is brighter than white, then add it back.
4. **Output**, as today, with no tone curve.

Lighting happens inside the sprite pass, not as a darkening layer on top. A flame behind a tree is still hidden by
the tree, and the HUD (emissive 1) stays at full brightness.

### What's added

| Where | New setting | Default | Meaning |
|---|---|---|---|
| New **Light 2D** component | color, intensity, radius, falloff | — | A point light |
| Camera (2D) | ambient color | white | White means unlit, as today. Night is a dim blue-violet |
| Camera (2D) | bloom strength, bloom radius | 0 (off) | The soft halo |
| Sprite Renderer | emissive (0–1) | 0 | 0 takes the scene's light; 1 ignores it |
| Sprite Renderer | brightness | 1 | Above 1 is brighter than white, so it blooms |
| Sprite Renderer | blend: Alpha or Additive | Alpha | Additive brightens what's underneath |
| New **Particle Emitter 2D** component | see below | — | CPU particles |

**Particle Emitter 2D** has:
* **Emission:** rate, bursts, maximum count, spawn area and seed.
* **Motion:** lifetime, speed, direction and spread, gravity and drag.
* **Appearance:** texture and frames, start and end color, start and end size, blend, emissive, brightness,
  draw order.
* **Space:** local (moves with the object) or world (stays behind it).

Scripts can call `Emit(count)`, start and stop an emitter, and change its settings.

Particles are **deterministic**: each emitter has its own seeded random generator and advances with the scene's
time step. They are visual only, so they can't affect gameplay or playtest reports. Their live state isn't saved.
They are drawn through the existing sprite batch, within its budget of 32,768 sprites per frame; the engine warns
if that is exceeded.

### Editor

* The Scene view shows the lighting, with a **Lighting** toggle in its toolbar so you can edit at full brightness.
* A selected light shows its radius. Its color comes from a theme token.
* Emitters preview in the editor without entering Play (all of them, like sprite animations, so fires show while
  you edit). A selected emitter shows its spawn area and direction.

### Steps

Each step runs the regression baseline before and after, then is committed.

| Step | Content | Check |
|---|---|---|
| 1.1 | Sprite emissive, brightness and additive blend | GPU test on Metal and Vulkan: defaults give the same pixels; additive adds |
| 1.2 | Light 2D, camera ambient, light buffer | GPU test: pixels inside and outside a light; white ambient changes nothing; resize |
| 1.3 | Bloom | GPU test: nothing at or below white blooms; strength 0 changes nothing |
| 1.4 | Particle simulation, component and script calls | Unit tests: same seed gives the same particles; limits; local and world space; C#, Lua and C++ calls |
| 1.5 | Particle drawing and editor support | Editor check for the toggle, radius, preview and undo; screenshot |
| 1.6 | **Effects preview in Emberwood:** new fire, torches, windows, night light, fireflies, sword sparks, with the current art | Before and after screenshots, plus a run for you to play. **Approval gate** |
| 1.7 | Docs: decision D-088, architecture, scripting API, roadmap, engine gaps | G1 is marked *partly* closed (no shadow casting yet) and G2 closed |

Step 1.6 is where you judge the fire. We adjust it there before starting stage 2.

**Not in stage 1:** shadow casting from lights (the rest of G1), light shapes other than a point, surface-detail
(normal) maps, particle collisions, GPU particles and a visual curve editor for particles.

## Stage 2: art and scene

All art still comes from `tools/emberwood-assets/`, with no new dependencies or licenses. It stays deterministic.

### Direction

* **Tiles stay 16 px**, and the camera view stays the same size. The hero and wolves get more pixels and a larger
  outline on screen, with the same collision boxes and attack reach.
* **Hand-placed pixels** for the hero, wolves and main props, written as readable pixel maps in the generator, in
  place of stacked circles and polygons.
* **Color and shading:** extend the palette into ramps (shadows shift toward blue-violet, highlights toward warm),
  light every object from the same side, and tint outlines instead of using one dark line.
* The reference sets the **mood and composition**. It is not traced or copied from, and detail will be lower.

### Steps

| Step | Content |
|---|---|
| 2.1 | **Look test:** one screen with the new ground, one house, one tree, the campfire, the hero and a wolf, using stage 1 lighting. **Approval gate** |
| 2.2 | **Ground:** blended edges between grass, path, cobble and water; tile variations; tufts, flowers and pebbles; animated water |
| 2.3 | **Village:** timber houses with roof, beam and window detail; well, fences, barrels, crates, bench, cart and lamp posts; soft shadows under objects (drawn sprites, not cast by lights) |
| 2.4 | **Forest:** several tree shapes and sizes, darker rows for depth, undergrowth and an uneven edge |
| 2.5 | **Characters:** smoother walk and attack animation for the hero; wolves with blue spectral flames, a clearer attack warning and a death burst |
| 2.6 | **Combat and HUD:** a bright sword arc, hit sparks, small wolf health bars, framed hearts and ember slots, redrawn banners |
| 2.7 | **Composition and finish:** an irregular plaza and pond, winding paths, final light placement; new docs screenshots and Hub thumbnail |

If the look test at 2.1 isn't good enough, we stop there and choose between a ready-made CC0 pack and your own or
commissioned art. Stage 1 is useful with either.

**Not in stage 2:** text UI, dialogue, minimap, hotbar items, NPCs and the other features that need the remaining
engine gaps.

### Checks for every step

* The regression baseline passes, including the `emberwood` test: the combat run repeats exactly, the quest can be
  finished and the generator gives identical files. The test's positions are updated if the map moves.
* The determinism check needs Pillow. CI doesn't install it, so it runs locally before each commit.
* A screenshot for each visual step.
* The game holds 60 fps on the Apple M1, with bloom, all lights and all emitters on.

## Risks

* **Art quality** is the biggest risk. Code-drawn art may still look simpler than you want, so 2.1 tests this
  before the full redo.
* **Smooth light on pixel art** can look mismatched. At 1.6 we compare it with a stepped version and you choose.
* **Metal and Vulkan differences:** the new passes are tested on both locally and on Linux in CI. Windows CI has no
  GPU, so Windows rendering is only build-checked.
