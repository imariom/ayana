# Emberwood: precondition audit and engine gaps

> **Update (2026-12-13, polish milestone):** closed: G1 (2D lights, D-088; shadows, D-141), G2 (CPU particles,
> D-088), G3 (game UI, far beyond this sketch: D-102 to D-128), G5 (overlap checks, D-130), G7 (`OnFixedUpdate`,
> D-094), G11 (garbage-free text, D-098), G8 and G14 (files and textures from scripts, D-375). Still open: G4, G6, G9, G10, G12 (the engine has bloom, not a
> vignette or flash), and G13.
>
> The basic version ([samples/emberwood.md](samples/emberwood.md), D-087) was built without closing any gap. The
> gaps below remain for the full slice.

Audit for "Emberwood: First Night" (plan: [samples/emberwood-plan.md](samples/emberwood-plan.md)), done
2026-11-29 at `93d2fab` by reading the code. Following the brief, nothing missing is worked around in the
game. Each gap has the smallest engine change that would close it, and **waits for the owner's decision**.

## Preconditions

| Precondition | Status | Where | Notes |
|---|---|---|---|
| C# scripting with hot reload | **Present** | `managed/`, `engine/scripting/dotnet/`, D-057–D-059 | Behaviours, Inspector properties, hot reload with state kept, NativeAOT. |
| Tilemap rendering and editor | **Present** | `engine/scene/include/ayana/scene/Tilemap.h`, `editor/panels/TilePalettePanel.cpp` | Layers with order, tilemap colliders, brush / rect / fill. One tileset per tilemap. Several tilemaps cover several tilesets. |
| Sprite flipbook animation | **Partial** | `SpriteRenderer` in `Components.h` | It animates a range of a uniform grid. Missing: a sheet format with frame rects, **pivots**, named animations and **events** (G9). |
| Box2D 2D physics | **Partial** | `engine/physics/World2D.h`, `PhysicsSystem2D` | Bodies, box / circle / capsule colliders, triggers, layers, raycast are present. **Overlap queries** are missing (G5). |
| 2D lights with shadow casters | **Missing** | none | `Light` is the 3D directional light only (G1). |
| CPU particles | **Missing** | none | Roadmap M4 (G2). |
| Game UI (screen-space sprites, text, 9-slice) | **Missing** | none | No text rendering at all. The Sandbox HUD is digit sprites parented to the camera (G3). |
| Input action mapping with gamepad | **Partial** | `api::input_*` in `engine/scripting/include/ayana/scripting/Api.h` | Key names, and `input.axis` includes the left stick. Scripts can't read gamepad buttons (`InputState::gamepadDown` exists but isn't in the API). No action map (G4). |
| Audio playback | **Present** | `engine/audio`, `AudioSource` (loop, volume, pitch), `audio.play` | Enough for SFX and the ambient loop. |
| Pixel-perfect camera | **Partial** | `CameraComponent` (`viewHeight`, `pixelsPerUnit`, `pixelPerfect`) | Integer art-pixel scale is present. No fixed virtual resolution (480×270) with letterboxing (G10). |
| Text-based scene files | **Present** | `engine/scene/SceneFile*` (v2, Guids), D-034 | |
| Headless playtest mode | **Partial** | `runtime/Headless.cpp`, D-055 | Deterministic with JSON reports. Input is only `--hold KEY@T0-T1` on keys: no scripted-input file, gamepad or actions (G13). |

Also needed by the brief, beyond the list:

