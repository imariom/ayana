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

1. **Neutral first, violet sparingly.** The UI is charcoal/graphite (dark) or
   off-white (light). Brand violet marks only what matters: the Play button, the
   one primary action per screen, selection, checkboxes, progress, folder icons.
2. **Panels are objects.** Every dockable panel is a floating rounded card with a
   draggable tab and a close button, so it is obvious it can be moved or closed.
3. **The viewport is content, not chrome.** The 3D/2D view and game view look the
   same in both themes.
4. **Never surprise the user in Play mode.** While playing, the editor gets a warm
   amber frame and banner (section 7).
5. **Everything has a shortcut** and is reachable from the command palette (Ctrl/Cmd K).

---

## 2. Color tokens

### Dark theme (default)

| Token | Hex | Use |
|---|---|---|
| `bg.window` | `#0B0B0E` | Window background, gaps between panels, title bar |
| `bg.panel` | `#141417` | Panel (card) body |
| `bg.tabstrip` | `#111114` | Panel header / tab strip |
| `bg.tab.active` | `#1B1B20` | Active tab, raised buttons, secondary buttons |
| `bg.raised` | `#1D1D22` | Asset tiles, script tiles |
| `bg.input` | `#0C0C0F` | Text fields, search, number fields |
| `bg.hover` | `#242429` | Row/button hover, key-cap badges |
| `bg.selected` | `#2A2440` | Selected row/tile fill (violet-tinted) |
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

### Shared accents (both themes)

| Token | Hex | Use |
|---|---|---|
| `accent` | `#7C5CFF` | Play, primary button, selection outline (1px), checkboxes, progress bars, folder icons, active tool, avatar |
| `accent.text` | dark `#A996FF` / light `#5B3FD6` | Links ("Open", "All templates →"), the `C#` label |
| `logo.crossbar` | `#C9BBFF` | Light stroke inside the logo |

### Status colors

| Token | Dark | Light |
|---|---|---|
| `status.ok` | `#3DDC97` | `#1F9D63` |
| `status.warning` | `#FFC24B` | `#9A6400` |
| `status.warning.rowbg` | `#2A2412` | `#FFF4DA` |
| `status.error` | `#FF6B6B` | `#C2362F` |
| `status.info` | `#5AA9FF` (text `#8FB8FF`) | `#2F64C4` |
| `play.tint` | `#F4A46A` | `#9A4E12` |
| `play.banner` | `#3A2A12` | `#F3DDB5` |
| `play.chrome` | `#17130C` | `#F6E9D2` |

### Axes and gizmos (both themes)

X `#FF5A5A` · Y `#5BE37D` · Z `#4C8DFF` · gizmo center `#FFFFFF`.
Inspector field labels use X `#FF6B6B`, Y `#5BE37D`, Z `#5AA9FF` (light: `#C2362F`, `#2FAE55`, `#2F7FD6`).

### Icon colors (filled, small, consistent meaning)

Camera blue `#5AA9FF` · Light amber `#FFC24B` · Terrain/foliage green `#3DDC97` ·
Folder (assets) violet `#7C5CFF` · Folder (scene group) amber `#E3A64A` ·
Enemy red `#FF6B6B` · Rocks tan `#C9A27A` · Script tiles: C# `#A996FF`,
Lua `#8FB8FF`, C++ `#6FD3A8`.

---

## 3. Typography

| Role | Font | Size / weight |
|---|---|---|
| UI text | Inter | 12.5px / 400 (rows, labels), 600 for titles and active tabs |
| Menus | Inter | 13px / 400 |
| Small captions | Inter | 10.5–11.5px / 500–600 (badges, counts, types) |
| Headings (Hub, dialogs, Preferences) | Space Grotesk | 20px section · 22–27px page · 40px "Welcome back" / 700 |
| Logo wordmark | Space Grotesk | 19px / 700 |
| Numbers, logs, paths, code, key caps | JetBrains Mono | 11–11.5px / 400–500 |

