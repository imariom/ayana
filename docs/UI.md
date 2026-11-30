# Game UI

Menus, HUDs and dialogs for your game: what they're made of, how to build them in the editor, and how scripts
react to them. The decisions behind it are D-102 to D-112 in [DECISIONS.md](DECISIONS.md); the C# reference is in
[api/csharp.md](api/csharp.md#uicanvas). [Emberwood](samples/emberwood.md) uses all of it.

## Contents

* [The idea](#the-idea)
* [Canvases and rectangles](#canvases-and-rectangles)
* [Elements](#elements)
* [Rows, columns and grids](#rows-columns-and-grids)
* [Buttons and the other controls](#buttons-and-the-other-controls)
* [Keyboard and gamepad](#keyboard-and-gamepad)
* [Events: calling your scripts](#events-calling-your-scripts)
* [Changing the UI from scripts](#changing-the-ui-from-scripts)
* [What the game sees](#what-the-game-sees)
* [The UI Designer](#the-ui-designer)
* [UI documents (.ui)](#ui-documents-ui)
* [Fonts](#fonts)
* [Not yet](#not-yet)

## The idea

**UI elements are ordinary scene objects** with UI components. They're in the Hierarchy, the Inspector edits them,
undo works, prefabs and scripts treat them like anything else. An object with a **UI Canvas** is the root of a UI;
everything under it with a **UI Rect** is laid out on the screen each frame and drawn over the game: after the
2D lights, bloom and tonemapping, so the colors you pick are the colors you see.

Make one with **Create > UI** (Canvas, Panel, Image, Text, Button, Toggle, Slider, Progress Bar, Text Input,
Scroll View, Row, Column, Grid) or from the UI Designer's toolbar. An element goes under the selected UI element,
else under the scene's first canvas, else a new canvas.

## Canvases and rectangles

A canvas has a **Resolution**: the size you design at, in canvas units. Coordinates start at the top-left, with
y going down. How the canvas fits the screen is its **Scale Mode**:

| Scale mode | What it does | Use it for |
|---|---|---|
| Scale With Screen | The resolution fills the screen. **Match** chooses between fitting the width (0) and the height (1) when the shape differs | Most games |
| Whole Steps | The same, rounded down to whole steps (never below 1) | Pixel art: Emberwood's UI is 480 × 270, shown 4× at 1080p |
| Constant Pixels | One canvas unit is one screen pixel | Tools and debug overlays |

Canvases draw in **Order** (higher on top). A canvas inside another UI is just an element of it.

A **UI Rect** places an element inside its parent's rectangle:

* **Anchors** (min and max) are fractions of the parent: (0, 0) is its top-left, (1, 1) its bottom-right. With both
  anchors at one point, **Position** is the **Pivot**'s offset from that point and **Size** is the element's size.
* With the anchors apart on an axis, the element **stretches** with its parent on that axis, and Size is how much
  bigger (or, negative, smaller) than the anchored area it is. A Size of (-32, 0) with anchors (0, 0) to (1, 1) is
  "fill the parent, 16 units in from the left and right".
* The Inspector's **Anchor** presets (Top Left ... Stretch All) set anchors and pivot without moving the element.

## Elements

| Component | What it shows |
|---|---|
| **UI Image** | A texture, or a plain rectangle of its Color (a panel). **Simple** stretches it; **Sliced** keeps the borders (in image pixels) and stretches the middle, so one small frame image fits any size; **Tiled** repeats it; **Filled** cuts it to a fraction (Fill, Fill Direction). Sprite-sheet cells with Columns, Rows and Frame. Smooth off keeps pixel art crisp |
| **UI Text** | Text in the element's rectangle: font, size (em, in canvas units), color, alignment both ways, line spacing, wrapping, a drop shadow. Text is drawn at the screen's real resolution, so it stays sharp at any scale |

An image (or a button) stops the pointer: clicks don't reach the game through it. Text doesn't.

## Rows, columns and grids

A **UI Layout** on an element places its children instead of their anchors, in Hierarchy order: a **Row**, a
**Column** or a **Grid** (Columns per row, every cell Cell Size). **Spacing** goes between children and
**Padding** inside the edges. **Justify** places them along the row or column (Start, Center, End, or Stretch to
share the room) and **Align** across it (Stretch fills it). Inactive children take no room.

**Fit Content** makes the element the size of what it holds, on the axes its anchors don't stretch: a panel that
grows as you add buttons. It works all the way down: a column of rows that fit their content fits them.

## Buttons and the other controls

A **UI Button** makes an element pressable by the mouse, a touch, the keyboard and a gamepad. Its look follows its
state (Normal, Hover, Pressed, Focused, Disabled) by **Tint** (the element's image takes that state's color) or by
**Images** (another picture per state). A click is a release over the button that was pressed. **Enabled** off
shows it disabled and ignores it.

The other controls are behaviours on a button, which gives them hover, press, focus and look. Create > UI makes
each one complete:

| Control | What it holds | What the user does |
|---|---|---|
| **UI Toggle** | Is On; a **Checkmark** element shown only while on; an optional **Group** | Click (or Enter) flips it. Toggles with the same Group object are radio buttons: one is on |
| **UI Slider** | Value between Min and Max, Whole Numbers, Step, Direction; a **Fill** and a **Handle** | Drag anywhere on it; while focused, the arrows along it step it (the others still move the focus) |
| **UI Progress Bar** | Value between Min and Max, Direction, a **Fill** | Nothing: scripts set it (health, loading) |
| **UI Text Input** | Text, Placeholder, Max Length, Password; a **Text Element** (a UI Text) | Click or Enter to type; see below |
| **UI Scroll View** | A **Content** element, Horizontal / Vertical, Scroll, Wheel Speed, Follow Focus | Wheel, drag, the right stick |

**Fills and handles** show the value without changing those elements: a Filled image is cut to it; any other image
is shortened (so a Sliced bar keeps its rounded ends); the handle is centred on it.

**Text inputs** are one line. Editing starts with a click (the caret goes where you click; drag or Shift+click to
select) or Enter on the focused field. Arrows, Home / End, Backspace / Delete, Alt (macOS) or Ctrl for whole words,
Shift to select, Cmd or Ctrl with A, C, X and V. Enter submits; Escape, Tab or a click elsewhere ends editing.
Passwords show dots and aren't copied. The OS input method (accents, Chinese, Japanese ...) works.

**Scroll views** move their Content (usually a Column with Fit Content: add items and it scrolls further) and clip
everything under them. A drag starts after 8 pixels and then doesn't click the button it started on. Follow Focus
scrolls to keep the keyboard or gamepad focus in view.

## Keyboard and gamepad

Menus work without a mouse:

* **Focus** comes from the keyboard and gamepad only. Tab, an arrow or the D-pad with nothing focused takes the
  topmost canvas's first button. A canvas's **First Selected** is focused each time the canvas shows: give every
  menu one, and a HUD none (so it never takes the arrow keys from the game).
* **Moving:** the arrows, the D-pad or the left stick go to the nearest button that way. **UI Navigation** on an
  element names its neighbours instead, or **Skip** leaves it out. Tab and Shift+Tab go through all buttons in order.
* **Pressing:** Enter, Space or the gamepad's south button.
* **The mouse ends focus**, so Space in the game can't press a button the mouse used before.

## Events: calling your scripts

**On Click** (buttons), **On Value Changed** (toggles, sliders, text inputs) and **On Submit** (text inputs) name a
**Target** object (none: the element itself) and a **Method**. Every script on the target that has the method runs
it, whatever its language, with the element as the sender. Events arrive at the start of the next update.

```lua
-- Lua: function name(self, sender)
function start_game(self, sender)
    scene.find("Title Screen").active = false
end

function volume_changed(self, sender)
    audio_volume = sender.UiSlider.value      -- read the new value from the sender
end
```

```csharp
// C#: public void Name() or Name(Entity sender)
public void StartGame() => titleScreen.Active = false;
public void NameEntered(Entity sender) => playerName = sender.UiTextInput!.Text;
```

```cpp
// C++: register the method with AYANA_METHOD
struct Menu : ayana::Behaviour {
    void start_game() { /* ... */ }
};
AYANA_BEHAVIOUR(Menu, AYANA_METHOD(Menu, start_game))
```

The method name is written as it is in the script. If no script on the target has it, the Console says so once.
On Value Changed runs when the **user** changes a value, not when a script sets it.

## Changing the UI from scripts

UI components are components like any other. Show and hide elements with `active`, and set fields directly:

```lua
self.UiText.text = "Coins: " .. coins
scene.find("Health Bar").UiProgressBar.value = health / max_health
scene.find("Pause Menu").active = true      -- its First Selected gets the focus
```

```csharp
if (Scene.Find("Heart 1")?.UiImage is UiImage heart) heart.Frame = health > 0 ? 0 : 1;
```

## What the game sees

The UI runs before scripts each frame and takes what it uses:

* **A press on an image or a button** (and the drag after it) isn't seen by the game, nor is a click on a scroll
  view's content. The wheel over a scroll view is the UI's.
* **While a button has the focus**, the arrows, Tab, Enter, Space and the gamepad are the UI's.
* **While a text input is edited**, every key and the typed text are the UI's: W types a "w", it doesn't walk.

In the editor, the same happens in the Game view during Play.

## The UI Designer

Open a canvas in the **UI Designer** tab (next to Game), or double-click a `.ui` file. It shows one canvas at a
chosen **resolution** (the canvas's own, 16:9 sizes up to 2560 × 1440, a phone, portrait, 4:3 and 640 × 360
pixel art), over the game camera's view when the
scene has one, with a **safe area** guide.

* Click to select (the topmost element under the pointer); **drag** to move and the **handles** to resize, snapping
  to 8 canvas units (**Snap 8** off: free). Alt resizes from the center.
* The **arrow keys** nudge by 1 unit (Shift: 8).
* The toolbar adds elements under the selection; when there isn't room for every name, it becomes one **Add** menu.
* Everything is an ordinary edit: undo, the Hierarchy and the Inspector follow.

## UI documents (.ui)

A UI you reuse (a pause menu, a dialog box) can be its own file: **Create Prefab** on a canvas saves
`UI/<name>.ui`, and **New UI Document** in the Assets panel makes an empty one. A `.ui` file is a prefab whose root has a UI Canvas and
stretches over whatever holds it, so it works as a canvas on its own and as an element inside another UI.
Instances keep their overrides and follow changes to the file, like any prefab.

## Fonts

New projects get **Inter** (`Assets/Fonts/Inter-Regular.ttf`, SIL Open Font License); a UI Text with no font uses
it, or the project's first font. **Choose Font...** in the Inspector opens the font picker, which can also copy an
installed font into the project when its license allows embedding (it says when it doesn't). Any `.ttf` or `.otf`
in the Assets folder works.

## Not yet

* Right-to-left and complex scripts, color emoji, variable-font styles.
* Multi-line text inputs, undo inside a field, an on-screen keyboard for gamepads.
* Scrollbars (a Slider driven by a script can stand in).
* UI in the world (health bars over enemies stay sprites), animation and transitions between states.
