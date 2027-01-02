# Features

Every feature of Ayana in one place: what works today, and what is still to be built. **This file is the one to keep up to date**
when a feature is added, finished or planned.

Last checked against the code on 2027-01-01.

| Looking for | Go to |
|---|---|
| What the engine can do | [Part 1: what works](#part-1-what-works) |
| What it can't do yet | [Part 2: still to build](#part-2-still-to-build) |
| Why something works as it does | [docs/DECISIONS.md](docs/DECISIONS.md), by the `D-nnn` numbers here |
| How finished tasks were planned and checked | [TODO.md](TODO.md), milestones 0 to 9 |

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
| [Platforms and rendering base](#platforms-and-rendering-base) | 9 | 6 |
| [Editor](#editor) | 23 | 7 |
| [Assets](#assets) | 8 | 3 |
| [2D](#2d) | 26 | 7 |
| [3D: picture](#3d-picture) | 16 | 2 |
| [3D: large scenes](#3d-large-scenes) | 7 | 4 |
| [3D: movement and effects](#3d-movement-and-effects) | 18 | 11 |
| [Scripting](#scripting) | 21 | 12 |
| [Game UI, sound and languages](#game-ui-sound-and-languages) | 8 | 3 |
| [Testing and shipping](#testing-and-shipping) | 7 | 5 |
| [AI in the editor](#ai-in-the-editor) | 2 | 1 |
| **All** | **145** | **64** |

**Still to build:** 6 features, in [Part 2](#part-2-still-to-build).

# Part 1: what works

## Platforms and rendering base

| Feature | What it does | More | Still missing |
|---|---|---|---|
| macOS | Editor, player and packaged games, on Metal. The main development platform | | Signing for other people's Macs ([Part 2](#signing-and-notarization-on-macos)) |
| Windows | Editor, player and packaged games, on Vulkan or Direct3D 12 | D-381 | CI has only a software GPU there; both were tried on one real machine, with Intel graphics |
| Linux | Editor, player and packaged games, on Vulkan | | Tested with software rendering; Wayland, the Steam Deck and real graphics cards untested |
| Metal, Vulkan and Direct3D 12 backends | One rendering interface with compute, indirect draws, GPU timings and compressed textures. Direct3D 12 is a choice on Windows, and steps in when Vulkan can't start | D-029, D-268, D-381, D-387 | WebGPU |
| Background loading | Textures, models and scenes load on worker threads; scripts can load ahead and follow the progress | D-206 | |
| Projects open complete | The first scene's pictures and models load on all cores before the editor shows; a project that takes long has a loading screen | D-436 | |
| Ready before you open | Sound, .NET and the Game view's renderer are prepared while the window opens and the Hub shows | D-437 | |
| Pipelines kept on disk | On Vulkan, for the editor and for built games; Metal's are kept by the system | D-438 | Direct3D 12, if a real card shows it helps |
| Fast first launch | Metal shaders are compiled when the engine is built. A start that takes long shows the splash with what's being done, and the log has each step's time | D-371, D-434 | All pipelines are made at startup, also unused ones |

## Editor

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Project Hub and templates | Recent projects, and new ones from Top-Down RPG, 3D Adventure, 2D Platformer (Lua or C#), 3D Showcase or Empty | D-038 | |
| Panels and layouts | Hierarchy, Inspector, Scene, Game, Assets, FileSystem, Console, History and more; docked, in windows of their own, or in saved layouts | D-241, D-345 | |
| Help where you work | A "?" on every component, and in Add Component, says what it's for; a First Steps card for someone new | D-396, D-397 | A link to the manual, once it's on the web |
| Undo for everything | Named steps, a history to jump around in, and undo for file changes too | D-036 | Each step compares the whole scene, which may be slow in very large ones |
| Prefabs | Reusable objects whose copies keep their own changes, with Apply and Revert | D-037 | Prefabs inside prefabs, variants; moving a part to another parent isn't kept as a change |
| Scene view | Move, turn, scale and rect tools, snapping, orbit and fly with Ayana's or Blender's mouse buttons, a ball of axes, a line around what's selected, local and world axes, surface placing, lit, unlit and wireframe; hiding and locking objects | D-254, D-265, D-336, D-390, D-470, D-471 | |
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
| Terrain and plant brushes | Raise, lower, smooth and paint the ground, cut holes, dig caves, and sow plants | D-367, D-368, D-468 | |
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
| 3D models | glTF and GLB with textures, parts, skeletons and animations | D-242, D-243 | FBX and OBJ |
| Texture compression | BC7 and BC5 for 3D materials | D-266 | ASTC, for mobile |
| Sound files | WAV, OGG, MP3 and FLAC | | |
| Fonts | TTF and OTF, with a picker | [docs/UI.md](docs/UI.md) | Variable font styles |
| Text formats | Scenes, prefabs, materials and animators are readable text, good for version control | D-034 | |

## 2D

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Sprites | Sheets or free-form frames, pivots, and small images packed together by themselves | D-210, D-211 | |
| Sorting | Named layers, and sorting by Y for top-down games | D-214 | |
| Pixel-perfect camera | Whole-pixel scaling and snapping, a fixed resolution with bars, drawn small for large pixels | D-218, D-458 | |
| Follow camera and parallax | Dead zone, bounds, zoom, shake and layers that move slower | D-218, D-219 | |
| Tilemaps | Large maps with layers, merged collision and normal maps | D-217, D-458 | |
| Isometric and hexagonal grids | Painting, collision, shadows, sorting, pathfinding and scripts on diamonds and hexagons | D-377, [Hexfield](docs/samples/hexfield.md) | Terrains that fit hexagons; heights |
| Maps from LDtk and Tiled | Placed like prefabs: layers, solid tiles, mirrored tiles, objects that become the project's prefabs; saving the map updates the scene | D-376, [Two Maps](docs/samples/two-maps.md) | Zstandard; mirrored tiles' own collision shapes |
| Terrains and area painting | Tiles pick their own edges; a painted forest makes its own tiles by rules | D-222, D-283 | |
| Animation | Clips with events, and state machines | D-190 | |
| Sprites that bend | Meshes, bones and clips | D-299, [Reef](docs/samples/reef.md) | Keying a pose in the view |
| Inverse kinematics for 2D bones | Hands and feet that reach for objects, tails that curl to a point, heads that look, from the Inspector and scripts | D-378, [Inkwood](docs/samples/inkwood.md) | |
| Characters from Spine | Placed like prefabs: animations with events, meshes, constraints and outfits; exporting again updates the scene | D-378 | Clipping, physics constraints, a second atlas page, `.skel` files |
| Vector shapes and spline terrain | Rectangles, ellipses, stars and curved paths, sharp at any size, with holes, gradients, textures, outlines that change width, glows, grass on their edges, collision and shadows; scripts move things along them | D-379, D-461, [Inkwood](docs/samples/inkwood.md) | |
| Levels made by rules | Rooms with corridors, caves, noise and rules drawn as small pictures, from scripts; the same level for a seed on every platform | D-380, [Hexfield](docs/samples/hexfield.md) | In the editor; wave function collapse; 3D levels |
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
| Your own shaders | A few lines of Slang, with settings in the Inspector; for sprites too. A mesh's shadow has the shape and the holes they give it | D-354, D-457 | |
| Materials made of nodes | A graph that writes a shader you can read, with a live preview; for sprites too | D-374, [Curios](docs/samples/curios.md) | Groups, graphs inside graphs, a preview on each node |
| Ready-made styles | Outline, Dissolve, Flash, Glow, Palette Swap, Toon and Rim Light | D-355, D-457 | |
| Lights and shadows | Sun, point and spot lights, all with shadows | D-247, D-248, D-260 | |
| Sky and image lighting | A sky of colors and clouds, or a picture that lights the scene | D-255, D-259 | |
| Global illumination | Light that bounces, and follows as things move | D-290, [Atrium](docs/samples/atrium.md) | |
| Reflections | From probes and from the screen | D-358 | |
| Ray-traced reflections | The whole scene, also what the camera doesn't see, traced by the graphics card; from the screen where it can't | D-385, [Gallery of Mirrors](docs/samples/gallery-of-mirrors.md) | Direct3D 12, and Vulkan on a Mac; foliage, hair and particles in them; traced shadows |
| Fog and beams | Mist with light falling through it, on particles and hair too | D-359, D-448 | |
| Decals | Dirt, cracks and posters on any surface, and mud or wounds that stay on an animated character's skin | D-360, D-460 | |
| Finish | Exposure, tone curve, color looks, vignette, grain, bloom, ambient occlusion and depth of field; most of it for 2D too. Looks from `.cube` files, which fade into each other. Motion blur | D-353, D-281, D-449, D-450 | |
| Anti-aliasing and upscaling | Four samples a pixel, or smoothing over time from a smaller picture, whose size can follow the frame time | D-249, D-363, D-459 | |
| HD-2D | Lit pixel-art sprites in 3D scenes | D-280, [Glade](docs/samples/glade.md) | |
| Cameras | Perspective and orthographic; a camera that draws into a texture, for monitors, portals and maps; split screen. In 2D too | D-245, D-451, D-452, [Night Watch](docs/samples/night-watch.md), [Berry Bump](docs/samples/berry-bump.md) | |

## 3D: large scenes

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Culling, instancing and levels of detail | Only what's seen is drawn, far things are simpler, and very far ones can be pictures | D-246, D-267, D-269, D-463, D-464, D-466 | |
| Virtualized geometry | Your own models of millions of triangles | D-289, D-362, [Boulders](docs/samples/boulders.md) | Animated models; shadows from its fine parts |
| World streaming | Worlds of cells that load around the player | D-288, D-467, [Expanse](docs/samples/expanse.md) | |
| Terrain | Sculpted ground with eight painted layers, holes, caves one can walk into, collision and step sounds | D-367, D-468, [Highland](docs/samples/highland.md) | Changing it while playing |
| Foliage | A hundred thousand plants that sway and bend away | D-368 | Plants on other things than a Terrain |
| Weather and time of day | Rain, storms, drops on windows, snow with tracks in it, fog, wet ground, sunrise to night | D-369, D-445 to D-447, [Lookout](docs/samples/lookout.md), [Lamplight](docs/samples/lamplight.md) | |
| Procedural content | Forests, meadows, roads and fences placed by rules | D-296, [Countryside](docs/samples/countryside.md) | Keeping plants off roads |

## 3D: movement and effects

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Physics | Bodies, six collider shapes, triggers, rays and shape checks | D-252 | Several colliders on one body |
| Joints | Doors, chains, lifts, springs and motors; axes locked one by one | D-364, [Contraption](docs/samples/contraption.md) | Ragdolls; two joints on one object |
| Character controller | Walks, climbs steps and jumps | D-253, [The Lost Gate](docs/samples/lost-gate.md) | |
| Animated characters | Blends, layers, events, state machines and root motion | D-261, D-262 | |
| Faces and other shapes | Morph targets, moved by clips, in the Inspector and by scripts | D-454, [Berry Bump](docs/samples/berry-bump.md) | The change itself in motion blur |
| Feet, hands and heads | Feet on uneven ground, hands that reach, heads that look | D-263 | |
| Motion matching | Natural starts, turns and stops | D-291, [Stroll](docs/samples/stroll.md) | A library from motion capture files |
| Navigation | A map of where characters can walk, finding the way, and keeping out of each other's | D-264 | Links to jump across, areas that cost more, moving obstacles |
| Senses | Characters see, hear and feel harm, take a moment to be sure, and remember where someone was, in 2D and 3D | D-410, [Night Watch](docs/samples/night-watch.md) | |
| Behavior trees | What a character does, as steps in a readable file: chase, search, patrol, and calls to scripts in any language | D-411, D-413 | One tree as a step of another |
| Behavior panel | A tree as boxes to add, drag and set, and what runs shown while playing | D-412 | Folding part of a large tree |
| Crowds | Thousands of animated characters that find their ways and keep apart | D-386, D-465, [Market Day](docs/samples/market-day.md) | Steering on several threads |
| GPU particles | Hundreds of thousands, bouncing off the scene, lit by lamps, taking and casting shadows | D-287, D-456 | |
| Cloth | Capes, flags and curtains, as sheets or from a model's own mesh, that tear and can be cut | D-292, D-462, [Windswept](docs/samples/windswept.md) | |
| Destruction | Things break where they're hit | D-293, [Rubble](docs/samples/rubble.md) | Joints between the pieces |
| Water and fluids | Lakes that ripple, with foam at their shores and behind what moves, and liquid that pours, fills cups and tips out | D-294, D-443, D-444, [Waterside](docs/samples/waterside.md) | Floating bodies; spray; fluids meeting models and landscapes |
| Hair | Tens of thousands of strands, lit by lamps, taking and casting shadows | D-295, D-456, [Breeze](docs/samples/breeze.md) | Meeting the body |
| Cutscenes | Cameras, movement, animation, sound and events on a timeline | D-365, [Threshold](docs/samples/threshold.md) | |

## Scripting

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Lua, C# and C++ | One set of functions in all three, any number of scripts on an object | [docs/SCRIPTING.md](docs/SCRIPTING.md) | |
| Compiling in the background | C# and C++ compile while you work, also when a project opens; Play waits for them. Lua needs none | D-435 | |
| Hot reload while playing | All three languages keep their values | D-058, D-060 | C# static fields start over |
| Input | Keyboard, mouse and gamepads, named actions, for each of up to 4 players, rebinding and rumble | D-181, D-182, D-453 | More than one finger on a touch screen |
| Timers, events and waiting | `wait` in Lua, `await` in C# | D-176 | |
| Scenes and objects | Load, add and unload scenes, prefabs by path, objects that survive | D-178, D-179 | |
| Save data | By key or by file, never half written | D-180 | |
| Multiplayer | One hosts, others join by address: shared objects and values, characters that answer at once in spite of lag, messages, a server without a window, and Play with 2 to 4 players in the editor | D-398 to D-403, [Dust Relay](docs/samples/dust-relay.md) | Joining over the internet by a code; judging a shot by what the player saw; tried on one computer only |
| Packages | Scenes, scripts, prefabs and more from a folder, a `.zip` or a Git address, with a lock file, the Packages panel and `ayana-build` | D-404 to D-406, [Workbench](docs/samples/workbench.md) | C++ in packages; a place to browse them; a notice of new versions |
| Editor extensions | Panels, menu items, tools, Inspector sections and importers in Lua, from a package or the project, all undoable | D-407, [reference](docs/EXTENSIONS.md) | In C# or C++ |
| Mods | Players add to a finished game that allows it: Lua, scenes, pictures, sounds and models, or files that replace the game's | D-408, [guide](docs/MODS.md) | Steam Workshop |
| Stats and abilities | A package: health, stamina and other numbers, what changes them for a while, and abilities that cost and cool down | D-414, [reference](docs/GAMEPLAY.md) | Called from C# and C++ |
| Inventory and items | A package: bags, chests and shops, things to use and wear, and a bag on the screen | D-415, [Caravan](docs/samples/caravan.md) | Called from C# and C++; dragging things in the bag |
| Quests | A package: things to do in steps that wait for items or any event | D-416, [Caravan](docs/samples/caravan.md) | Called from C# and C++; an editor to write them in, and not only read them |
| Dialogue | A package: conversations with choices as text files, translated, with a box that shows them | D-416, [Caravan](docs/samples/caravan.md) | Voices and pictures; called from C# and C++ |
| Data files | Scripts read the project's JSON, CSV and text files, in the packaged game too | D-375 | |
| Textures from scripts | A script draws a picture, for a sprite, a UI image or particles: minimaps, fog of war | D-375, [Sketchbook](docs/samples/sketchbook.md) | |
| Pause and slow motion | Time scale, pause and unscaled time | | |
| Code editor | The Code panel writes Lua, C# and C++ with colors, completion, help and underlined mistakes, find and replace, a map of the file, and a search in all of a project's scripts, in the font and theme you choose (Gruvbox too). An error leads to its line, and Assist explains it or suggests a fix | D-418, D-420 to D-424, D-433 | clangd isn't included: C++ help needs one on the computer |
| Visual scripting (Flow) | Graphs that write a readable script in Lua, C# or C++, lit up with their values while the game plays; nodes of your own; Assist makes and changes them | D-425 to D-432, [Fireflies](docs/samples/fireflies.md) | |
| Debugging | Attach a debugger to C# and C++, and draw debug shapes | D-064, D-186 | Tried on macOS only |

## Game UI, sound and languages

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Game UI | Text, images, buttons, toggles, sliders, bars, text inputs, scroll views, rows, columns and grids, each turned as you like | [docs/UI.md](docs/UI.md), D-440, [Market Day](docs/samples/market-day.md) | |
| UI input | Mouse, one touch, keyboard and gamepad, with an on-screen keyboard | [docs/UI.md](docs/UI.md) | |
| UI animation | Tweens that move, turn, scale, fade and tint, played on events | [docs/UI.md](docs/UI.md) | |
| Several languages | Texts in a table, changed while playing; every script, from right to left too, with fonts found for what a font lacks; emoji in color | D-191, D-441, D-442, [Market Day](docs/samples/market-day.md) | Thai, Lao and Khmer wrap only at spaces |
| Sounds and music | Volume groups, crossfades and streaming | D-185 | |
| Placed sound | In 2D and 3D, with distance and pan | D-209 | |
| Sound with space | Walls that muffle, and rooms that echo | D-366, [Hollow](docs/samples/hollow.md) | Sound around corners; different wall materials |
| Accessibility | Larger text and interface, color filters, captions from sounds and scripts, less motion, and the Game view as color-blind players see it | D-382, [Market Day](docs/samples/market-day.md) | Screen readers, high contrast |

## Testing and shipping

| Feature | What it does | More | Still missing |
|---|---|---|---|
| Build Game | A finished game for the system you're on, with name, icon and version | D-207, D-333 | Building for another system than your own |
| Build automation | One command that builds, zips, plays and reports a game, and a workflow that does it on GitHub for macOS, Windows and Linux | D-384 | Other services than GitHub |
| Analytics | Events from scripts to a server of your own, only when the player agrees, kept while there's no connection | D-383 | |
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

The order within a group isn't a promise.

| Feature | Group | Size | Why |
|---|---|---|---|
| [Signing and notarization on macOS](#signing-and-notarization-on-macos) | Reaching players | `S` | A Mac app or game that others download is blocked by Gatekeeper unless it's signed with a developer's certificate and notarized by Apple |
| [Web export with a shareable link](#web-export-with-a-shareable-link) | Reaching players | `XL` | The easiest way to share a game |
| [iOS and Android](#ios-and-android) | Reaching players | `XL` | The largest group of players |
| [Live preview on a device](#live-preview-on-a-device) | Reaching players | `L` | See a change on a phone or handheld while editing |
| [Live collaborative editing](#live-collaborative-editing) | Making games with less code | `XL` | Two people build one scene together |
| [VR and AR](#vr-and-ar) | 3D | `XL` | A separate audience |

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


## Making games with less code

### Live collaborative editing

Size `XL`.

* **Why:** two people build one scene together
* **Current state:** none; scenes are text files that Git can merge
* **Done when:** two editors share a scene, with each person's changes and undo kept apart
* **Depends on:** none
* **Approach:** to be planned; the undo steps (D-036) are already small changes that could be sent

## 3D, to build

### VR and AR

Size `XL`.

* **Why:** a separate audience
* **Current state:** none
* **Done when:** the 3D sample runs on one headset
* **Depends on:** 3.4
* **Approach:** OpenXR (Apache-2.0)

## Not in any plan yet

Noticed as missing while this list was made. None has been asked for or thought through:

* Playing video files.
* Achievements and other store services, such as Steam's.
* Ready-made downloads of Ayana: today it's built from its source.
