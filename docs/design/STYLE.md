# Ayana Editor — Style Guide

Source of truth for the editor's look. Pair it with the mockups in
`docs/design/mockups/{dark,light}/`:

- **This file** wins for exact values: colors, fonts, sizes, spacing.
- **The PNGs** win for layout, content and behavior.
- **Panel style:** `01-main-editor`, `02-project-hub`, `05-editor-2d-tilemap` and
  `06-play-mode-profiler` show the current panel style (floating rounded panels,
  draggable tabs). `03`, `04`, `07` and `08` predate it: use them for content and
  layout, and apply the rules below for styling.
- If this file and a mockup disagree on something not covered here, ask.
- **Sizes changed after the mockups were made** (denser UI, corners of at most 6px). Where a mockup shows
  larger fonts, paddings or rounder corners, the values in this file win.

All theme values live in one place in code (`editor/app/Theme.cpp`) as named
tokens. Never hard-code a color in a panel.

---

## 1. Principles

1. **Neutral.** The UI is charcoal/graphite (dark) or off-white (light), including selection, checkboxes,
   progress and folder icons. Brand violet marks only a few things (D-086).
2. **Panels are objects.** Every dockable panel is a floating rounded card with a
   draggable tab and a close button, so it is obvious it can be moved or closed.
3. **The viewport is content, not chrome.** The 3D/2D view and game view look the
   same in both themes.
4. **Never surprise the user in Play mode.** While playing, the editor gets a warm
   amber frame and banner (section 7).
5. **Everything has a shortcut** and is reachable from the command palette (Ctrl/Cmd K).

---

## 2. Color tokens

