# Polish phase 5, effects and particles: findings and design

> **Status:** for the owner's review. Nothing in this phase is built yet. The questions at the end need answers
> before step 5.1 starts.

The plan ([polish-plan.md](polish-plan.md), phase 5) asks for:
- better particle editing;
- the missing particle basics;
- lights and bloom checked at their edges;
- 2D shadows;
- 2D reflections.

Shadows and reflections are shown in Emberwood, and both are off by default, so existing projects don't change.

## What looking closely showed (at `54e47e0`, macOS)

From reading `engine/scene/src/Particles.cpp`, `Scene::buildRenderWorld`, `Renderer::render2D` and its light and
bloom passes, and the editor's handling of emitters, then confirming each case in a scene.

### Wrong results

| # | What a user does | Result |
|---|---|---|
| E1 | Turns or scales an object whose emitter is in **Local** space (a torch on a swinging sign, a jet on a turning ship) | Live particles don't turn or scale with it: they are offset from the object's position only. New ones leave in the turned direction, so the effect bends. The spawn area and particle size ignore the object's scale too. |
| E2 | Scales an object that has a **Light 2D** | The light stays the same size: only `radius` counts. Everything else in 2D scales with its object. |
| E3 | Builds a large tilemap, for example 200 × 100 tiles in three layers | Every tile of every layer is drawn every frame, on screen or not. Past 32,768 sprites in a frame (tiles, sprites and particles together), the rest **silently disappear**. Emberwood draws about 1,000, far from the limit. |
| E4 | Looks at the same lit scene in the editor's small Game view, full screen, and on a Retina or 4K screen | **Bloom's halo changes size.** The blur chain always has five levels from the full resolution, so the halo is a fixed number of pixels: on a 2× screen it covers half as much of the picture. |

### Hard to use

| # | Case | Today |
|---|---|---|
| E5 | An effect made of one **burst** (an explosion, a puff of dust) | It plays once when the scene loads in the editor and never again. The only way to see it again is to toggle the component or reopen the scene. |
| E6 | Tuning any emitter | There is no way to pause or restart the preview, so a slow effect has to be watched from wherever it is. |
| E7 | A rate and lifetime that need more particles than **Max Particles** (64 by default) | The emitter is quietly thinner than asked for. Nothing says so. |
| E8 | Starting a new effect | Every effect starts from the same default white squares. There are no ready-made starting points. |

### Missing

