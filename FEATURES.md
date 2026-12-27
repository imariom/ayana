# Features

Every feature of Ayana in one place: what works today, and what is still to be built. **This file is the one to keep up to date**
when a feature is added, finished or planned.

Last checked against the code on 2026-12-27.

| Looking for | Go to |
|---|---|
| What the engine can do | [Part 1: what works](#part-1-what-works) |
| What it can't do yet | [Part 2: still to build](#part-2-still-to-build) |
| Why something works as it does | [docs/DECISIONS.md](docs/DECISIONS.md), by the `D-nnn` numbers here |
| How finished tasks were planned and checked | [TODO.md](TODO.md), milestones 0 to 6 |

**How to read it**

* Everything in Part 1 works. Its last column says what that feature still lacks; empty means that no gap is known.
* Everything in Part 2 is not built. Sizes: `S` up to 2 days, `M` up to a week, `L` 2 to 3 weeks, `XL` longer, for one experienced developer.
  They're rough guesses. Numbers such as 3.8 are tasks in [TODO.md](TODO.md).

**How to keep it**

* **One feature, one place.** A new idea goes in Part 2. Once it's built, its row moves to Part 1 with its decision and sample.
* A feature that's started gets its tasks in a milestone of [TODO.md](TODO.md), and its entry in Part 2 links to them until it's done.
* A gap that's closed is removed from the last column.

## At a glance

| Area | Works | Of these, with a known gap |
|---|---:|---:|
| [Platforms and rendering base](#platforms-and-rendering-base) | 6 | 5 |
| [Editor](#editor) | 22 | 6 |
| [Assets](#assets) | 8 | 3 |
| [2D](#2d) | 20 | 5 |
| [3D: picture](#3d-picture) | 14 | 7 |
| [3D: large scenes](#3d-large-scenes) | 7 | 7 |
| [3D: movement and effects](#3d-movement-and-effects) | 13 | 10 |
| [Scripting](#scripting) | 8 | 3 |
| [Game UI, sound and languages](#game-ui-sound-and-languages) | 7 | 3 |
| [Testing and shipping](#testing-and-shipping) | 5 | 4 |
| [AI in the editor](#ai-in-the-editor) | 2 | 1 |
| **All** | **112** | **54** |

**Still to build:** 23 features, in [Part 2](#part-2-still-to-build).

# Part 1: what works

## Platforms and rendering base

| Feature | What it does | More | Still missing |
|---|---|---|---|
| macOS | Editor, player and packaged games, on Metal. The main development platform | | Signing for other people's Macs ([Part 2](#signing-and-notarization-on-macos)) |
| Windows | Editor, player and packaged games, on Vulkan | | CI has no GPU there; tried on one real machine with Intel graphics |
| Linux | Editor, player and packaged games, on Vulkan | | Tested with software rendering; Wayland, the Steam Deck and real graphics cards untested |
| Metal and Vulkan backends | One rendering interface with compute, indirect draws, GPU timings and compressed textures | D-029, D-268 | D3D12 and WebGPU |
| Background loading | Textures, models and scenes load on worker threads; scripts can load ahead and follow the progress | D-206 | |
| Fast first launch | Metal shaders are compiled when the engine is built | D-371 | All pipelines are made at startup, also unused ones |

## Editor

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Project Hub and templates | Recent projects, and new ones from Top-Down RPG, 3D Adventure, 2D Platformer (Lua or C#), 3D Showcase or Empty | D-038 | |
| Panels and layouts | Hierarchy, Inspector, Scene, Game, Assets, FileSystem, Console, History and more; docked, in windows of their own, or in saved layouts | D-241, D-345 | |
| Undo for everything | Named steps, a history to jump around in, and undo for file changes too | D-036 | Each step compares the whole scene, which may be slow in very large ones |
| Prefabs | Reusable objects whose copies keep their own changes, with Apply and Revert | D-037 | Prefabs inside prefabs, variants; moving a part to another parent isn't kept as a change |
| Scene view | Move, turn, scale and rect tools, snapping, orbit and fly, local and world axes, surface placing, lit, unlit and wireframe | D-254, D-265, D-336 | |
| 2D view helpers | Pixel grid, rulers and cell coordinates | D-220 | |
| Play in the editor | Play, pause, step a frame, Play From Camera, and keep values changed while playing | D-036 | |
| Time travel | Go back through the last 30 seconds of a paused game | D-284 | |
| Command palette | Search commands, objects, assets and docs | D-039 | |
| Animator | State machines as a graph, for 2D and 3D | D-338 | |
| Animation timeline | Clips as blocks, events and onion skinning | D-224, D-225 | |
| Sprite Slicer | Cuts sheets by grid or by gaps, with pivots and collision shapes | D-213, D-340 | |
| Tile Palette | Brushes, blocks of tiles, terrains and areas | D-341 | |
| UI Designer | Build game screens by eye, with aligning and previews of screen sizes | D-342 | |
| Timeline panel | Cutscenes on tracks, previewed as you drag | D-365 | Recording by moving objects, selecting several keys, curves drawn by hand |
| Terrain and plant brushes | Raise, dig, smooth and paint the ground, and sow plants | D-367, D-368 | |
| Profiler | CPU and GPU time by frame, with a tree to read | D-208, D-339 | |
| Console | Search, filters, clickable errors, and running Lua | D-335 | |
| Git panel | Changed files, commits, branches, pull and push | D-337 | Merging, which it leaves to Git itself |
| Live shader reload | A saved shader shows in about a second, and a mistake keeps the old one | D-277 | Reloading inside a packaged game |
| Preferences and shortcuts | Themes, accent colors, scale, density, and shortcuts you can change | D-040, D-334 | |
| Crash recovery and reports | Unsaved work comes back; reports stay on your computer | D-093, D-204 | A crash in a C++ gameplay module takes the editor down |

## Assets

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Import with settings and a cache | Settings for each file, stable IDs, and import again when a file changes | D-205 | |
| Images | PNG, JPEG, TGA, BMP, and `.hdr` skies | D-259 | |
| Aseprite | Files used directly, with their tags as clips, updating as you save | D-282 | |
| 3D models | glTF and GLB with textures, parts, skeletons and animations | D-242, D-243 | FBX and OBJ; morph targets (faces that change shape) |
| Texture compression | BC7 and BC5 for 3D materials | D-266 | ASTC, for mobile |
| Sound files | WAV, OGG, MP3 and FLAC | | |
| Fonts | TTF and OTF, with a picker | [docs/UI.md](docs/UI.md) | Variable font styles |
| Text formats | Scenes, prefabs, materials and animators are readable text, good for version control | D-034 | |

## 2D

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Sprites | Sheets or free-form frames, pivots, and small images packed together by themselves | D-210, D-211 | |
| Sorting | Named layers, and sorting by Y for top-down games | D-214 | |
| Pixel-perfect camera | Whole-pixel scaling and snapping | D-218 | A fixed virtual resolution with bars around it |
| Follow camera and parallax | Dead zone, bounds, zoom, shake and layers that move slower | D-218, D-219 | |
| Tilemaps | Large maps with layers and merged collision | D-217 | Normal maps on tiles; isometric and hexagonal grids |
| Terrains and area painting | Tiles pick their own edges; a painted forest makes its own tiles by rules | D-222, D-283 | |
| Animation | Clips with events, and state machines | D-190 | |
| Sprites that bend | Meshes, bones and clips | D-299, [Reef](docs/samples/reef.md) | Inverse kinematics; Spine files; keying a pose in the view |
| Physics | Bodies, polygon colliders, triggers, joints, forces, one-way platforms, rays and shape casts | D-187, D-212 | |
| Character controller | Slopes, steps and moving platforms | D-215 | |
| Lights and shadows | Round lights and cones with soft shadows, patterns, beams, normal maps and glow | D-141, D-278, D-356 | |
| Light and shadow as gameplay | Ask how lit a place is, and walk on shadows | D-351, [Lamplight](docs/samples/lamplight.md) | |
| Haze | Mist between layers | D-356 | |
| Global illumination | Glowing sprites light what's around them, and light bounces | D-297, [Cave](docs/samples/cave.md) | |
| Particles | Fire, smoke, sparks, rain and magic, ready-made | D-139 | |
| Water | Reflections and ripples | | |
| Pixel worlds | Every pixel is sand, water, fire, wood, smoke or stone | D-298, [Sandfall](docs/samples/sandfall.md) | Bodies that push the pixels; a brush in the editor |
| Pathfinding | The way across a tilemap | D-189 | Characters avoiding each other |
| Game feel | Hit-stop, shake, squash and stretch, tweens and fades | D-184, D-279 | |
| Rewind and ghosts | Chosen objects go back in time, with trails | D-285 | |

## 3D: picture

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Materials | Textured, realistic surfaces, with see-through and cutout | D-238, D-258 | |
| Rich surfaces | Clear coat, velvet, and light passing through wax and leaves | D-361, [Surfaces](docs/samples/surfaces.md) | |
| Your own shaders | A few lines of Slang, with settings in the Inspector; for sprites too | D-354 | Shadows follow the mesh without its shader; a graph editor |
| Ready-made styles | Outline, Dissolve, Flash, Glow, Palette Swap, Toon and Rim Light | D-355 | Outlines on see-through meshes |
| Lights and shadows | Sun, point and spot lights, all with shadows | D-247, D-248, D-260 | |
| Sky and image lighting | A sky of colors and clouds, or a picture that lights the scene | D-255, D-259 | |
| Global illumination | Light that bounces, and follows as things move | D-290, [Atrium](docs/samples/atrium.md) | |
| Reflections | From probes and from the screen | D-358 | |
| Fog and beams | Mist with light falling through it | D-359 | Fog on particles, hair and unlit sprites |
| Decals | Dirt, cracks and posters on any surface | D-360 | Decals on animated characters |
| Finish | Exposure, tone curve, color looks, vignette, grain, bloom, ambient occlusion and depth of field; most of it for 2D too | D-353, D-281 | `.cube` looks; fading between looks; motion blur |
| Anti-aliasing and upscaling | Four samples a pixel, or smoothing over time from a smaller picture | D-249, D-363 | A scale that follows the frame time |
| HD-2D | Lit pixel-art sprites in 3D scenes | D-280, [Glade](docs/samples/glade.md) | |
| Cameras | Perspective and orthographic | D-245 | Split screen; a camera drawing into a texture |

## 3D: large scenes

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Culling, instancing and levels of detail | Only what's seen is drawn, and far things are simpler | D-246, D-267, D-269 | Pictures in place of very far models |
| Virtualized geometry | Your own models of millions of triangles | D-289, D-362, [Boulders](docs/samples/boulders.md) | Animated models; shadows from its fine parts |
| World streaming | Worlds of cells that load around the player | D-288, [Expanse](docs/samples/expanse.md) | Simpler cells far away |
| Terrain | Sculpted ground with four painted layers, collision and step sounds | D-367, [Highland](docs/samples/highland.md) | Caves and holes, more than four layers, changing it while playing |
| Foliage | A hundred thousand plants that sway and bend away | D-368 | Plants on other things than a Terrain |
| Weather and time of day | Rain, storms, snow, fog, wet ground, sunrise to night | D-369, [Lookout](docs/samples/lookout.md) | Weather in 2D; tracks in the snow; drops on windows |
| Procedural content | Forests, meadows, roads and fences placed by rules | D-296, [Countryside](docs/samples/countryside.md) | Keeping plants off roads |

## 3D: movement and effects

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Physics | Bodies, six collider shapes, triggers, rays and shape checks | D-252 | Several colliders on one body |
| Joints | Doors, chains, lifts, springs and motors; axes locked one by one | D-364, [Contraption](docs/samples/contraption.md) | Ragdolls; two joints on one object |
| Character controller | Walks, climbs steps and jumps | D-253, [The Lost Gate](docs/samples/lost-gate.md) | |
| Animated characters | Blends, layers, events, state machines and root motion | D-261, D-262 | Morph targets |
| Feet, hands and heads | Feet on uneven ground, hands that reach, heads that look | D-263 | |
| Motion matching | Natural starts, turns and stops | D-291, [Stroll](docs/samples/stroll.md) | A library from motion capture files |
| Navigation | A map of where characters can walk, finding the way, and keeping out of each other's | D-264 | Links to jump across, areas that cost more, moving obstacles |
| GPU particles | Hundreds of thousands, bouncing off the scene | D-287 | Light from lamps; shadows |
| Cloth | Capes, flags and curtains | D-292, [Windswept](docs/samples/windswept.md) | Cloth from a model's own mesh; tearing |
| Destruction | Things break where they're hit | D-293, [Rubble](docs/samples/rubble.md) | Joints between the pieces |
| Water and fluids | Lakes that ripple and liquid that pours | D-294, [Waterside](docs/samples/waterside.md) | Floating bodies; foam; fluids meeting colliders |
| Hair | Tens of thousands of strands | D-295, [Breeze](docs/samples/breeze.md) | Shadows on and from hair; meeting the body |
| Cutscenes | Cameras, movement, animation, sound and events on a timeline | D-365, [Threshold](docs/samples/threshold.md) | |

## Scripting

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Lua, C# and C++ | One set of functions in all three, any number of scripts on an object | [docs/SCRIPTING.md](docs/SCRIPTING.md) | |
| Hot reload while playing | All three languages keep their values | D-058, D-060 | C# static fields start over |
| Input | Keyboard, mouse and gamepads, named actions, rebinding and rumble | D-181, D-182 | More than one finger on a touch screen; actions for each player |
| Timers, events and waiting | `wait` in Lua, `await` in C# | D-176 | |
| Scenes and objects | Load, add and unload scenes, prefabs by path, objects that survive | D-178, D-179 | |
| Save data | By key or by file, never half written | D-180 | |
| Pause and slow motion | Time scale, pause and unscaled time | | |
| Debugging | Attach a debugger to C# and C++, and draw debug shapes | D-064, D-186 | Tried on macOS only |

## Game UI, sound and languages

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Game UI | Text, images, buttons, toggles, sliders, bars, text inputs, scroll views, rows, columns and grids | [docs/UI.md](docs/UI.md) | Turning elements |
| UI input | Mouse, one touch, keyboard and gamepad, with an on-screen keyboard | [docs/UI.md](docs/UI.md) | |
| UI animation | Tweens that play on events | [docs/UI.md](docs/UI.md) | |
| Several languages | Texts in a table, changed while playing | D-191 | Right-to-left and complex scripts, color emoji |
| Sounds and music | Volume groups, crossfades and streaming | D-185 | |
| Placed sound | In 2D and 3D, with distance and pan | D-209 | |
| Sound with space | Walls that muffle, and rooms that echo | D-366, [Hollow](docs/samples/hollow.md) | Sound around corners; different wall materials |

## Testing and shipping

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Build Game | A finished game for the system you're on, with name, icon and version | D-207, D-333 | Building for another system than your own |
| Compiled C# | Games ship with native code, without .NET | D-059 | Tests on Windows |
| Automatic playtests | Games play without a window and give a report | D-055 | Input written down in a file, for long runs |
| Size and startup limits | CI measures two packaged games | D-276, D-370 | |
| Stability checks | Editor checks, sanitizers and speed budgets | [docs/STABILITY.md](docs/STABILITY.md) | GPU checks on macOS and Windows in CI |

## AI in the editor

None of this is in the games you build (D-043).

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Assist | Answers questions and suggests changes you accept or reject, with your own OpenAI or Anthropic key | [docs/AI-ASSIST.md](docs/AI-ASSIST.md) | A model on your own computer |
| AI agents | Claude Code, Codex and others work in the open editor, with the same accept or reject | [docs/AI-AGENTS.md](docs/AI-AGENTS.md) | |

# Part 2: still to build

The order within a group isn't a promise. Entries that link to Milestone 6 are in progress or next, in the order of
[its plan](docs/milestones/tools-plan.md); nothing else here is started.

| Feature | Group | Size | Why |
|---|---|---|---|
| [Signing and notarization on macOS](#signing-and-notarization-on-macos) | Reaching players | `S` | A Mac app or game that others download is blocked by Gatekeeper unless it's signed with a developer's certificate and notarized by Apple |
| [Web export with a shareable link](#web-export-with-a-shareable-link) | Reaching players | `XL` | The easiest way to share a game |
| [iOS and Android](#ios-and-android) | Reaching players | `XL` | The largest group of players |
| [Live preview on a device](#live-preview-on-a-device) | Reaching players | `L` | See a change on a phone or handheld while editing |
| [D3D12 and console readiness](#d3d12-and-console-readiness) | Reaching players | `XL` | Best Windows support, and a step toward consoles |
| [Game accessibility, analytics and build automation](#game-accessibility-analytics-and-build-automation) | Reaching players | `L` | Helps finished games reach and keep more players |
| [Visual scripting (Flow)](#visual-scripting-flow) | Making games with less code | `XL` | Opens the engine to people who don't write code |
| [A code editor inside Ayana](#a-code-editor-inside-ayana) | Making games with less code | `L` | Small script changes without leaving the editor |
| [Node-based material editor](#node-based-material-editor) | Making games with less code | `XL` | Lets artists make materials without code |
| [Live collaborative editing](#live-collaborative-editing) | Making games with less code | `XL` | Two people build one scene together |
| [LDtk and Tiled import](#ldtk-and-tiled-import) | 2D | `M` | Many 2D teams already use these editors |
| [Isometric and hexagonal grids](#isometric-and-hexagonal-grids) | 2D | `L` | Supports more kinds of strategy and role-playing games |
| [Inverse kinematics for 2D bones, and Spine import](#inverse-kinematics-for-2d-bones-and-spine-import) | 2D | `L` | Smooth character animation with few images |
| [Spline terrain, vector shapes and SDF shapes](#spline-terrain-vector-shapes-and-sdf-shapes) | 2D | `L` | Organic 2D levels and sharp graphics at any size |
| [Procedural level generation](#procedural-level-generation) | 2D | `M` | Useful for roguelikes |
| [Ray tracing](#ray-tracing) | 3D | `XL` | Higher image quality on strong hardware |
| [Crowds](#crowds) | 3D | `L` | Cities and large battles |
| [VR and AR](#vr-and-ar) | 3D | `XL` | A separate audience |
| [Files and textures from scripts](#files-and-textures-from-scripts) | Gameplay | `S` | Game balance kept in a data file, and minimaps drawn from the level |
| [Behavior trees and AI perception](#behavior-trees-and-ai-perception) | Gameplay | `L` | Reusable enemy logic |
| [Gameplay frameworks](#gameplay-frameworks) | Gameplay | `XL` | Abilities, inventory, quests and dialogue recur in many games |
| [Plugin API, packages and mods](#plugin-api-packages-and-mods) | Gameplay | `XL` | Lets others extend the editor and games |
| [Multiplayer](#multiplayer) | Gameplay | `XL` | A common request that is hard to add late |

## Reaching players

### Signing and notarization on macOS

Size `S`.

* **Why:** a Mac app or game that others download is blocked by Gatekeeper unless it's signed with a developer's
  certificate and notarized by Apple
* **Current state:** `Ayana.app` and packaged games are signed ad hoc, enough for the Mac they're made on (D-207,
  D-234; `packaging/src/Package.cpp`)
* **Waits on:** the owner's Apple Developer certificate (the owner will get it later, 2026-12-18)
* **Done when:** a downloaded `Ayana.app` and a game made with Build Game open on another Mac without a warning
* **Approach:** sign with the Developer ID certificate and the hardened runtime, notarize with `notarytool` and staple
  the ticket, in `packaging/` and the Ayana.app build; the certificate is the user's setting, never in the repo

### Web export with a shareable link

Size `XL`, task 4.8.

* **Why:** the easiest way to share a game
* **Current state:** `engine/rhi/webgpu/README.md` only
* **Done when:** MeadowDash runs in a browser from one build command
* **Depends on:** 0.14
* **Approach:** a WebGPU backend and Emscripten; Lua games first

### iOS and Android

Size `XL`.

* **Why:** the largest group of players
* **Current state:** none; Metal and Vulkan are a good start. Touch acts as a mouse, one finger at a time
* **Done when:** a sample builds, installs and plays on one phone of each kind
* **Depends on:** signing, ASTC texture compression, more than one finger
* **Approach:** the player first, never the editor

### Live preview on a device

Size `L`.

* **Why:** see a change on a phone or handheld while editing
* **Current state:** none
* **Done when:** a change in the editor shows on a connected device within a second or two
* **Depends on:** iOS and Android
* **Approach:** to be planned

### D3D12 and console readiness

Size `XL`, task 6.8 in [TODO.md](TODO.md#milestone-6-tools-and-reach).

* **Why:** best Windows support, and a step toward consoles
* **Current state:** `engine/rhi/d3d12/README.md` only
* **Done when:** all GPU tests pass on D3D12
* **Depends on:** 3.11
* **Approach:** a third RHI backend. Console code stays in private repositories (D-001)

### Game accessibility, analytics and build automation

Size `L`, task 6.9 in [TODO.md](TODO.md#milestone-6-tools-and-reach).

* **Why:** helps finished games reach and keep more players
* **Current state:** editor Reduce motion (`editor/app/Preferences.cpp`) and engine CI
* **Done when:** games get text scaling, color-blind filters and captions; builds run from one command in CI; analytics is opt-in
* **Depends on:** 0.14
* **Approach:** three separate pieces; start with accessibility

## Making games with less code

### Visual scripting (Flow)

Size `XL`, task 4.5.

* **Why:** opens the engine to people who don't write code
* **Current state:** planned as M3-B3 in [docs/ROADMAP.md](docs/ROADMAP.md)
* **Done when:** the roadmap's criteria for M3-B3 are met
* **Depends on:** none
* **Approach:** generate readable Luau from the existing manifest, as already planned

### A code editor inside Ayana

Size `L`.

* **Why:** small script changes without leaving the editor
* **Current state:** scripts open in your own editor; the stubs and structured errors it needs exist (D-054). Planned as M3-B2 in [docs/ROADMAP.md](docs/ROADMAP.md)
* **Done when:** a C# script opens with highlighting and a squiggle under an unknown name, and saving it reloads the running game
* **Depends on:** none
* **Approach:** Lua, C# and C++ with completion from the generated stubs; AI changes only as proposals (D-044)

### Node-based material editor

Size `XL`, task 6.1 in [TODO.md](TODO.md#milestone-6-tools-and-reach).

* **Why:** lets artists make materials without code
* **Current state:** none; its graph would write 5.3's materials
* **Done when:** a graph produces readable Slang and previews live
* **Depends on:** 5.3, 4.5
* **Approach:** share the node editor with Flow

### Live collaborative editing

Size `XL`.

* **Why:** two people build one scene together
* **Current state:** none; scenes are text files that Git can merge
* **Done when:** two editors share a scene, with each person's changes and undo kept apart
* **Depends on:** none
* **Approach:** to be planned; the undo steps (D-036) are already small changes that could be sent

## 2D, to build

### LDtk and Tiled import

Size `M`, task 6.3 in [TODO.md](TODO.md#milestone-6-tools-and-reach).

* **Why:** many 2D teams already use these editors
* **Current state:** none
* **Done when:** sample maps from both import with layers and collision, and reimport on save
* **Depends on:** 1.7
* **Approach:** both use documented JSON formats

### Isometric and hexagonal grids

Size `L`, task 6.4 in [TODO.md](TODO.md#milestone-6-tools-and-reach).

* **Why:** supports more kinds of strategy and role-playing games
* **Current state:** square grids only (`engine/scene/include/ayana/scene/Tilemap.h`)
* **Done when:** painting, sorting, collision and pathfinding work on both
* **Depends on:** 1.4, 1.7
* **Approach:** put cell-to-world conversion behind a grid type

### Inverse kinematics for 2D bones, and Spine import

Size `L`, task 6.5 in [TODO.md](TODO.md#milestone-6-tools-and-reach).

* **Why:** smooth character animation with few images
* **Current state:** sprites have meshes, bones, weights and clips (4.24, D-299); no inverse kinematics
* **Done when:** a rigged sprite's hand or foot reaches a point, and a Spine file plays
* **Depends on:** 4.24
* **Approach:** 3D's solvers (3.8) on the sprite's rig. The Spine runtime has its own license and needs approval

### Spline terrain, vector shapes and SDF shapes

Size `L`, task 6.6 in [TODO.md](TODO.md#milestone-6-tools-and-reach).

* **Why:** organic 2D levels and sharp graphics at any size
* **Current state:** none
* **Done when:** a spline can be edited, filled, textured and collided with
* **Depends on:** 1.2
* **Approach:** a shared path type with a triangulated mesh

### Procedural level generation

Size `M`, task 6.7 in [TODO.md](TODO.md#milestone-6-tools-and-reach).

* **Why:** useful for roguelikes
* **Current state:** areas paint by rules (4.6) and Scatter places things in 3D (4.21); no level generators
* **Done when:** noise, rooms-and-corridors and rule-based generators work from scripts with a seed
* **Depends on:** 1.10
* **Approach:** an engine library over the tile API

## 3D, to build

### Ray tracing

Size `XL`, task 6.10 in [TODO.md](TODO.md#milestone-6-tools-and-reach).

* **Why:** higher image quality on strong hardware
* **Current state:** none; global illumination and reflections trace in compute (4.15, 5.7). Upscaling is 5.12
* **Done when:** reflections or shadows are traced in hardware where there is any, and look alike where there isn't
* **Depends on:** 5.7, 5.12
* **Approach:** Metal's and Vulkan's ray tracing behind the RHI. DLSS has its own license and needs approval

### Crowds

Size `L`, task 6.11 in [TODO.md](TODO.md#milestone-6-tools-and-reach).

* **Why:** cities and large battles
* **Current state:** characters already keep out of each other's way on a Navigation Mesh (Detour Crowd, `engine/navigation/src/NavMesh.cpp`); nothing made or measured for a thousand of them
* **Done when:** 1,000 animated agents move at 60 frames per second
* **Depends on:** 3.7, 3.9, 3.11
* **Approach:** Detour Crowd with GPU skinning

### VR and AR

Size `XL`.

* **Why:** a separate audience
* **Current state:** none
* **Done when:** the 3D sample runs on one headset
* **Depends on:** 3.4
* **Approach:** OpenXR (Apache-2.0)

## Gameplay

### Files and textures from scripts

Size `S`, task 6.2 in [TODO.md](TODO.md#milestone-6-tools-and-reach).

* **Why:** game balance kept in a data file, and minimaps drawn from the level
* **Current state:** none; scripts read only their save data. Found with Emberwood (G8 and G14 in [docs/emberwood-gaps.md](docs/emberwood-gaps.md))
* **Done when:** a script reads a JSON file of the project, and shows a texture it made
* **Depends on:** none
* **Approach:** two small additions to the script functions, in all three languages

### Behavior trees and AI perception

Size `L`.

* **Why:** reusable enemy logic
* **Current state:** none
* **Done when:** a tree can be edited, watched while playing, and used from scripts
* **Depends on:** none
* **Approach:** share the node editor with Flow if 4.5 is built

### Gameplay frameworks

Size `XL`.

* **Why:** abilities, inventory, quests and dialogue recur in many games
* **Current state:** sample scripts only
* **Done when:** each is an optional package with a sample
* **Depends on:** plugin API, packages and mods
* **Approach:** script packages, not engine code

### Plugin API, packages and mods

Size `XL`.

* **Why:** lets others extend the editor and games
* **Current state:** external engine modules (`CMakeLists.txt`) and C++ gameplay modules
* **Done when:** a package can add a component and an editor panel, and be installed by version
* **Depends on:** 0.13
* **Approach:** start with script packages

### Multiplayer

Size `XL`.

* **Why:** a common request that is hard to add late
* **Current state:** none
* **Done when:** two players share a scene with prediction under simulated lag
* **Depends on:** 4.2 for rollback
* **Approach:** GameNetworkingSockets (BSD) and replicated fields in the manifest

## Not in any plan yet

Noticed as missing while this list was made. None has been asked for or thought through:

* Playing video files.
* Achievements and other store services, such as Steam's.
* Ready-made downloads of Ayana: today it's built from its source.