> **D-301:** the editor now ships two themes, **Dark gray** (the Dark Gray tokens below over Dark's) and
> **Light gray** (Light's tokens with gray surfaces: `bg.window` `#C9C9CF`, `bg.panel` `#E1E1E5`, `bg.tabstrip`
> `#D7D7DC`, `bg.tab.active` `#EAEAED`, `bg.raised` `#D9D9DE`, `bg.input` `#EEEEF0`). The Dark and Light tables stay
> as the base each one starts from.

**Project Hub (D-300):** a fixed 920 x 600 window drawn to `docs/design/mockups/hub/`, with its own `HubColors`
tokens (dark and light sets) in `editor/app/Theme.cpp`.
Every Hub corner is 3 px at most (D-303), and a splash with the owner's artwork, 644 x 420, shows a start that takes over 0.3 s (D-303, D-306, D-434): the step at the bottom left, across from the version, and a 2px line in the accent under both. A project that takes long to open shows the same picture (D-436): filling the Hub's window, or as a 644 x 420 card in the middle of the editor's. Hub buttons are 28 px with white text on #9184EE, fields 30 px (D-308) with 8 px padding, and a
1 px violet line runs around the window (D-305). Hub search boxes are fully rounded, with a ⌘K keycap (D-307).

### Dark theme (default)

| Token | Hex | Use |
|---|---|---|
| `bg.window` | `#0B0B0E` | Window background, gaps between panels, title bar |
| `bg.panel` | `#141417` | Panel (card) body |
| `bg.statusbar` | `#1E1E23` | Status bar (bottom), with a 1px `border.panel` hairline on top |
| `bg.tabstrip` | `#111114` | Panel header / tab strip |
| `bg.tab.active` | `#1B1B20` | Active tab, raised buttons, secondary buttons |
| `bg.raised` | `#1D1D22` | Asset tiles, script tiles |
| `bg.input` | `#0C0C0F` | Text fields, search, number fields |
| `bg.hover` | `#242429` | Row/button hover, key-cap badges |
| `bg.selected` | `#2C2C33` | Selected row/tile fill (neutral; Dark Gray `#3E3E48`, Light `#DCDCE3`) |
| `bg.badge` | `#34343C` | Neutral badges (e.g. PREFAB) |
| `border.panel` | `#24242A` | Panel outline, internal dividers |
| `border.control` | `#2B2B32` | Inputs, buttons, chips |
| `border.dashed` | `#4A4A55` | "Add Component" dashed button |
| `text.primary` | `#E8E8EC` | Main text |
| `text.secondary` | `#C4C4CC` | Labels, menu items |
| `text.muted` | `#9C9CA8` | Placeholders, hints, inactive tabs |
| `text.faint` | `#8A8A96` | Counts, timestamps, captions |
| `icon.default` | `#B5B5BE` | Neutral icons |
| `icon.grip` | `#80808C` | Six-dot drag handle |

### Light theme

| Token | Hex |
|---|---|
| `bg.window` | `#E9E9EC` |
| `bg.panel` | `#FAFAFB` |
| `bg.statusbar` | `#DCDCE1` |
| `bg.tabstrip` | `#EFEFF2` |
| `bg.tab.active` | `#FFFFFF` |
| `bg.raised` | `#F1F1F4` |
| `bg.input` | `#FFFFFF` |
| `bg.hover` | `#E6E6EB` |
| `bg.selected` | `#ECEAFB` (text on it: `#17171B`) |
| `bg.badge` | `#E6E6EB` |
| `border.panel` | `#E2E2E7` |
| `border.control` | `#DCDCE2` |
| `border.dashed` | `#A8A8B4` |
| `text.primary` | `#17171B` |
| `text.secondary` | `#3F3F4A` |
| `text.muted` | `#5E5E6A` |
| `text.faint` | `#6E6E7A` |
| `icon.default` | `#4A4A55` |
| `button.strong` | `#1F1F24` with white text (where dark uses a neutral filled button) |

### Dark Gray theme

Charcoal surfaces a step lighter than Dark (Preferences > Appearance, D-040). Tokens not listed are Dark's.

| Token | Hex |
|---|---|
| `bg.window` | `#1C1C1F` |
| `bg.panel` | `#252529` |
| `bg.statusbar` | `#2C2C31` |
| `bg.tabstrip` | `#212125` |
| `bg.tab.active` | `#2D2D32` |
| `bg.raised` | `#2F2F35` |
| `bg.input` | `#1A1A1D` |
| `bg.hover` | `#36363D` |
| `bg.selected` | `#3A3354` |
| `bg.badge` | `#434350` |
| `section.header` / `.hover` / `.line` / `.body` / `.part` | `#3B3B42` / `#43434B` / `#19191C` / `#2A2A2F` / `#323238` (light `#CDCDD3` / `#C5C5CC` / `#AEAEB7` / `#E8E8EB` / `#DADADF`) |
| `slider.fill` / `.track` / `.handle` | `#9E9EAA` / `#46464F` / `#D6D6DD` (light `#6E6E7A` / `#BDBDC5` / `#4A4A55`) |
| `border.panel` | `#34343B` |
| `border.control` | `#3D3D45` |
| `border.dashed` | `#5C5C68` |
| `text.primary` | `#EDEDF0` |
| `text.secondary` | `#CBCBD3` |
| `text.muted` | `#A6A6B2` |
| `text.faint` | `#92929E` |
| `icon.default` | `#BEBEC7` |
| `button` / `button.hover` / `button.border` | `#54545D` / `#62626C` / `#1F1F23` (light gray `#C8C8D0` / `#BCBCC5` / `#A9A9B3`) |
| `check.fill` / `check.border` / `check.mark` | `#232327` / `#111113` / `#FFFFFF` (light gray `#F6F6F8` / `#8A8A96` / `#17171B`) |
| `icon.grip` | `#8C8C98` |
| `button.strong` | `#2D2D32` |
| status warning row / play banner / play chrome | `#3A321E` / `#46351A` / `#2A241B` |
| `shadow` | black at .5 |

### Accent presets

**Neutral** is the default (D-083): no color in selection, outlines, checkboxes, folders or icons. `accent`
is `#6E6E7A` (Dark Gray `#7A7A86`, Light `#55555F`), `accent.text` `#E8E8EC` / `#EDEDF0` / `#17171B` (icons
and text drawn in the accent use it), folder and C# icons are grays, and white sits on accent fills.
Preferences > Appearance also offers Violet `#9184EE`, Blue `#3B82F6`, Teal `#14A38B` and Orange `#E8772E`; for
those, `accent.text` is the accent mixed 35% toward white (dark themes) or 25% toward black (light),
`bg.selected` is `bg.panel` mixed 20% (dark) / 10% (light) toward the accent, and folder icons take the accent.
**Brand violet, sparingly (D-086):** `brand` `#9184EE` (light `#7A6CE0`; the chosen accent when it isn't
Neutral) is used only for: the logo (a picture in its own violets, the same on every theme: `editor/assets/branding/`, D-232), the active tab, meaning the focused panel group's (the
viewport's when nothing is focused): a 2px line along its bottom and its title, not its icon (D-090), the edge of a selected row (D-321), the 3D | 2D underline, the chosen one of a row of buttons, the outline of the number field
being edited, the highlighted menu row (D-315), a slider under the mouse (D-317), the button of the top bar's Play group that's on, Assist's sparkle, and the
Hub's profile circle. A selected row's background, hover, buttons and icons stay neutral.
Inspector field labels use X `#FF6B6B`, Y `#5BE37D`, Z `#5AA9FF` (light: `#C2362F`, `#2FAE55`, `#2F7FD6`).

### Icon colors: one per kind of object (D-322)

The same color wherever the kind shows: Hierarchy, Inspector headers, Assets, FileSystem, Scene view icons, command palette.
From `ObjectKinds.h` (`kindColor`); never picked in a panel. None is near the brand violet, which says where you are.

| Token | Dark gray | Light gray | Objects and components | Assets |
|---|---|---|---|---|
| `kind.camera` | `#5AA9FF` | `#1F66C4` | Cameras, Camera Follow 2D | |
| `kind.light` | `#FFC24B` | `#A66A00` | Lights, sky and fog, global illumination, shadow casters | Skies |
| `kind.sprite` | `#45CFDE` | `#0B7C8E` | Sprites, Sprite Skin | Textures |
| `kind.tilemap` | `#3DDC97` | `#17804F` | Tilemaps, terrains | |
| `kind.mesh` | `#F29A63` | `#B4521A` | 3D objects | Models, materials |
| `kind.effect` | `#BFD857` | `#5F7A0E` | Particles, water, fluid | |
| `kind.audio` | `#FF8FC0` | `#BE3478` | Audio Source and Listener | Sounds |
| `kind.ui` | `#DB93EE` | `#9636B4` | Canvas and UI elements (neutral in UI Elements, where all are) | UI documents, fonts |

Everything else is `icon.default`: empty objects, folders, physics, scenes and prefabs (`accent.text`). A part of a prefab
instance has a white dot at its icon's corner, so its icon keeps its kind's color. Script tiles: C# neutral gray,
Lua `#8FB8FF`, C++ `#6FD3A8`. The icon's shape says the same as its color, for color-blind readers.

### Chart colors (the Profiler, mockup 06, D-208)

| Token | Dark, Dark Gray | Light | Use |
|---|---|---|---|
| `chart.game` | `#8FB8FF` | `#3F7AE0` | Game logic |
| `chart.physics` | `#6FD3A8` | `#2A9D6F` | Physics |
| `chart.render` | `#FFC24B` | `#D98A00` | Rendering; GPU time |
| `chart.other` | `#5C5C68` | `#A8A8B4` | The editor itself |

Neighboring pairs stay apart for color-blind readers in this order (bottom to top), so keep it. A chart has a legend, and
its numbers are in a table beside it; its text uses the text tokens, never a chart color.

**Profiler (D-339).** The legend has the shown frame's times. The table is a tree with a thin bar under each row for its part
of the frame; numbers are `font.code`, right-aligned. The frame's number is between two arrows, and Record is a button with a
`statusError` dot while it records.

---

## 3. Typography

| Role | Font | Size / weight |
|---|---|---|
| UI text | Inter | 12.5px / 400 (rows, labels), 600 for titles and active tabs |
| Menus and dropdown lists | Inter | 13px / 400, shortcuts too; 12.5px in the top bar |
| Top bar | Inter | 12.5px / 400; project name 13px / 600 |
| Small captions | Inter | 10.5–11.5px / 500–600 (badges, counts, types) |
| Headings (Hub, dialogs) | Space Grotesk | 20px section · 22–27px page (Preferences: Inter, D-318) · 40px "Welcome back" / 700 |
| Logo wordmark | Space Grotesk | 19px / 700 |
| Numbers, logs, code, key caps | JetBrains Mono | 11–11.5px / 400–500 |
| Paths (the Hub, tooltips, fields; `ui::PathFont`) | The system's monospace: SF Mono (macOS), Cascadia Mono / Code (Windows), DejaVu Sans Mono / Ubuntu Mono (Linux); JetBrains Mono when none is installed (D-310) | 13–13.5px / 400 |

All three fonts are on Google Fonts under the OFL license. Render with HiDPI-aware
font atlases (scale by the display's content scale).

---

## 4. Spacing, size, shape

The editor is compact: sizes below are about 10% smaller than a typical desktop app. Dialogs
have corners of at most 6px; panels, and everything inside either, 2px (D-395), except search boxes (D-312). Menus float over
everything and are rounder: 10px, their rows 5px (D-315).

- Base unit 4px. Common steps: 3, 4, 6, 8, 10, 12, 16, 24.
- **Gap between panels:** 6px. Hovering or dragging the gap shows a 3px rounded bar in its middle, in the
  theme's neutral gray (`text.faint`, `text.muted` while dragging), like VS Code's sash (D-073). Outer window padding: 6px (sides and bottom).
- **Corner radius:** panels 2, as what's inside them (D-395) · dialogs 6 · menus 10, their highlight 5 (D-315) · tooltips 3 · everything inside them 2: tabs (top corners, D-069), buttons,
  inputs, chips and key caps, cards, viewport chips, switches, checkboxes, progress bars and hover
  backgrounds (D-312) · search boxes stay fully rounded pills.
- **Heights:** top bar 40px (28px controls) · status bar 30px · panel header 24px ·
  tab 24px · tree/list row 26px · inspector section header 22px (D-317) · inputs 27px · search and command fields,
  filter chips 30px · viewport chips 27px · icon buttons 26px.
- **Other sizes:** checkbox 14px (13px in the Inspector) · avatar 24px · logo mark 18px (28px in the Hub) · asset tile 84px · drag grip 11px ·
  tree indent 16px · top bar: Play 66px wide, 3D|2D segments 36px, search 240px (168px compact), window
  buttons 46 × 40px.
- **Borders:** 1px everywhere. A selected row has no outline, but a 3px edge (section 6); a selected asset tile a 2px line.
- **Icons:** 14px in rows and toolbars; line icons 1.8–2px stroke, or small filled glyphs for object types. Folders are
  solid everywhere, closed and open (`ui::drawIcon`, D-325).
- **Shadows:** only on floating things (menus, command palette, dialogs):
  large, soft, dark (`0 30px 80px rgba(0,0,0,.6)` dark / `.22` light). Panels have no shadow.

## 5. Window layout (main editor)

```
┌ Top bar (40px): [●●●|logo menus] Ayana  Project / Scene ▾          [▶|❚❚|▶|]          [search][AI][history] [Layout ▾] [– □ ×] ┐
│ ┌Hierarchy┐ ┌Scene · Game · Animation · + ────────────┐ ┌Inspector · History┐ │
│ │         │ │                                          │ │                   │ │
│ │  (full  │ │            viewport                      │ │   (full height)   │ │
│ │ height) │ └──────────────────────────────────────────┘ │                   │ │
│ │         │ ┌FileSystem · Assets · Tile┐ ┌Console · Prof┐ │                   │ │
│ └─────────┘ └──────────────────────────┘ └──────────────┘ └───────────────────┘ │
└ Status bar: ● Ready · Compiling shaders ▬▬ · Git · Memory · Version         ┘
```

Default layout (D-081): Hierarchy 236px and Inspector + History + Assist 314px, both full height; under the
viewport a 216px strip with FileSystem / Assets / Tile Palette (≈ 45%, FileSystem selected) and Console (≈ 55%).

**Only what works is shown (D-091).** The editor has no greyed-out items for features that don't exist, no empty
panels and no buttons that only explain what's coming. Something is greyed out only when it can't be used right
now. Mockups show some controls that aren't built yet; they appear when their feature does.

**Top bar** (mockups `docs/design/mockups/topbar`, "Compact top bar"). One 40px row on `bg.window` with a
1px `border.panel` hairline below it; controls 28px tall, 12.5px text.
- Left: the Ayana logo (21px high, as in the Hub) and the project / scene switcher (`Sandbox` 600 · ` / `
  `text.faint` · `Main.scene` `text.secondary` · chevron).
- Center (centered on the window), Unity-like (D-313): Play, Pause and Step, 36 × 28px each, together on
  `play.group` with one icon color (`play.group.icon`); hover `play.group.hover`. What's on is filled with `brand`
  and its icon is `play.group.on-icon`: Play while playing (its icon is then Stop's square), Pause while paused.
  Pause is dimmed while stopped.
- Right: search (opens the command palette, Cmd/Ctrl K), AI (shows Assist), Undo History (opens the panel in a
  window of its own), and the Layout button (`bg.raised` + `border.control`: icon, the layout's name, chevron).
- The project and Layout menus are the same menus as everywhere else (section 6).
- Not in the bar: Save, Undo and Redo (menus and shortcuts), 2D (the Scene view's toolbar), the panel areas
  (View menu, Cmd/Ctrl 1–3), the OS and graphics API (Preferences > Platforms & SDKs).
- **macOS (A):** the native traffic lights stay, vertically centered in the bar (close button centered
  20px from the left, 20px apart), with the logo 14px after them. The menus live in the system menu bar.
- **Windows / Linux (B):** borderless window; the menus sit inline after the logo with a separator before
  the project switcher; minimize / maximize / close (46 × 40px) sit flush right, close hovers
  `window.close.hover`. Edges resize.
- Empty bar space drags the window; double-click maximizes / zooms.
- **Responsive (C):** below 1200px the scene and layout names hide; below 900px the "A" stands in for the logo.
  If the groups still don't fit (inline menus are wide), the bar steps down further on its own: first the menus
  collapse behind a ☰ button, then the narrow form. The center group moves off the window's center rather than
  overlap.

**Layouts** (the Layout button, View > Layout): Default, 2D, Scripting (the script in the middle, files left, Console below, Assist right; D-433), UI, 2 by 3, Tall, Wide (Alt/Option 1–7),
the user's saved layouts, Save Layout…, Save Layout to File…, Load Layout from File…, Delete Layout and Reset All
Layouts… (both ask first). View > Left / Bottom /
Right Panels (Cmd/Ctrl 1–3) hide and restore the panels around the viewport. The current layout and the
saved layouts persist per user.

**Panel size limits.** Panels can't be resized past these limits; dragging a splitter stops there. The
viewport is never capped, so spare space always goes to it.

| Panel | Minimum (w × h) | Maximum (w × h) |
|---|---|---|
| Hierarchy | 200 × 140 | 520 × unlimited |
| Inspector | 310 × 200 | 600 × unlimited |
| Scene, Game | 360 × 260 | unlimited |
| Assets | 340 × 150 | unlimited × 640 |
| Console | 300 × 150 | unlimited × 640 |
| Assist | 260 × 220 | unlimited |

The window can't shrink below what the panels need, and never below 980 × 560.

---

## 6. Components

**Panel (card).** `bg.panel`, `border.panel`, radius 2, clipped content.

**Panel header / tab strip.** 24px (VS Code-like, D-070), `bg.tabstrip`, bottom border. Left: tabs.
Only the tabs (and the "LIVE" badge in Play mode, right). A panel's own actions (view toggles, refresh, create, ⋮,
lock) are compact icon buttons on its first line, right of its search box or main field, as in Unreal
(D-080). Search boxes are fully rounded pills.

**Tab.** 24px, fills the strip. Title 11.5px, icon 13px. Active: `bg.panel` (the content's own background,
VS Code-like: it runs into the content, D-071), 2px top corners, 1px top/side outline,
`text.primary` 600. The focused group's active tab has a 2px `brand` line along its bottom and a `brand` title;
its icon keeps its own color (D-090). Tabs touch each other and the first starts at the panel's left edge (no gap, D-072).
Content:
type icon (14px) · title · × (18px hit area, `text.muted`, brightens on hover). Inactive tabs: flat,
`text.muted`, icon + title + × (`text.faint`). Every tab shows its ×; there is no grip: the whole tab is the
drag handle (owner's change, D-069). Titles are Inter 600 on every tab, 11.5px; no dividers
between tabs (D-070). Header actions are 20px buttons with 13px icons. Dragging shows docking drop targets.
Tabs never get narrower than their content: when they don't fit, the strip scrolls sideways with the wheel or a trackpad, and
an 18px fade into `bg.tabstrip` shows the side with more. The + stays at the right (D-345).
Right-clicking a tab opens its menu: Open in Its Own Window (or Dock), Close. An undocked panel is a window of its own (D-241): the
same title as a docked tab, no system title bar, square corners.

**Buttons.**
- Primary (one per screen): `accent` fill, white 600 text, radius 2.
- Secondary: `button` fill (`button.hover` under the mouse) + 1px `button.border`: a gray that stands out from the panel,
  a section and a field in both themes (D-319).
- Icon button: 26px square, transparent, `icon.default`; hover `bg.hover`. Beside a field in the Inspector (Copy, Reset,
  Remove, a prefab's actions) it has a secondary button's fill and border.
- A row of buttons for one choice: secondary buttons, the chosen one filled with `brand`.
- Dashed: "Add Component", full width, `button` fill, `border.dashed`.

**Checkboxes (D-319).** A small box, `check.fill` with a 1px `check.border` (`border.dashed` under the mouse), the same on and
off; on, a `check.mark` check in it. Dark gray: a dark box and a white check; light gray: a white box and a dark check.

**Segmented toggle (3D | 2D, Debug | Development | Shipping).** Container
`bg.panel` + border, 3px padding. Selected segment: `bg.selected` with a 2px
`accent` bottom inset line.

**Inputs.** `bg.input`, `border.control`, radius 2, text 8px from the left. Number fields use JetBrains Mono, left-aligned.
Dropdowns (`ui::beginCombo`) are the same field with a 12px chevron. A checkbox in a row takes a field's height.
Search fields have a leading magnifier and optional key-cap hint.

**Tree and list rows (Hierarchy, FileSystem, Assets, History).** 22px in panels, chevron (12px) + type icon + name + optional
trailing count (`text.faint`) or badge. Indent 14px per level. Selected (`ui::rowBackground`):
`bg.selected` with a 3px `brand` edge at its left, white text: "you are here", as the active tab's line (D-321). A selected
asset tile has the line along its bottom, like a tab. Tilemap layers and Preferences' pages are the same rows.

**Inspector.** Header block: active checkbox + name field + copy button;
Tag/Layer dropdowns in one row; prefab strip (`bg.tab.active`, "Open" link,
"Apply" button). Components are collapsible sections with a chevron, enable
checkbox, icon, language badge for scripts (C#, LUA, C++), and a ⋮ menu. Transform
uses colored X/Y/Z labels before each field; a 2D object's has X and Y, and one rotation (D-226). Ends with the dashed "Add Component". Compact, VS Code-like density
(D-076): number fields take a click to type (value selected) and a drag to change it, with a resize or text
cursor, a hover and an active outline, and Tab to the next field (D-084). 22px inputs, 22px section headers (D-317), 12.5px text and 11.5px mono numbers, 13px checkboxes, 4px between rows. Every panel's content
uses this density (D-078, D-079): 22px rows, 14px indents, 68px asset tiles. A texture's import settings show its sprite
frames on the image: thin `gizmoCenter` outlines, the picked one in `uiSelection` with a dot at its pivot (D-210).

**Sprite Slicer** (D-213). A tab beside the Scene view: the sheet on `bg.input`, and a 250px column with the settings.
Frames as in the Inspector; the picked one has the UI Designer's handles and a ring at its pivot. Collision shapes are
`axisY` green, like colliders, or `statusError` when their edges cross. The wheel zooms, the middle or right button pans.
A line over the sheet has what's edited (a switch), the file and the zoom. Squares show where the image is transparent, each
frame has its number in its corner, and the grid to come is drawn before Slice replaces anything (D-340).

**Animator** (D-338). A switch between Graph and Clip, and the file's name. The graph is a canvas on `bg.input` with a dot
grid, parameters at the left and what's selected at the right; when narrow, one of the three at a time. A state is a box with
its name and clip, Start and Any are pills, a transition is a line with an arrow head in its middle. Selected: `accent` edge.
Playing: green edge.

**Code** (D-418, D-433). Its colors are a theme of their own, `CodeTheme.h`'s tokens: what follows names Ayana's. On top a 28px strip, darker than the text (`tabStrip`), with the open files and, at the right, New, Save,
Find and Find in all. The shown file's tab stands on the text with nothing between them, in the text's own `background` and `text` colors, 2px round at the top (`radiusTab`) and square at its foot.
The others lie flat in the strip with a hairline between them, on `tabHover` under the mouse. No icon before the name; a dot while there's something to save. The text and its map are on one surface, `bg.input`,
in JetBrains Mono, 13px (8 to 32) with lines of 1.55 (1 to 3), or the font the user chose, with line numbers in `text.faint` (the cursor's line in `text.secondary`) and an arrow to fold a block under the mouse. Words are colored by
`codeKeyword`, `codeConstant`, `codeType`, `codeFunction`, `codeString`, `codeNumber`, `codeComment` and `codeDirective`; behind them `codeSelection`, `codeFound` and `codeLine`. The foot (D-421)
has buttons in `text.muted`, on `bg.hover` under the mouse: the errors and warnings at the left (their icons in `status.error` and `status.warning` when there are any; each number has room for three digits, so nothing moves), and at the right the line and column,
the indent, how lines end and the language. Each opens the same card at the top of the text, a menu's colors, 480px: a field, and under it at most 12 rows, the chosen one on `codeSelection`, a check at what's
in use. Find is a card of up to 420px that floats at the text's top right, its arrow opens the line that replaces, and the text starts below it.
The map (D-422) is beside the text on `bg.input`, 110px wide (70 to 160), a line in 4px, in the words' colors. The part in view is `text.muted` at 16% (25% under the mouse, 32% while dragged); a mistake is a
5px strip at its edge in `status.error` or `status.warning`.
Help (D-420): the list at the cursor is a menu's card, 520px, of at most 9 rows in the text's font: the name in its color, its type in `text.muted`, the chosen row on `codeSelection`, and
its description under a line. What a call takes is a card above the line, the part being written on `codeSelection`. A mistake has a wave under it and its line number colored,
`status.error` or `status.warning`; its message is a tooltip.

The list of what's in all scripts (D-423) is below the foot, under a line one can drag (`border.panel`; `accent` while it's held), 38% of the panel high at first. A file is its picture, its name in
`text.secondary` and how many places it has; under it, each line has its number in `text.muted` and its text in the mono font, with `codeFound` behind what was found and `codeSelection` behind the chosen one.

Assist in the code (D-424): behind the line with the cursor, when it has a mistake, two small buttons in `bg.raised` with a `border.control` edge: **Fix with AI** after a `brand` sparkle, and **Explain**.
A suggested change is above the text, as a card with an `accent` edge: its title, **Accept** (primary) and **Reject** (secondary) in one line, and under it the difference, up to 10 lines high: what goes on
`status.error` at 14% after a `-`, what comes on `status.ok` at 14% after a `+`, and two lines around them in `text.muted`. The card in Assist shows the same lines without numbers.

**Material Graph** (D-374). A switch between Graph and Code, a Node button, and the file's name. The canvas is the Animator's: `bg.input` with a dot grid.
A node is a 172px box on `bg.panel` with a 26px title row in `button`, a line on top in its first output's color, and 20px rows of pins: inputs left with their
value in mono `text.muted`, outputs right. Pins and wires are colored by how many numbers go along them: `wireNumber`, `wirePair`, `wireColor`, `wireFour`; an input
with nothing on it is a ring. Selected: `brand` edge and full-strength wires; wrong: `status.error` edge. At the right: the preview, 200px, and the selected node's settings.

**Flow** (D-428). The Material Graph's canvas and box. What comes next is an arrow in `wireStep`, the first pin of a step; values are round, by type: `wireBool`, `wireNumber`, `wireText`, `wirePair` for vectors,
`wireColor`, `wireFour` for objects. The line on top is `brand` for an event, `wireStep` for a step, or the value's color. What's chosen in a node, or what it belongs to, is its second line. At the right a switch
between Settings (300px) and Code, which has the Code panel's colors on `bg.input`, with `codeSelection` behind the selected nodes' lines. Problems are a list in `status.error` above the settings.
While a graph is watched (D-429), what just ran has an edge and wires in `statusOk`, as in the Behavior panel, and a value is in a small box with that edge beside its pin. A node the game stops at has a
`statusError` dot on its corner. A node of one's own (D-430) looks like any other; a double click opens what's in it. Its graph has no eye, as it's watched where it's used. The sparkles button asks
Assist for a change (D-431) in a small popup with one field; the answer is a card, with the script's lines.

**Behavior** (D-412). The Material Graph's canvas and box, with one pin at each side of the title row and no rows: 48px tall, its settings as the second
line, or its own line when a note is the title. What a step holds is one column (216px) to its right, from the top down in the order it's done; it lays
itself out. The line on top is the kind of step: `wireFour` order, `wirePair` how it ends, `wireColor` checks, `wireNumber` actions. Where a dragged step would go is
a 3px `brand` line. In Play what runs has a `status.ok` edge and wire. At the right: the selected step's settings, or the values.

**Timeline** (D-224). In the Animator panel, beside the clip's preview, with the settings below: an 18px ruler, 40px blocks
with their picture at the left, and a 20px row of events as `statusWarning` diamonds with their names, on `bg.input`. The
playhead is `textPrimary`; a picked block or event is `uiSelection`. The onion skin's button is in the preview's corner; the
pictures before and after are tinted `onionBefore` (red) and `onionAfter` (green), pale and see-through, in every theme (D-225).

**Asset tile.** 84px thumbnail (radius 2, `border.control`), name below and nothing else (D-325): its
picture says what it is, and the tooltip has the path, size and details. Selected: `bg.selected` + 2px accent outline. Scripts
without a thumbnail show the language glyph large in its color.

**Console (compact, D-075).** One 24px row of filter pills for errors / warnings / info (a 12px colored icon
and the count in 11px; the label is the tooltip; dimmed when hidden) + a "Clear" text pill. Rows 17px, touching:
12px icon · level (colored) · message · timestamp (right, `text.faint`), mono 11.5px. Warnings tint the message
amber. A message repeated back to back is one row, with its count in a `bg.badge` pill before the time (D-098); the
filter pills count every repeat. Bottom: the command line on the panel's own background, VS Code-like: a hairline above it, a "›" and a
mono input "Run Lua or a console command…".

**Viewport toolbar (D-074, Unreal-like).** One row of 24px pills (`bg.window` at 85%, `border.control`, fully
rounded) across the top. Left: ☰ view options (2D: pixels per unit, pixel-perfect, zoom; 3D: camera speed;
Frame Selected) · Projection ▾ (Perspective; the flat views Top, Bottom, Front, Back, Right and Left; 2D, D-265) · Lit ▾ (3D) · Show ▾
(Grid, Pixel Grid, Rulers, All Colliders, off at first (D-393); overlays: Stats, Cell Coordinates; View > Show also has Colliders in Game View, D-135). Right: in 3D a magnet for surface snapping with its menu (D-265), then one snap control per transform (move; in 3D also
rotate and scale): the icon toggles it (on: `bg.selected` with an accent icon and outline), the mono value opens
its steps. Under the toolbar, top-right and only when enabled: the stats and (while a tile tool is active) the
hovered cell, small mono labels; in 3D the ball of axes (D-470), 80px across: a line in the axis
color from the middle to a filled ball with its letter in `axisText`, and a ring, faintly filled, at the other end. Under the mouse the whole
is a disc in `gizmoCenter` at 16%, and the end under it has its letter in `gizmoCenter` (the rings have none otherwise). Under it, two round
30px buttons to drag, in the toolbar's colors: a magnifier and a hand; left out where the view is too low. Left: vertical tool strip: Select, Move, Rotate, Scale,
Rect, and in 3D LOC or WLD, a button for the gizmo's axes (D-254). Under a line, the tools for what's selected (D-324), and none
without any: a tilemap's five tile tools, a collider's or shadow caster's Edit Shape (D-135, D-142), a Sprite Skin's Bones and
Weights, a Scatter's brush. The active tool is filled with `accent`; a second click on one of these puts it away. Edit
Shape's handles look like the Rect tool's: `gizmoCenter` squares (corners larger) outlined in `accent`, filled
with `accent` when hovered or dragged, and a ring in the middle for the offset. On a Shadow Caster 2D's own shape
they use `gizmoShadow` (`#B49CFF`, every theme) instead of `accent`. A polygon's points are `gizmoCenter` circles
(the selected one filled), and the edge under the mouse thickens to show where a double-click adds a point. With
both a collider and a caster of its own, a Collider | Shadow switch sits at the bottom middle, and the hint chip
above it. A Collider 2D polygon is edited the same way in `accent`; one whose edges cross is outlined in `statusError`
(D-212). Shadow casters' outlines are `gizmoShadow`: the selection's always, every caster's with Show > Shadow
Casters or while Edit Shape is active. A selected Water 2D shows its rectangle in `gizmoWater` (`#5CD6E8`, every
theme), its waterline 3 pt thick, and its sides dashed upward as far as its reflection reaches (D-143). An Ellipse
shows its oval, with the rectangle faint around it (D-145). No camera hint (the zoom is in ☰). The frame rate is in the
status bar. **Rulers** (2D, D-220): 20px across the top and 36px down the left, `bg.panel` at 94% with a
`border.control` edge, ticks in `text.faint`, labels in `text.muted` mono 10px, and a `text.primary` line where the mouse
is; the toolbar and tool strip sit inside them. What's selected, with everything under it, has a 2px line around it in
`gizmoSelected` (`#FFA033`, every theme), seen through what's in front (D-471). With the Select tool there's only a 6px dot in the same color, rimmed in
`axisText`, at its origin; in 3D a light or camera has a ring around its icon instead. With the Move tool it shows X/Y/Z arrows in the axis colors around a white center.
In 3D each pair of axes has a square between them for moving along both, in the color of the third axis at 30% with an outline (D-265). With V held, a
small `accent` square with a `gizmoCenter` outline marks the corner that a drag would take.
A selected collider's own lines are 1px, so that both are seen where they meet.
In 3D, colliders are outlined in the same colors as in 2D, and a selected camera shows what it sees in `gizmoCamera` (D-254).
A selected Navigation Mesh lies on the ground in `gizmoWalk` (`#E879F9`, every theme): its walls strong, the lines inside at a third (D-264).
In 2D, a selected Sprite Skin shows its bones as long diamonds in `gizmoBone` (`#F5EFE0`, every theme), the selected bone
in `gizmoWeight` (`#FF6B4A`, every theme); with its Bones or Weights tool on, its mesh's lines in `gizmoMesh` (white at 35%),
and in Weights each point as a dot in `gizmoWeight`, as strong and as large as it follows the selected bone (D-299).
In 2D, a selected Audio Source heard from its place shows its far distance in `gizmoSound` (`#FF9EC7`, every theme) and
its near distance in the same color at half strength (D-209). A selected Camera Follow 2D shows its bounds in `gizmoCamera`
(`#FF9F5A`, every theme) and its dead zone at half strength (D-218). A selected
Parallax 2D that repeats shows where its copies meet, in the same color (D-219). A selected Light 2D shows its radius, and a selected Particle Emitter 2D its spawn area and direction, in
`gizmo.light` (`#FFD166` in every theme: it sits over game art). The Lit pill switches the view between the
scene's lighting (with bloom) and full brightness (D-088).

**Status bar (live, D-085).** 30px, top hairline. Left, divided by 1px lines: the state dot and text (Ready green;
Playing / Simulating with a mm:ss clock, `play.tint`, pulsing; Paused and Waiting for debugger amber); script
reload status; the newest Console message (level icon, truncated, flashes for ~1.5s when new, fades to
`text.muted` after 8s, click opens the Console); the selection ("Player", "3 selected", "35 objects"); and
"● Unsaved" (amber, click saves). A shader line shows only if a pipeline fails. Right: Git, fps, memory,
version. "Reduce motion" stops the pulse and flash.

**Menus, context menus and dropdown lists (D-315).** One look on macOS, Windows and Linux, from `ui::beginPopup` /
`ui::beginCombo`: what's behind is blurred under `HubColors.menuGlass` (opaque `menu` where it can't be), a 1px
`menuBorder`, radius 10, 5px padding, shadow. Rows 24px, Inter 13 in the primary text color, the text 11px into its row;
the shortcut at the right in the same size, secondary, written as the system writes it (⌘D, ⌫; Ctrl+D, Del); submenu "›".
The row under the mouse is filled with `brand`, radius 5, with `onAccent` text. With an icon or a check in a menu, all its
labels start at 28px. Delete and Remove look like any other row: they undo. Separators: 1px `menuLine` in an 11px band, as
wide as the text. Headings: caption size, 600, sentence case. A menu longer than the window has an arrow at the end where
there's more, and scrolls under it. It never leaves the main window (D-320); one from a small window of a panel's own
can, and is then square, like any system window. A menu opens 6px below its button (`ui::openMenu`), or above / from its right edge
where there's more room; a context menu opens at the mouse.

**What context menus have (D-315).** Only what works, in groups, the most used first: Cut to Delete, selection, references,
prefab, create, view. An item that doesn't apply now is disabled, not gone, so the others keep their places. Every
change is one undo step.

**First Steps (D-397).** 264px over the Scene view's bottom right corner, 12px from its edges: `bg.panel`, `border.control`, the radius
of a card. Rows 22px: a check in `status.ok`, or a circle in `accent.text` for the next step, which is semibold with its hint under it.

**Component help (D-396).** A "?" in `text.muted`, `text.primary` under the mouse, left of a component's menu: a tooltip up to 280px wide.

**Inspector sections (D-317).** `componentHeader` … `endSection`: a strip of 22px over the panel's whole width in
`section.header` (`section.header.hover` under the mouse), 1px `section.line` on top; from the left: chevron, icon, switch,
title 12.5 / 600, language badge; ⋮ at the right. A right click on it opens the same menu as ⋮. Below, `section.body`, with 6px
above the first row. A closed one is followed directly by the next. `partHeader` splits a long component: 21px,
`section.part`, chevron and title (a switch when the part can be off).

**What matters first (D-323).** A component starts with the few settings used most. The others are fields marked `Advanced`,
under a `partHeader` "More", closed at first, in their parts; closed, it says at its right how many aren't at their
defaults ("2 changed", caption size, `text.muted`). A component with only a few settings has no More. Preferences >
Appearance > Show every setting opens them all.

**Sliders (D-317).** `ui::slider` with a 58px number box 8px to its right: a 3px track (`slider.fill` up to the handle,
`slider.track` after it) and a round 10px `slider.handle`; under the mouse or dragged, fill and handle are `brand` and the
handle is 12px. Only for a range someone can hit a value in (`isSliderRange`); anything else stays a number box.

**Project Settings (D-344).** As Preferences below: 800 × 560, at least 620 × 340, the pages in a 176px column, the search in
the title. A page starts with its name (`font.ui` + 4, semibold) and a line in `text.muted`; its rows are the Inspector's.

**Preferences (D-318).** `ui::beginFloatingWindow`: `bg.panel`, radius 6, 1px `border.control`, a shadow; 840 × 580, at least
640 × 360. A 40px top with the title (600), a 230px search and a close button, over a 1px line. Pages at the left, 176px:
rows as tall as the Hierarchy's, the shown one on `bg.selected`. At the right the page's name (16.5 / 600), one muted
line about it, then rows of 22px with 4px between: the label, and at 190px its control (fields 220px wide).

**Empty panels (D-314).** `ui::emptyState`, a little above the middle: a 22px `text.faint` icon, a 13.5px / 600 title in
`text.secondary` saying what's missing, one line in `text.muted` saying what to do, and secondary buttons that do it.

**Tile Palette.** The tiles in the tileset picture's rows and columns, scrolling both ways. The chosen tile, or each tile of
the chosen block, has an `accent` outline (D-221). A switch at the top has Tiles (to paint), Terrains and Areas (to set up),
and the painted layer is a list beside it; an area's rules are rows of fields (D-341). The tileset's terrains are pills above
the tiles, each with its first tile. Terrains adds +, a name field and delete to that row, and shows the chosen terrain's parts of each tile in `terrain.mark` (`#FF4FD8` in every theme: it sits over game art) at 55%: thirds of the tile, at least 44px tiles (D-223).

**Command palette.** 620px wide, ~86px from the top, over a dimmed editor.
Search row 50px, filter chips (All, > Commands, @ Scene objects, # Assets, ? Docs),
grouped results (36px rows, 24px icon tile, matched letters bold), active row with a
2px accent left bar. Footer with key hints.

**Dialogs (Build & Platforms).** Radius 6, header 48px with title + close,
footer 58px with actions right-aligned (text → secondary → primary).

**Assist (M3-B1, D-195; was the D-091 mock).** A panel in the Inspector's group. First line: a `brand` sparkle, the
provider in semibold `text.secondary` ("Mock provider", or the model's name), the tooltip saying what is sent where,
Clear and a gear (Preferences > AI). The conversation: the user's words in a `bg.selected` bubble at the right; Assist's replies as plain text
after a `brand` sparkle, growing as they stream; each tool it used as one caption-size line under it (a `text.faint`
search icon, the tool's title in `text.muted`: "Scene hierarchy"); a Proposal as the agents' card below, captioned
"Proposal · Assist" and indented under the reply; the session's own notes ("Stopped.") in caption-size `text.muted`;
a provider error after a `status.error` alert icon in `text.secondary`. Empty: the shared empty state ("What should we build?")
in the upper part and the example requests as plain rows above the composer. While waiting for the
provider or a run tool: three dots, still with Reduce motion. Last, the composer (D-343): one box in `bg.input`, with what's
typed (2 to 6 lines, as many as it needs; Enter sends, Shift+Enter starts a line) and under it, inside the box, where it goes
in caption-size `text.muted` ("Nothing leaves this computer", or "Sends project data to OpenAI") and the send button, which
becomes **Stop** (a square) while a request runs. Its border is `brand` while typing. When the provider can't run yet (no key,
or no consent), the empty state says what's missing in
`text.secondary` with a secondary button that opens the place to fix it ("Open Preferences", "Open Project Settings").

**AI settings (M3-B1, D-197, D-198).** Preferences has an **AI** page (last): the Assist provider (Mock, OpenAI or
Anthropic) and, for a cloud provider, the model and effort as combos, and the key row: a password field ("Paste a key
(sk-...)", or "sk-ant-..." for Anthropic), a secondary **Save**, and a **Remove** link once a key is saved. The row's
description says where the key comes from ("A key is saved in the Keychain", "Using ANTHROPIC_API_KEY from the
environment") and never shows the key. Project Settings > AI adds, below the agents' checkbox and only for a cloud
provider, "Let Assist send this project's data to OpenAI" (or Anthropic) with what is sent in `text.muted`. Progress
updates a model writes between tool calls show in its reply, each as its own paragraph.

**AI agents (Ayana MCP, D-164, D-167).** The first time an agent connects, a 460px dialog "Allow AI Agent": the
heading "<Agent> wants to work in this project" (semibold), what it can read and that changes are cards, in
`text.secondary`, the client's name and version in `text.muted`, then secondary **Deny** (Escape) and primary
**Allow**. While an allowed agent is connected (not during Play), a strip under the top bar like the play banner but
neutral: `bg.raised` with a 1px `border.control`, Assist's `brand` sparkle, "<Agent> is connected. Its changes wait
for you as cards in Assist." in `text.primary`, and a **Disconnect** text button at the right (`text.secondary`,
`text.primary` on hover). An agent's Proposal is the Assist card above, captioned "Proposal · <Agent>" after a
`brand` sparkle, drawn above the conversation; its rows mark additions with a `status.ok` plus, removals
(delete, remove component) with a `status.error` minus, and other changes in `status.info`. A card's head is a strip like a component's in
the Inspector, with how many changes at the right; a waiting one has an `accent` border and two equal buttons. Accept is disabled during
Play (the tooltip says cards wait until Stop); after either button, the line says what happened ("Accepted. Applied as
one undo step, …"). While agents are connected, Assist's first line adds them after the provider
("Mock provider · Connected: Claude Code"). Project Settings has an **AI** page: the checkbox, an explanation in
`text.muted`, "Listening on 127.0.0.1:<port> · N connected" in `status.ok`, and the allowed agents with Forget links.

---

**UI Designer (D-105, mockup 09).** A tab beside Game. Toolbar: **+ Element**, then
lists with an arrow (View, which has everything that's switched; the preview's resolution; the canvas), the zoom group
(minus, percent, plus) and Preview at the right (D-342). Six align buttons float over the canvas's top right corner while
something can be moved. The canvas sits on `bg.window` with a
`border.control` frame. The selection reads like a design tool's (Figma), in `uiSelection` blue: hovering shows a
1px outline on the element under the pointer only (where it's visible: scroll views clip); the selection is a
1.5px outline with eight 7px square handles (`uiHandleFill` white, 1px `uiSelection` border), its size in a
`uiSelection` label under it ("126 × 24", `uiSelectionText`), and the distance guides and their numbers in the
same blue (a number goes past the parent's edge when its guide is too short), plus the anchor as a small blue
diamond.
A status line at the bottom names the selection and its size on the left and the gestures on the right
(`textSecondary`).

**UI workspace (D-113, mockup 09).** With the UI Designer's tab showing, the UI layout: **UI Elements** (the
Hierarchy's rows, each with its kind right-aligned in `textFaint` caption, or "hidden") over **Add Element** (tiles
in three columns: `bg.raised`, `border.control`, radius of a button, a 16px icon over an 11px label, `bg.hover`
under the pointer, `bg.selected` pressed; a muted hint below). Inspector sections for UI drop "UI ", a `bg.badge`
type badge sits by the name, and the anchor popover is a 4×4 grid of 40px cells (`bg.input`; the current one
`bg.selected` with an `accent` border). Navigation arrows use `uiNavArrow`; the Events rows are pickers with an x.

**Font picker (D-104, mockup 10).** A dialog: the project's fonts and the installed ones, each previewed in itself,
with a license note when a font can't be embedded.

## 7. States

- **Hover:** `bg.hover` on rows, icon buttons and inactive tabs.
- **Focus:** 2px accent focus ring on keyboard focus (never on mouse click).
- **Disabled:** 40% opacity, no hover.
- **Play mode:** 2px `play.tint` frame around the window, the top bar
  on `play.chrome`, a floating `play.banner` strip under the top bar ("Playing —
  Edits made now are discarded on Stop." + "Keep selected changes"), the Play
  button becomes "Stop", and LIVE labels in Hierarchy/Inspector (a header label never covers a tab: it shortens
  to "LIVE", then to a dot). Values changed
  during play get an amber outline.
- **Dirty / unsaved:** a dot on the tab title.

---

## 8. Do / Don't

- Keep the chrome neutral: brand violet only for D-086's short list. Don't tint panels or text purple (the active tab's title is on the list).
- Do use the same icon and color for an object type everywhere (Hierarchy, Assets,
  command palette).
- Don't use emoji, gradients on chrome, or glow effects.
- Don't put more than one primary (accent) button in a view.
- Do keep the viewport and game view identical across themes.