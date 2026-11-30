# Game UI and the UI Designer: design

> **Status:** mockups for the owner's approval. Nothing is built. These are drawings: the names, fonts, counts and
> embedding setting shown in them are examples.

| Mockup | Shows |
|---|---|
| [09-ui-designer.png](mockups/dark/09-ui-designer.png) | The designer: element tree, elements to add, canvas with a HUD, Inspector for a text element |
| [10-ui-fonts.png](mockups/dark/10-ui-fonts.png) | The font picker: project, system and imported fonts |
| [11-ui-button-states.png](mockups/dark/11-ui-button-states.png) | A pause menu: anchor presets, 9-slice, button states, navigation and events |

## How it works

* **A UI document** (`.ui`) is a text asset holding a tree of elements, edited in the **UI Designer** tab. A
  **UI Canvas** component on a scene object shows a document in the game; several can be stacked (HUD under a
  pause menu), each with an order. Documents can be reused inside other documents, like prefabs.
* **Elements:** Panel, Image, Text, Button, Progress Bar, Toggle, Slider, Text Input, Scroll View, and the layout
  containers Row, Column and Grid.
* **Layout:** every element has an anchor (a corner, an edge, the center or stretch), a position, size and pivot.
  The canvas has a design resolution (1920×1080 in the mockups) and a scale mode: scale with the screen, or whole
  steps only for crisp pixel art. The designer previews other resolutions, aspect ratios and the safe area.
* **Images** can be drawn simple, sliced (9-slice, with a border editor), tiled or filled by a fraction.
* **Interaction:** buttons have Normal, Hover, Pressed, Focused and Disabled looks. Mouse, keyboard and gamepad
  work; navigation order is automatic and can be changed. Events call a method on a script.
* **Scripts** find elements by name and set text, values and visibility, from C#, Lua and C++.
* **Editing:** drag, resize, snap, nudge, multi-select, copy and paste; every change is undoable; the same
  Inspector as the rest of the editor. The UI Elements and Add Element panels appear with the designer.

## Fonts

* **Three sources:** the project's fonts, **fonts installed on this computer**, and **imported files** (`.ttf`,
  `.otf`, `.ttc`; browse or drop).
* **Choosing a system font copies it into `Assets/Fonts`.** A game must carry its fonts: another computer may not
  have them.
* **Licensing is shown, not hidden.** Many installed fonts (most that come with macOS and Windows) may not be
  redistributed inside a game. The picker shows the file's embedding setting, warns that it isn't a license, and
  asks you to confirm your right to include the font. If a file's setting forbids embedding, the picker says so.
* **Rendering** uses `stb_truetype`, part of the already pinned `stb` dependency, so nothing new is added. Smooth
  text, or crisp pixels for pixel fonts. Installed fonts are found by reading each system's font folders.
* **Limits at first:** a variable font uses its default style; color emoji and right-to-left or complex scripts
  (Arabic, Hindi and others, which need text shaping) aren't supported.

## Delivery stages (each one you can try)
1. Text and fonts (with the picker), images and panels, drawn in the game.
2. The UI Designer: canvas, tree, anchors, layouts, resolutions, undo.
3. Buttons, states, events, keyboard and gamepad navigation.
4. Progress bars, toggles, sliders, text input, scroll views, reusable documents.
5. Emberwood's HUD, title, pause menu and prompts.

## Open for the owner
* Are the layout and workflow right? Anything missing?
* May new projects include **Inter** (OFL) as the default game font? D-003 allows OFL only for the editor's fonts,
  so this needs approval. Without it, a new project has no font until you add one.