| Need | Status | Gap |
|---|---|---|
| Fixed timestep for gameplay scripts | **Done** (D-094): `OnFixedUpdate(step)` / `on_fixed_update` | G7 |
| Hit-stop (50 ms) | Missing: no time scale | G6 |
| Tuning in data files read by C# | **Done** (D-375): `Assets.ReadText` | G8 |
| No GC allocations in `Update` | **Done** (D-098): text arguments use a stack or pooled buffer; a test measures zero bytes per frame | G11 |
| Vignette, screen flash | Missing: no 2D post pass | G12 |
| Minimap generated at load from tile data | **Done** (D-375): `Texture.Create` and `SetPixel` | G14 |
| Y-sort by base, canopy fade | Present through C#: `SpriteRenderer.order` (int, set from y by a YSort script; a sorting layer since D-214) and `color.a` | none |
| Spawning wolves, arrows, bombs | Present: `Scene.Spawn` copies inactive template objects (the Sandbox's pattern) | none |
| Profiler numbers | Done: the Profiler panel (D-208) | note only |

## Gaps and the smallest engine change for each

Sizes: **S** is about a day, **M** a few days, **L** a week or more.

| # | Gap | Smallest change | Size |
|---|---|---|---|
| G1 | **2D lights and shadows** | `Light2D` (point: color, intensity, radius, falloff), `ShadowCaster2D` (box or polygon on an object), and an ambient colour on the 2D camera. `render2D` accumulates lights into a half-resolution light buffer (each light additive, shadows from a 1D shadow map per light against the casters' segments), then multiplies it over the scene. Script API for flicker: `Light2D.intensity` and `radius` via the generated component accessors. | L |
| G2 | **CPU particles** | `ParticleEmitter2D` (rate, burst, lifetime, speed / angle ranges, gravity, colour and size over life, texture grid frames, additive or alpha blend, local or world space, seeded). Simulated in `Scene::update` and drawn through the existing sprite batch. Script: `Emit(count)` via a new API function. | M |
| G3 | **Game UI: screen-space images, 9-slice, text** | A `UICanvas` on the camera (virtual size, the scale from G10). `UIImage` (texture or grid frame, 9-slice borders, colour, anchor + offset in virtual pixels) and `UIText` (bitmap font from a `.font.json` glyph sheet, colour, alignment, a typewriter `visibleChars`). Drawn after the world in screen space. API `ui.world_to_screen(pos)` for prompts above objects. No layout engine or widgets (buttons are an image plus input). | L |
| G4 | **Input actions and gamepad** | A project input map, `Data/input.json` or a section of `project.ayana`: action → keys, gamepad buttons and axes, plus a `Move` 2D action (WASD, arrows, left stick, d-pad). API `input.action_down / action_pressed / action_value(name)` and `input.move()`. Gamepad button names in `keyFromName`. | M |
| G5 | **Physics overlap queries** | `World2D::overlapCircle / overlapBox` (Box2D `b2World_OverlapShape`) → bodies, with a layer mask. API `physics.overlap_circle(center, radius, layers)` / `overlap_box` → entities (a list). | S |
| G6 | **Time scale (hit-stop)** | `game.set_time_scale(s)` / `time_scale()`. It scales the `dt` given to scripts, scene animation and physics (0 = paused). Headless reports stay deterministic. | S |
| G7 | **Fixed timestep for gameplay** | `OnFixedUpdate(float step)` (C#, C++) / `on_fixed_update` (Lua), called once per physics step (1/60 s) before the step. The protocol gains `ayana_fixed_update_all`. | S |
| G8 | **Data files from scripts** | API `assets.read_text(path)` → string (a project asset, any extension, e.g. `Data/*.json`). C# parses it with `System.Text.Json` source generation, which is NativeAOT-safe and built into the SDK. | S |
| G9 | **Sprite sheet metadata** | A `.sheet.json` asset (frames: name, rect, pivot; animations: name, frame list, fps, loop, events per frame). `SpriteRenderer` gains `sheet` + `animation` + `pivot`, and grid sheets keep working. Scripts get `Entity.PlayAnimation(name)`, and `OnAnimationEvent(string name)` is delivered like the physics callbacks. Unblocks base pivots (y-sort) and the "Hit" event. | M |
| G10 | **Virtual resolution and letterboxing** | `CameraComponent.virtualSize` (e.g. 480×270). The 2D view then renders at the largest integer scale that fits and letterboxes the rest. The Game view, the player and `game.view_size()` follow. | S–M |
| G11 | **Allocation-free C# string arguments** | The binding generator marshals `string` arguments with `stackalloc` + `Encoding.UTF8.GetBytes(span)` (heap only above about 256 bytes), and `Entity.Name` / `Tag` getters can be cached by scripts. Also: an `Input` overload taking a pre-encoded action id is not needed once G4 exists. | S |
| G12 | **2D post effects** | `CameraComponent` vignette (strength, colour) and flash (colour, alpha settable from scripts), applied in the tonemap / composite pass. | S |
| G13 | **Scripted input for headless runs** | `--input script.json`: a timeline of `{t, action or key or button, down / up / value}`, fed through the same `InputState` (and the action map from G4). It replaces `--hold` for complex runs, and `--hold` stays. | S |
| G14 | **Script-created textures (minimap)** | API `texture.create(width, height)` → handle, `texture.set_pixels(handle, rgba bytes)`, with `UIImage` able to show a runtime texture. An alternative is a second 2D camera rendering the tilemap into a texture, which needs render targets from scripts (bigger). | M |

Rough total: about four to six weeks of engine work. That's most of the "2D" half of the M4 roadmap (particles,
Game UI) plus 2D lighting, which the roadmap doesn't list yet.

## Decisions needed

1. **Which gaps to close, and when.** The recommendation is a short engine milestone (call it **M3-E**) before
   the sample, in this order. The small ones unblock the most:
   1. G5, G6, G7, G8, G11, G13;
   2. G4 and G9;
   3. G10 and G12;
   4. G2;
   5. G3 and G14;
   6. G1 last (the biggest).

   Alternatively, cut the slice: for example, no minimap (G14), and lights without shadows.
2. **New tool dependencies** for the asset generator: **Pillow** (MIT-CMU / HPND) and **numpy** (BSD-3). Both
   are permissive and used at development time only, never shipped. CI would `pip install` pinned versions.
3. **The font:** vendor an OFL pixel font (Silkscreen or Pixelify Sans), or generate a 5×7 bitmap font with
   the asset tool (CC0, no new license). D-003 accepts OFL only for the editor's three fonts, so an OFL game
   font would be a new exception that needs approval. The recommendation is the generated font.
4. **C# unit tests:** xUnit (Apache-2.0, a pinned NuGet package that needs restore in CI), or a tiny runner in
   the repo with no package.
5. **Where Emberwood sits against M3.** Step 15 (Attach Debugger) and step 16 (M3 docs and report) could
   finish first, so M3 closes cleanly before the M3-E work starts.