| # | What | Today |
|---|---|---|
| E9 | Fading in, and a middle color and size | Color and size go straight from start to end. A flame that should fade in, glow and fade out can't. |
| E10 | Particle rotation | Particles never turn: no start angle, no spin, no "point along the direction" (rain, sparks). |
| E11 | Spawn shapes | Only a box. No circle or ring (a magic circle, an explosion's shell). |
| E12 | One-shot effects | An emitter emits forever or not at all. Nothing stops it after a time, or removes it when its last particle is gone. Scripts have `emit(n)` and the `emitting` field, but no restart. |
| E13 | **2D shadows** (the rest of gap G1) | Lights shine through everything. |
| E14 | **2D reflections** | None. Water is a flat tile. |

### Fine

- **Determinism.** The same seed gives the same particles on every platform.
- **Lighting:**
  - a row of identical torches doesn't flicker in step;
  - prewarm works;
  - inactive emitters reset;
  - many lights cost one quad each into a half-size buffer;
  - ambient light comes from the game camera in both views.
- **Bloom** skips editor lines and the game UI.

## Design

### 5.1 Particle basics (E1, E9 to E12)
- **Local space follows the object (E1):**
  - live particles turn and scale with it;
  - the spawn area and particle sizes scale with it.
  World space stays as it is.
- **Middle color and size (E9):**
  - Particle Emitter 2D gains a **Middle Color**, a **Middle Size**, and a **Middle At** point (0 to 1 of the life).
  - Color and size go start → middle → end.
  - The middle is off by default, so existing emitters don't change.
  - Fading in is a Start Color with alpha 0.
- **Rotation (E10):**
  - **Start Angle** (a range, degrees) and **Spin** (a range, degrees per second).
  - **Align to Direction**, for rain and sparks.
- **Spawn shape (E11):**
  - **Box** (today's spawn area), **Circle** (inside a radius) and **Ring** (on its edge).
  - Particles can also leave **outward** from the shape instead of along the emitter's direction.
- **One-shot (E12):**
  - **Loop** is on by default.
  - Off, the emitter runs for **Duration** seconds, then stops.
  - **When Done:** Nothing, Disable the object, or Destroy it, once the last particle is gone.
  - Scripts get `restart()`, so a pooled explosion can play again.
- Tests: simulation tests for each of these, as for today's particles.

### 5.2 Particle editing (E5 to E8)
- **Preview controls:**
  - the emitter's Inspector card and a small chip in the Scene view (when an emitter is selected) get **Restart** and
    **Pause / Play**;
  - the chip also shows the live count, for example "37 / 64".
  - Pausing affects the edit-mode preview only. A burst-only effect replays with Restart (E5).
- **Max Particles hint (E7):** when rate × longest lifetime (plus bursts) needs more than Max Particles, the card says
  how many it would need, in the muted help style.
- **Starting points (E8):**
  - **Fire, Smoke, Sparks, Rain, Magic, Dust** and **Explosion** (a one-shot);
  - in Create > Effects (a new object), and in the card's ⋮ menu (Start From…, for an existing emitter);
  - built into the editor, using the plain particle square and additive blending where it suits, so they work in
    any project;
  - applying one is one undo step.
- Scripted editor check and screenshots.

### 5.3 Lights, bloom and large views (E2 to E4)
- **Light 2D scales with its object (E2):**
  - the radius is multiplied by the larger of the object's two scales, as circle colliders are;
  - the Scene view's radius gizmo already follows the object.
- **Bloom the same at every size (E4):**
  - the number of blur levels follows the view's height, so the halo covers the same share of the picture at
    every size;
  - tested at 1×, 2× and a small Game view.
- **Large tilemaps (E3):**
  - tiles are drawn only where they can be seen (the camera's rectangle plus a margin);
  - the sprite buffer grows when a frame needs more, instead of dropping sprites;
  - a test with a 300 × 200 three-layer map checks that nothing is dropped and that culling keeps the count to
    the view.
- **Measured:** frame time with 1, 50 and 300 lights and with bloom on, in Release, recorded like the physics step
  cost.

### 5.4 2D shadows (E13)
- **Shadow Caster 2D**, a component, with:
  - a shape: Box, Circle or Capsule, a size and an offset, like Collider 2D;
  - **Use Collider**, to take the shape from the object's Collider 2D (on by default when there is one).
- **Tiles:** a tile layer gets a **Casts Shadows** switch. The merged rectangles (as physics uses them) become
  casters.
- **Light 2D** gains:
  - **Shadows**: off by default, so existing projects don't change;
  - **Softness**;
  - **Strength**: 1 is black, less lets some light through.
- **How:**
  - each frame, each light with shadows gets a 1D shadow map built on the CPU from the caster edges within its
    radius, at 720 directions around the light;
  - the maps go up as one texture, a row per light;
  - the light shader compares each pixel's distance with its row, with a filter that widens with distance, for soft
    edges that sharpen near the caster.
  - The CPU build keeps it the same on Metal and Vulkan, testable without a GPU, and cheap at Emberwood's size:
    26 lights and a few hundred edges.
- **Casters stay lit on their own faces:**
  - a map stores the far side of each caster, as seen from the light;
  - so the shadow starts behind a house or tree, and the house's front isn't darkened by itself.
- **Moving casters** (characters) are rebuilt every frame like everything else.
- **Tests:**
  - shadow-map tests on the CPU: a box blocks the right directions at the right distance, and a light inside a
    caster still lights the room around it;
  - a GPU test reads back a pixel behind a box (dark) and one beside it (lit).

### 5.5 Editing shadow shapes (E13)
- The Edit Collider tool (D-135) becomes **Edit Shape**. It edits the selected object's Collider 2D or Shadow
  Caster 2D, with a switch in its chip when the object has both.
- Shadow casters' outlines use their own theme token, and show with View > Show > Shadow Casters.
- Each drag is one undo step.

### 5.6 2D reflections (E14)
- **Water 2D**, a component on a sprite or an empty object, with:
  - a rectangle (size, offset);
  - **Tint**, **Strength**;
  - **Ripples**: amplitude, wavelength, speed;
  - **Fade**: how quickly the reflection thins with distance from the edge.
- **How:**
  - when the sprites reach the water's draw order, the scene drawn so far is copied once;
  - the water's rectangle then draws that copy mirrored about its top edge, moved by the ripples, tinted and faded;
  - what stands beside the water and is on screen is reflected, lights and shadows included.
- Off by default by being a new component: nothing changes until one is added.
- **Tests:**
  - a GPU test: a red sprite above the water shows a red pixel mirrored below the edge;
  - ripple offsets checked on the CPU.

### 5.7 Showcase, proof, measurement and docs
- **Emberwood:**
  - shadows from its houses, trees, characters and tile walls under the village lights;
  - its pond reflecting the trees and the player, with ripples.
- **Sandbox:** an `Effects.scene` with each preset, a one-shot explosion on a key, and a light casting shadows from
  a moving box.
- Every finding gets a test that fails without its fix.
- SCRIPTING.md, the C# API page, the tutorials and docs/design/STYLE.md are updated to match.

## Questions for the owner

1. **Shadow shapes:**
   - My recommendation: Box, Circle and Capsule (the collider shapes), plus "Use Collider" and tile layers, now.
   - **Polygon** shapes later, with polygon colliders (D-129), since both need a point-editing tool.
   - Trees would use a circle or capsule on the trunk and canopy. Agree?
2. **Casters lit on their own faces (5.4):**
   - The shadow starts behind an object, and its front stays lit. This is how most 2D games look.
   - The alternative darkens the far half of every caster. Agree?
3. **Reflections are of what's on screen (5.6):**
   - Water mirrors what the camera already sees above it. Something above the top of the screen isn't reflected
     until it comes into view.
   - Rendering the scene a second time from a mirrored camera would fix that, at twice the cost.
   - My recommendation: on-screen reflections, fading out near the top of the screen so nothing pops. Agree?
4. **Emberwood:**
   - Step 5.7 changes `samples/emberwood/Assets/Scenes/Village.scene`, which has your uncommitted changes (the
     rewritten scene, and EmberWood.cs and Text.cs deleted).
   - Should I build the showcase on your version once you commit it, or on the committed one?
