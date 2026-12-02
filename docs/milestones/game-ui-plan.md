# Polish phase 3, game UI: plan

> **Status:** built (steps 3.1 to 3.27, D-102 to D-126), waiting for the owner's try-out. Stage 7 (3.21 to 3.27)
> built the approved "Not yet" items. Stage 6 (3.13 to 3.18)
> built the editor as mockups 09 and 11 draw it, after the owner's review. The guide is
> [../UI.md](../UI.md). The design and mockups were approved first ([../design/ui-designer.md](../design/ui-designer.md),
> D-100). Steps 3.10 and 3.11 found and fixed two engine issues (nested Fit Content, menus reopened without focus);
> 3.10 was committed in two parts (scroll views, then text input).

The design's five delivery stages, split into twelve steps. Each step is built, tested, committed and pushed on
its own. After each stage you can try it.

## How it's built

* **UI elements are objects in the scene,** with UI components instead of a Transform's role: a `UI Rect` (anchors,
  pivot, position, size) plus `UI Image`, `UI Text`, `UI Button` and so on. A `UI Canvas` object holds them as its
  children. This is how Unity's UI works, and here it means everything already built applies to UI with no new
  code:
  * the Hierarchy is the element tree, and the Inspector edits elements;
  * undo, copy and paste, prefabs and scene files work;
  * scripts in all three languages reach elements as they reach any object:
    `scene.find("Score").UIText.text = "12"`, `Entity.UIText`, `entity.getUIText()`.
* **A UI document (`.ui`)** is a file in the scene format holding one element tree. A canvas shows a document by
  making it part of the scene, as a prefab instance is: edits made in the scene stay overrides, and changes to the
  document reach every canvas. A document can contain other documents, as prefabs can.
* **The UI Designer** opens a `.ui` file like a prefab, with its own view in place of the Scene view: the canvas at
  the chosen resolution, element outlines, move and resize handles, anchor presets, snapping and safe-area
  preview. The tree and Inspector are the normal panels.
* **Drawing:** layout runs each frame and turns the elements into screen-space quads. The renderer draws them
  last, over the game, after lighting and bloom, so UI is never tinted by night or glows. Text and images use the
  existing sprite pipeline: glyphs live in a white-and-alpha atlas texture, so **no new shader is needed**.
* **Fonts:** `stb_truetype` (in the already pinned `stb`) reads `.ttf`, `.otf` and `.ttc` files; glyphs are packed
  into atlases on demand, per font and size. Inter comes with new projects (D-100).
* **Input:** mouse, keyboard and gamepad (the platform layer already reads gamepads). A click or key the UI uses
  doesn't also reach the game.