All three fonts are on Google Fonts under the OFL license. Render with HiDPI-aware
font atlases (scale by the display's content scale).

---

## 4. Spacing, size, shape

The editor is compact: sizes below are about 10% smaller than a typical desktop app, and no corner is
rounder than 6px.

- Base unit 4px. Common steps: 3, 4, 6, 8, 10, 12, 16, 24.
- **Gap between panels:** 6px. Outer window padding: 6px (sides and bottom).
- **Corner radius (maximum 6px):** panels 6 · tabs 6 (top corners) · buttons 6 · menus, dialogs and tag
  pills 6 · inputs 5 · chips/key caps 4 · small elements (checkboxes, progress bars, small hover
  backgrounds) 3.
- **Heights:** title bar 46px · toolbar 48px (34px controls) · status bar 30px · panel header 36px ·
  tab 30px · tree/list row 26px · inspector component row 30px · inputs 27px · search and command fields,
  filter chips 30px · viewport chips 27px · icon buttons 26px.
- **Other sizes:** checkbox 16px · avatar 30px · logo mark 22px · asset tile 84px · drag grip 11px ·
  tree indent 16px.
- **Borders:** 1px everywhere; 1px violet inset outline for selection; 2px violet outline for a selected
  asset tile.
- **Icons:** 14px in rows and toolbars; line icons 1.8–2px stroke, or small filled glyphs for object types.
- **Shadows:** only on floating things (menus, command palette, dialogs):
  large, soft, dark (`0 30px 80px rgba(0,0,0,.6)` dark / `.22` light). Panels have no shadow.

## 5. Window layout (main editor)

```
┌ Title bar: logo · menus · centered search (Ctrl K) · project name · avatar ┐
├ Toolbar: Layout ▾ · 3D|2D · [▶ Play] [❚❚] [▶|] · Target ▾ · Build & Run     ┤
│ ┌Hierarchy┐ ┌Scene · Game · Animation · + ────────────┐ ┌Inspector──────┐ │
│ │         │ │                                          │ │               │ │
│ │         │ │            viewport                      │ │  (full height)│ │
│ └─────────┘ └──────────────────────────────────────────┘ │               │ │
│ ┌Assets──────────────────────────┐ ┌Console · Profiler─┐ │               │ │
│ └────────────────────────────────┘ └───────────────────┘ └───────────────┘ │
└ Status bar: ● Ready · Compiling shaders ▬▬ · Git · Memory · Version         ┘
```

Default sizes: Hierarchy 260px · Inspector 320px · bottom dock 240px (Assets ≈ 64%,
Console ≈ 36%). Layout presets: Default, 2D, Animation, Scripting, Profiling.
Layouts persist per user.

**macOS title bar.** On macOS the title bar is integrated, like VS Code: the window's traffic-light
buttons sit at the left of the 46px title row, the menus live in the system menu bar, and the row shows
no logo or menus, only the centered search, project name and avatar. Empty space in the row drags the
window; double-click zooms or minimizes per the system setting. On other platforms the row keeps the
logo and the in-window menus shown above.

**Panel size limits.** Panels can't be resized past these limits; dragging a splitter stops there. The
viewport is never capped, so spare space always goes to it.

| Panel | Minimum (w × h) | Maximum (w × h) |
|---|---|---|
| Hierarchy | 200 × 140 | 520 × unlimited |
| Inspector | 310 × 200 | 600 × unlimited |
| Scene, Game, Animation | 360 × 260 | unlimited |
| Assets | 340 × 150 | unlimited × 640 |
| Console, Profiler | 300 × 150 | unlimited × 640 |

The window can't shrink below what the panels need, and never below 980 × 560.

---

## 6. Components

**Panel (card).** `bg.panel`, `border.panel`, radius 6, clipped content.

**Panel header / tab strip.** 36px, `bg.tabstrip`, bottom border. Left: tabs.
Right: panel actions, in this order: view toggles (grid/list) → ⋮ more → maximize →
× close panel.

**Tab.** 30px, sits on the bottom edge of the strip. Active: `bg.tab.active`,
rounded top corners, subtle 1px top/side highlight, `text.primary` 600. Content:
six-dot grip (11px, `icon.grip`) · type icon (14px) · title · × (18px hit area,
`text.faint`, brightens on hover). Inactive tabs: flat, `text.muted`, icon +
title; show × on hover. Cursor: grab. Dragging shows docking drop targets.

**Buttons.**
- Primary (one per screen): `accent` fill, white 600 text, radius 6.
- Secondary: `bg.panel` or `bg.tab.active` fill + `border.control`.
- Icon button: 26px square, transparent, `icon.default`; hover `bg.hover`.
- Dashed: "Add Component", full width, `border.dashed`.

**Segmented toggle (3D | 2D, Debug | Development | Shipping).** Container
`bg.panel` + border, 3px padding. Selected segment: `bg.selected` with a 2px
`accent` bottom inset line.

**Inputs.** `bg.input`, `border.control`, radius 5. Number fields use JetBrains Mono, left-aligned.
Search fields have a leading magnifier and optional key-cap hint.

**Tree rows (Hierarchy).** 26px, chevron (12px) + type icon + name + optional
trailing count (`text.faint`) or badge. Indent 16px per level. Selected:
`bg.selected` + 1px `accent` inset outline, white text.

**Inspector.** Header block: active checkbox (accent) + name field + copy button;
Tag/Layer dropdowns in one row; prefab strip (`bg.tab.active`, "Open" link,
"Apply" button). Components are collapsible sections with a chevron, enable
checkbox, icon, language badge for scripts (C#, LUA, C++), and a ⋮ menu. Transform
uses colored X/Y/Z labels before each field. Ends with the dashed "Add Component".

**Asset tile.** 84px thumbnail (radius 6, `border.control`), name below, file type in
small caps (`text.faint`). Selected: `bg.selected` + 2px accent outline. Scripts
without a thumbnail show the language glyph large in its color.

**Console.** Filter chips for errors / warnings / info (each with a colored
round/triangle icon and count) + Clear. Rows: icon · level (colored) · message ·
timestamp (right, `text.faint`). Warnings tint the message amber. Bottom: command
input "Run Lua or a console command…".

**Viewport overlays.** Chips: `bg.window` at 85% opacity, `border.control`,
radius 5, 27px. Top-left: Perspective, Lit, Gizmos, Snap. Top-right: stats in mono,
axis gizmo below. Left: vertical tool strip (Select, Move, Rotate, Scale, Rect,
LOC); the active tool is filled with `accent`. Bottom-left: camera hint. The selected object shows a
move gizmo: X/Y/Z arrows in the axis colors around a white center.

**Status bar.** 30px on `bg.window`, top hairline. Left: status dot + text, task
progress bar (180px, accent). Right: Git, memory, version, separated by 1px dividers.

**Menus and context menus.** Floating card, radius 6, 5px padding, shadow.
Rows 26px: label left, shortcut right in mono `text.muted`, submenu "›".
Highlighted row: neutral `bg.hover` (light: `button.strong` with white text).
Separators: 1px hairline with 6px inset.

**Command palette.** 620px wide, ~86px from the top, over a dimmed editor.
Search row 50px, filter chips (All, > Commands, @ Scene objects, # Assets, ? Docs),
grouped results (36px rows, 24px icon tile, matched letters bold), active row with a
2px accent left bar. Footer with key hints.

**Dialogs (Build & Platforms).** Radius 6, header 48px with title + close,
footer 58px with actions right-aligned (text → secondary → primary).

---

## 7. States

- **Hover:** `bg.hover` on rows, icon buttons and inactive tabs.
- **Focus:** 2px accent focus ring on keyboard focus (never on mouse click).
- **Disabled:** 40% opacity, no hover.
- **Play mode:** 2px `play.tint` frame around the window, title bar and toolbar
  on `play.chrome`, a floating `play.banner` strip under the toolbar ("Playing —
  Edits made now are discarded on Stop." + "Keep selected changes"), the Play
  button becomes "Stop", and LIVE labels in Hierarchy/Inspector. Values changed
  during play get an amber outline.
- **Dirty / unsaved:** a dot on the tab title.

---

## 8. Do / Don't

- Do keep violet to the listed uses. Don't tint panels or text purple.
- Do use the same icon and color for an object type everywhere (Hierarchy, Assets,
  command palette).
- Don't use emoji, gradients on chrome, or glow effects.
- Don't put more than one primary (accent) button in a view.
- Do keep the viewport and game view identical across themes.