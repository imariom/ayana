# Milestone 4, the WOW features: plan

> **Status:** started 2026-12-18. The tasks, with what counts as done, are 4.1 to 4.11 in [TODO.md](../../TODO.md).

**Goal:** features that make Ayana stand out, building on what it already does well: pixel art and 2D light, hot reload, and
repeatable runs.

"Milestone 4" here is TODO.md's, not the roadmap's "M4: 3D". That one is done apart from the D3D12 backend (D-275).

## What's already there

Some of TODO.md's notes are older than Milestones 2 and 3:

* **4.1 HD-2D:** sprites already draw in 3D scenes, sorted with see-through meshes and particles (D-258), but unlit and always
  facing one way. Shadows, fog, bloom and the post stack exist. Depth of field doesn't.
* **4.4:** shaders are compiled by Slang at build time and embedded in the binary. The Slang release Ayana already pins includes the
  compiler library, so the editor can call it in development builds without a new dependency.
* **4.7:** soft 2D shadows, bloom, shake, tweens and time scale exist. Sprites have no normal map, and hit-stop and squash and stretch
  take several calls.
* **4.9:** a packaged game exists now (0.14, D-274), so both can be measured.
* **4.5 Flow** is the roadmap's M3-B3. Assist and its Proposals (M3-B1) are done, so Flow can use them as planned.

## Order

| Step | Task | Why here |
|---|---|---|
| 1 | 4.9 Startup time and download size | Small. Measures before the features below add weight, and keeps them honest |
| 2 | 4.4 Reload shaders live | Speeds up the rendering work in 3 and 4 |
| 3 | 4.7 2D lighting and game feel | Normal maps for sprites are what HD-2D lights |
| 4 | 4.1 HD-2D | The milestone's showpiece: 2D art lit in 3D, with depth of field |
| 5 | 4.3 Live Aseprite import | Pixel artists' daily tool, on top of 1.1's sprite assets |
| 6 | 4.6 Rule-based level painting | Builds on 1.10's autotiling |
| 7 | 4.2 Time-travel debugging | Viewing first; resuming from the past later |
| 8 | 4.10 Gameplay rewind | Needs 4.2's recorder |
| 9 | 4.5 Visual scripting (Flow) | Large; the roadmap's M3-B3 criteria are its done-when |
| 10 | 4.8 Web export | Largest and riskiest: a WebGPU backend and a new toolchain, so last |
| — | 4.11 Larger WOW features | A list to choose from: each needs the owner's choice, then its own task |

## Rules for the whole milestone

* Earlier milestones' rules stay: every rendering step has a pixel test on Metal and Vulkan, someone looks at a picture, and
  MeadowDash and The Lost Gate still win their tests after each step.
* **2D changes only where a task says so** (4.7's normal maps, 4.3's imports, 4.6's painting). A sprite without a normal map looks
  exactly as before.
* **Flow follows the AI and scripting rules** in CLAUDE.md: its Luau is visible in the split view, and the AI edits graphs only
  through Proposals that are one undo step each.
* **Web export starts with Lua games** (4.8's approach). C# and C++ games stay desktop-only until a later task.
* **New tools and libraries,** each with the task that needs it, at its latest stable version and permissively licensed: Emscripten
  (MIT) and Dawn's WebGPU headers for Emscripten (BSD-3-Clause) for 4.8. Aseprite files are read directly; their compressed pixels
  use the zlib decoder already in stb_image.
* **HD-2D's sample** uses MeadowDash's pixel art with normal maps made from it, until the owner has art made for it.
* One branch and pull request per step (`m4/<topic>`), each with its CI checked.