* **Events** (a button's On Click) name an object and a method. Lua calls the function of that name on the
  object's Lua scripts; C# calls the public method of that name; C++ calls one registered with `AYANA_METHOD`.

## Steps

### Stage 1: text, images and panels in the game

| Step | What | Tested by |
|---|---|---|
| 3.1 | **Fonts and text layout** (engine): loading, glyph atlas, measuring, wrapping, alignment, line height, UTF-8, a fallback box for missing characters. A Font asset type | Unit tests: metrics, wrapping, alignment, UTF-8, atlas reuse |
| 3.2 | **UI in the game:** UI Canvas (screen size, scale with screen or whole steps for pixel art), UI Rect (anchors, pivot), UI Image (simple, 9-slice, tiled, filled), Panel, UI Text. The overlay pass in the player, the Game view and headless runs. Create > UI | Layout and 9-slice unit tests; a GPU screenshot test; headless watches on element rects |
| 3.3 | **Fonts in projects:** Inter and its license in new projects and the samples; the font picker (project, installed on this computer, imported); copying a system font into `Assets/Fonts`; the embedding setting, the warning and the confirmation (mockup 10) | Font-folder scan and embedding-flag tests; a scripted editor check of the picker |

**Your try-out:** put text and images on screen in a game and change them from a script.

### Stage 2: the UI Designer

| Step | What | Tested by |
|---|---|---|
| 3.4 | **UI documents:** the `.ui` asset; showing one on a canvas; documents inside documents; overrides, Apply and Revert, as with prefabs | Scene-file and merge tests, like the prefab and script-list ones |
| 3.5 | **The designer view:** canvas, outlines, select, move and resize handles, anchor presets, snapping, nudging, multi-select; resolution, aspect ratio and safe-area preview; the Add Element panel (mockup 09). All undoable | A scripted editor check that drags and resizes with the mouse, then undoes |
| 3.6 | **Layouts:** Row, Column and Grid (spacing, padding, alignment, fit to content), in the game and the designer | Layout unit tests |

**Your try-out:** design a HUD and a menu, and see them in the game at several screen sizes.

### Stage 3: buttons and navigation

| Step | What | Tested by |
|---|---|---|
| 3.7 | **Buttons:** Normal, Hover, Pressed, Focused and Disabled looks (a tint or another image); mouse hit-testing; the UI taking the clicks it uses | Unit tests on states and hit-testing; headless runs with simulated clicks (a new `--click` option) |
| 3.8 | **Navigation and events:** keyboard and gamepad focus, automatic from the layout and changeable per element; On Click and the other events calling script methods in Lua, C# and C++ (mockup 11) | Navigation tests; a script in each language receiving events |

**Your try-out:** a pause menu you can use with the mouse, the keyboard and a gamepad.

### Stage 4: the other controls

| Step | What | Tested by |
|---|---|---|
| 3.9 | **Progress Bar, Toggle and Slider**, each with its value and events | Unit tests; headless runs |
| 3.10 | **Text Input and Scroll View:** typing, the caret and selection, clipping, scrolling by wheel, drag and gamepad | Unit tests; a scripted editor check |

### Stage 5: Emberwood

| Step | What | Tested by |
|---|---|---|
| 3.11 | **Emberwood's UI:** the HUD, banners with real text instead of pre-drawn images, a title screen, a pause menu and prompts | The Emberwood headless test, extended |
| 3.12 | **Docs and your try-out:** a UI guide, SCRIPTING, ARCHITECTURE and STYLE | |

### Stage 6: the designer as drawn (added 2026-11-30, after the owner's review)

The first five stages built the runtime and a basic designer. Mockups 09 and 11 show much more of the editor; this
stage builds it as drawn.

| Step | What | Tested by |
|---|---|---|
| 3.13 | **The UI workspace:** a **UI Elements** panel (the open document's tree with type labels, filter, add, hidden marks) and an **Add Element** panel (twelve tiles: click to add, drag onto the canvas or the tree), shown with the UI Designer. Toolbar as drawn: the document picker, **Preview** (try the UI in the designer without Play) | `--debug-ui-designer` extended; screenshot against mockup 09 |
| 3.14 | **The Inspector for UI:** a type badge; **Rect** with the anchor icon and the 4×4 preset popover (Alt: also move, Shift: also the pivot), position, W / H, pivot; short section names; **Image** with "Draw as", a border preview and a **9-slice border editor** | Unit tests for the presets; scripted check; screenshot against mockup 11 |
| 3.15 | **Text as drawn:** font styles (a family's weights), auto-fit size, overflow (wrap, clip, ellipsis), letter spacing, an **Outline**, color fields with swatches, aligned buttons, and the **Script access** snippet | Text layout tests; GPU image test |
| 3.16 | **Button states as drawn:** state tabs with per-state tint, text color, **scale over a duration** and **sound**; the designer's **State** preview; **Navigation** (Automatic or explicit neighbours, First focus) with the **navigation arrows** drawn on the canvas | Unit tests; scripted check |
| 3.17 | **Events as drawn:** several events per element (Click, Hover, Press, Release, Focus, Value Changed, Submit), each a **Target · Script.Method** picker listing the methods the target's scripts have (Lua, C#, C++), **+ Add event** | Event tests in all three languages; scripted check |
| 3.18 | **UI assets and components:** the Assets panel in UI mode (UI filter, **+ UI Document**, **Add Font...**, tiles saying "UI document", "Font · imported", "9-slice", "N frames"); `.ui` documents as **reusable components** dragged into a document or the canvas; `UI.Find` for scripts | Asset tests; scripted check |
| 3.19 | **Docs, screenshots against the mockups, and your try-out** | |

### Stage 7: the "Not yet" list, group A (approved 2026-12-01)

Each step documents its feature in [../UI.md](../UI.md) in words for users (the website's docs are made from it).

| Step | What | Tested by |
|---|---|---|
| 3.21 | **A UI helper for Lua and C++**, like C#'s `UI` | Lua and C++ script tests |
| 3.22 | **Scrollbars** for scroll views: drag, track clicks, sized to the view, auto-hide | Unit tests; designer check |
| 3.23 | **Undo inside a text field** (Cmd/Ctrl+Z, Shift+Z), typed letters grouped into words | Unit tests |
| 3.24 | **Multi-line text inputs**: new lines, Up/Down, vertical scrolling, the caret by click | Unit tests; GPU image |
| 3.25 | **UI animation**: a Tween component (move, scale, fade, color, rotate; easing, delay, loop), played on show, on events or from scripts | Unit tests; Preview check |
| 3.26 | **An on-screen keyboard for gamepads**, a ready-made restylable component | Unit tests; headless run |
| 3.27 | **UI in the world**: world-space canvases sorted with sprites, clickable through the camera; Emberwood's wolf health bars | Unit tests; GPU image; playtest |

## Choices made (recorded as decisions in each step)

* UI elements are scene objects with UI components, not a separate system (above).
* UI draws over the game in screen space, unaffected by 2D lighting and bloom. UI in the world, such as health bars
  over enemies, stays sprites for now.
* The first version doesn't do right-to-left or complex scripts, color emoji, or variable-font styles (as the design
  says).
* The hidden **Create > Canvas** menu item comes back in 3.2, as Create > UI.

## Risks

* **Text quality:** small text needs care with pixel alignment and atlas filtering. Step 3.1 compares rendered text
  with a reference image.
* **Size:** this is the largest phase. Each stage is usable on its own, so if it runs long, the later stages can
  move without leaving anything half-built.
