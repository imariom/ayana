# Decisions

Each entry records a choice made where the brief left room, why it was made, and what would change it.

## D-001 Dependencies through CPM.cmake, not vcpkg (2026-11-27)

**Choice:** CPM.cmake v0.43.2, vendored as `cmake/CPM.cmake`. Every dependency is pinned in
`cmake/Dependencies.cmake` to a tag, a commit or a URL with a SHA256.

**Why:**
* The build needs no extra tool: `cmake --preset …` is enough, on every platform and in CI.
* Some dependencies don't fit a package manager well: Dear ImGui's *docking* release tags, Apple's metal-cpp zip,
  and prebuilt Slang compiler archives (a build tool, per host). CPM handles all of them the same way.
* Pins sit next to the build code, so updating a dependency is a one-line diff.
* Private console repos can add their own packages with the same mechanism.

`CPM_SOURCE_CACHE` is set to `.cache/cpm` in the presets, so clean rebuilds don't download again.

**Would change if:** the number of heavy, compiled dependencies grows (for example LLVM or ICU), where binary
caching in vcpkg pays off.

## D-002 Metal backend compiles MSL at load time (2026-11-27)

The Xcode install here has no offline Metal compiler (`xcodebuild -downloadComponent MetalToolchain`), and
CI runners may not have it either. `ayana_add_shaders()` therefore embeds Slang's MSL output, and the Metal
backend compiles it with `newLibrary(source:)` at startup (tens of milliseconds for the built-in shaders).
`rhi::ShaderCodeFormat::MetalLibrary` is already supported, so switching to precompiled `.metallib`s only
changes the build step.

## D-003 Licenses: OFL fonts and ISC icons accepted for assets (2026-11-27, approved by the project owner)

Code dependencies must be MIT, BSD, zlib or Apache-2.0. Agreed exceptions:
* SIL OFL 1.1 for the font files required by `docs/design/STYLE.md` (Inter, JetBrains Mono, Space Grotesk).
  They are vendored in `editor/assets/fonts/` with their license texts and embedded in the editor binary.
* ISC (equivalent to MIT) for the Lucide icon font.
* Apache-2.0 WITH LLVM-exception for the Slang compiler, which is only a build tool.

## D-004 `std::format` instead of fmt (2026-11-27)

Apple clang 21, recent GCC and MSVC ship `std::format`, so the logger uses it and fmt is not needed.

## D-005 Editor chrome drawn on top of Dear ImGui docking (2026-11-27)

The mockups use floating rounded panel cards with 40 pt headers, 34 pt tabs (grip, type icon, title, ×) and 8 pt
gaps. Dear ImGui docking can't style tabs per item. So:
* ImGui still owns the docking behavior: dragging tabs, drop targets, splitters, closing.
* ImGui's tab and title colors are transparent, and each window's label is blank padding of the right width.
* `editor/app/DockChrome.cpp` reads the dock-node geometry after `DockSpace()` and draws the cards, headers,
  tabs and header actions into the background draw list.
* `DockingSeparatorSize = 8` gives the gaps between cards.

Floating (undocked) windows still use the plain ImGui title bar. Restyling them is tracked in the roadmap.

## D-006 Native title bar on macOS (2026-11-27)

The mockup's 52 pt title row (logo, menus, search, project name, avatar) is drawn by the editor inside the
window, under the standard macOS title bar with traffic lights. A custom, borderless title bar needs
per-OS work (drag regions, window buttons) and is deferred.

## D-007 UI sizes are points; HiDPI via framebuffer scale (2026-11-27)

STYLE.md pixel values are treated as logical points. The window is created with SDL's high-pixel-density
flag; Dear ImGui (1.92+) rasterizes fonts at the framebuffer scale, and the Scene viewport allocates its
render target in physical pixels (`points × DisplayFramebufferScale`), so everything is sharp on Retina.

## D-008 Where the mockup and STYLE.md differ (2026-11-27)

* In the light mockups, selected rows show near-white text on `#ECEAFB`. STYLE.md specifies `#17171B` text on
  `bg.selected` in light mode, so the editor follows STYLE.md.
* The mockup content is illustrative. In M0:
  * The toolbar target reads "macOS · Metal", the real backend.
  * Hierarchy, Inspector and Console show the real scene and log.
  * Play / Pause / Step and Build & Run are present but disabled, or they log which milestone delivers them.
  * Game, Animation and Profiler are placeholder tabs.
* `icon.grip` has no light value in STYLE.md. The dark value (`#80808C`) is used in both themes.
* Light-theme menu highlight should be `button.strong` with white text. Dear ImGui can't change text color on
  hover, so M0 uses the neutral `bg.hover` highlight in both themes (listed as a known gap).

## D-009 One RHI device API with runtime backend selection (2026-11-27)

`rhi::Device` is an abstract interface chosen at runtime through a registry, rather than a compile-time
alias. Windows will ship D3D12 and Vulkan in one binary, and a virtual call per command is negligible next to
driver cost. Resource objects are handles, so the virtual boundary is only at the device and command-list level.

## D-010 Scene is a placeholder (2026-11-27)

`engine/scene` is a flat entity list with fixed optional components. It exists to drive the renderer and editor
in M0. The ECS with generated reflection (M2) replaces it. The `RenderWorld` boundary keeps that change away
from the renderer.

## D-011 Presets use Ninja; Windows uses MSVC (`cl`) (2026-11-27)

The brief asks for Ninja. On Windows the presets select `cl` and expect a Developer Command Prompt (CI uses
`ilammy/msvc-dev-cmd`). A `clang-cl` variant can be added when needed.

## D-012 Warning level (2026-11-27)

Our own targets build with `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast
-Wnon-virtual-dtor -Wcast-align -Wnull-dereference -Wformat=2 -Wimplicit-fallthrough` (`/W4 /permissive-` on MSVC).
`-Werror` is on in CI (`AYANA_WARNINGS_AS_ERRORS=ON`). Third-party code is compiled with warnings off and
included as `SYSTEM`.
`-Wdouble-promotion` was dropped because Metal's API takes doubles (clear colors, viewports). Apple's
"duplicate libraries" linker warning is silenced because CMake repeats static libraries on purpose.
