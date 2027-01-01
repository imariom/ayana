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
* [Animation](#animation)
* [The on-screen keyboard](#the-on-screen-keyboard)
* [Keyboard and gamepad](#keyboard-and-gamepad)
* [Events: calling your scripts](#events-calling-your-scripts)
* [Changing the UI from scripts](#changing-the-ui-from-scripts)
* [What the game sees](#what-the-game-sees)
* [The UI Designer](#the-ui-designer)
* [The Inspector for UI](#the-inspector-for-ui)
* [UI documents and components (.ui)](#ui-documents-and-components-ui)
* [Fonts](#fonts)
* [Not yet](#not-yet)

## The idea

**UI elements are ordinary scene objects** with UI components. They're in the Hierarchy, the Inspector edits them,
undo works, prefabs and scripts treat them like anything else. An object with a **UI Canvas** is the root of a UI;
everything under it with a **UI Rect** is laid out on the screen each frame and drawn over the game: after the
2D lights, bloom and tonemapping, so the colors you pick are the colors you see.

Make one with **Create > UI** (Canvas, Panel, Image, Text, Button, Toggle, Slider, Progress Bar, Text Input,
Scroll View, Row, Column, Grid) or from the **Add Element** panel in the UI Designer's workspace. An element goes
under the selected UI element, else under the scene's first canvas, else a new canvas.

## Canvases and rectangles

A canvas has a **Resolution**: the size you design at, in canvas units. Coordinates start at the top-left, with
y going down. How the canvas fits the screen is its **Scale Mode**:

| Scale mode | What it does | Use it for |
|---|---|---|
| Scale With Screen | The resolution fills the screen. **Match** chooses between fitting the width (0) and the height (1) when the shape differs | Most games |
| Whole Steps | The same, rounded down to whole steps (never below 1) | Pixel art: Emberwood's UI is 480 × 270, shown 4× at 1080p |
| Constant Pixels | One canvas unit is one screen pixel | Tools and debug overlays |

Canvases draw in **Order** (higher on top). A canvas inside another UI is just an element of it.

### UI in the world

Set a canvas's **Render Mode** to **World** to put it in the scene instead of over the screen: a health bar over
an enemy, a name tag, a sign, a speech bubble. It sits at its object's place (make it a child of the enemy and it
follows), centred there, and its **Resolution** is its size in canvas units; **Pixels Per Unit** says how many
canvas units make one world unit (16 matches 16-pixel art). It's drawn with the sprites, sorted by its **Sorting
Layer** and **Order** like a sprite, and **Lit** makes the scene's 2D lights and night fall on it (off: always full brightness). It
shows in the Scene view as you edit, and the UI Designer shows it flat, like a screen canvas.

Buttons and toggles on a world canvas are clicked through the game camera. World UI isn't a stop for the
keyboard and gamepad, and dragging controls (sliders, scrollbars, text inputs) and scroll views are for screen
canvases. Emberwood's wolves carry their health bars this way.

A **UI Rect** places an element inside its parent's rectangle:

* **Anchors** (min and max) are fractions of the parent: (0, 0) is its top-left, (1, 1) its bottom-right. With both
  anchors at one point, **Position** is the **Pivot**'s offset from that point and **Size** is the element's size.
* With the anchors apart on an axis, the element **stretches** with its parent on that axis, and Size is how much
  bigger (or, negative, smaller) than the anchored area it is. A Size of (-32, 0) with anchors (0, 0) to (1, 1) is
  "fill the parent, 16 units in from the left and right".
* The Inspector's **Anchor** presets (the icon's 4×4 popover, or the list) set the anchors without moving the
  element: **Alt** also moves it there, **Shift** also sets its pivot.

## Elements

| Component | What it shows |
|---|---|
| **UI Image** | A texture, or a plain rectangle of its Color (a panel). **Simple** stretches it; **Sliced** keeps the borders (in image pixels) and stretches the middle, so one small frame image fits any size; **Tiled** repeats it; **Filled** cuts it to a fraction (Fill, Fill Direction). Sprite-sheet cells with Columns, Rows and Frame. Smooth off keeps pixel art crisp |
| **UI Text** | Text in the element's rectangle: font (and the other styles of its family in the project), size (em, in canvas units) with **Auto-fit** (shrinks to fit, down to Min Size), color, alignment both ways, letter and line spacing, wrapping, **Direction** (Auto, or from left or right), **Overflow** (Visible, Clip or Ellipsis "…"), an **Outline** and a **Shadow**. Text is drawn at the screen's real resolution, so it stays sharp at any scale |

An image (or a button) stops the pointer: clicks don't reach the game through it. Text doesn't.

## Rows, columns and grids

A **UI Layout** on an element places its children instead of their anchors, in Hierarchy order: a **Row**, a
**Column** or a **Grid** (Columns per row, every cell Cell Size). **Spacing** goes between children and
**Padding** inside the edges. **Justify** places them along the row or column (Start, Center, End, or Stretch to
share the room) and **Align** across it (Stretch fills it). Inactive children take no room.

**Fit Content** makes the element the size of what it holds, on the axes its anchors don't stretch: a panel that
grows as you add buttons. It works all the way down: a column of rows that fit their content fits them.

## Buttons and the other controls

A **UI Button** makes an element pressable by the mouse, a touch, the keyboard and a gamepad. Each state (Normal,
Hover, Pressed, Focused, Disabled) has a look, by **Tint** (the element's image takes that state's color) or by
**Images** (another picture per state), a **Text color** for the texts on it, a **Scale** (the button grows or
shrinks from its centre, easing over **Scale Time**) and, for Hover, Pressed and Focused, a **Sound** played as it
enters the state. A click is a release over the button that was pressed. **Enabled** off shows it disabled and
ignores it.

The other controls are behaviours on a button, which gives them hover, press, focus and look. Create > UI makes
each one complete:

| Control | What it holds | What the user does |
|---|---|---|
| **UI Toggle** | Is On; a **Checkmark** element shown only while on; an optional **Group** | Click (or Enter) flips it. Toggles with the same Group object are radio buttons: one is on |
| **UI Slider** | Value between Min and Max, Whole Numbers, Step, Direction; a **Fill** and a **Handle** | Drag anywhere on it; while focused, the arrows along it step it (the others still move the focus) |
| **UI Progress Bar** | Value between Min and Max, Direction, a **Fill** | Nothing: scripts set it (health, loading) |
| **UI Text Input** | Text, Placeholder, Max Length, Password; a **Text Element** (a UI Text) | Click or Enter to type; see below |
| **UI Scroll View** | A **Content** element, Horizontal / Vertical, Scroll, Wheel Speed, Follow Focus | Wheel, drag, the right stick |
| **UI Scrollbar** | The **Scroll View** it scrolls, Direction, a **Handle**, Min Handle Size, Auto Hide | Drag the handle; press the track to jump there |

**Fills and handles** show the value without changing those elements: a Filled image is cut to it; any other image
is shortened (so a Sliced bar keeps its rounded ends); the handle is centred on it.

**Text inputs** are one line, or several with **Multiline** on. Editing starts with a click (the caret goes where you click; drag or Shift+click to
select) or Enter on the focused field. Arrows, Home / End, Backspace / Delete, Alt (macOS) or Ctrl for whole words,
Shift to select, Cmd or Ctrl with A, C, X and V. **Cmd/Ctrl+Z** undoes and **Cmd/Ctrl+Shift+Z** (or Ctrl+Y)
redoes, a word at a time: typed letters group into words, and a deletion, a paste or a move of the caret is a step
of its own. Enter submits; Escape, Tab or a click elsewhere ends editing.

**Multi-line text inputs** (Multiline on: notes, chat, a letter to a character): Enter starts a new line, and
**Cmd/Ctrl+Enter** (or the gamepad's south button) submits. Up and Down move between lines, keeping to the same
column; Home and End go to the line's start and end, Cmd+Up and Cmd+Down (Ctrl+Home and Ctrl+End) to the text's.
The text wraps when its UI Text wraps, reads from the top, and scrolls up and down to keep the caret in view; a
selection can span lines, and pasted text keeps its line breaks. Make the field tall enough for a few lines.
(A password field is always one line.)
Passwords show dots and aren't copied. The OS input method (accents, Chinese, Japanese ...) works.

**Scroll views** move their Content (usually a Column with Fit Content: add items and it scrolls further) and clip
everything under them. A drag starts after 8 pixels and then doesn't click the button it started on. Follow Focus
scrolls to keep the keyboard or gamepad focus in view.

**Scrollbars** show how much of a scroll view's content is visible and where: the handle's length is the visible
part, its place the scroll. Drag the handle, or press the track to jump the handle there (and keep dragging).
**Auto Hide** hides the scrollbar while there's nothing to scroll. Scrollbars aren't stops for the keyboard and
gamepad, which scroll the view by the right stick and by following the focus. **Create > UI > Scroll View** comes
with a vertical scrollbar; **Create > UI > Scrollbar** adds one to the selected scroll view (horizontal for a view
that only scrolls sideways). Style the track and handle like any image: a sliced picture, a color, rounded ends.

## Turned elements

A UI Rect's **Rotation** turns an element, and everything on it, around its **Pivot**: degrees, counter-clockwise, like an
object's Rotation Z. In the UI Designer, drag just outside a corner; Shift turns by 15 degrees.

* Buttons, sliders, text inputs and scroll views work turned: the pointer goes to where they're seen.
* Layouts place an element as if it were level, so a turned one can reach over its neighbors.
* From a script it's a field like any other, and can be animated:

| Lua | C# | C++ |
|---|---|---|
| `tween.to(card, "UiRect.rotation", 15, 0.3)` | `Tween.To(card, "UiRect.rotation", 15, 0.3)` | `tween::to(card, "UiRect.rotation", 15.0f, 0.3)` |

## Animation

A **UI Tween** animates an element and everything on it: menus that slide in, prompts that fade, a pulsing
button. Add it with Add Component > UI Tween, then add **tracks**, each one property:

| Track | From / To | Example |
|---|---|---|
| **Move** | an offset from the element's place, in canvas units | from (0, 40) to (0, 0): rises into place |
| **Scale** | x and y, from the element's centre | from (0.9, 0.9) to (1, 1): pops in |
| **Rotate** | From Angle and To Angle, in degrees around its pivot, over its own Rotation | from -10 to 0: swings into place |
| **Fade** | From Alpha and To Alpha, 0 to 1 | from 0 to 1: fades in |
| **Color** | a tint on everything it shows | from white to red: flashes |

Each track has a **Duration** and a **Delay** (seconds), an **Ease** (Linear, In, Out, In-Out, Back for a little
overshoot, Bounce, Elastic) and a **Loop**: Once (it holds its end), Loop, or Ping-Pong (there and back, forever).
Tracks of one tween play together; give them different delays to stagger them.

**When it plays (Start):**

* **On Show:** each time the element (or the menu it's in) shows: a pause menu animates every time it opens.
* **On Event:** on one of the element's events (**Trigger**): a button that bounces when clicked, a card that grows
  on hover.
* **By Script:** when a script says:

| | Lua | C# | C++ |
|---|---|---|---|
| Play from the start | `ui.play(name)` | `UI.Play(name)` | `ui::play(name)` |
| Play backwards (a menu closing) | `ui.reverse(name)` | `UI.Reverse(name)` | `ui::reverse(name)` |
| Stop (as designed again) | `ui.stop(name)` | `UI.Stop(name)` | `ui::stop(name)` |

Before a tween first plays, the element looks exactly as designed, so the designer shows your layout, not an
animation frame. Press **Preview** in the UI Designer to watch it play. Tweens are drawn on top of the layout:
clicks go to where the element really is, turned as it's shown, and the scene's values never change.

Emberwood's banners, prompts, pause menu and end menu rise and fade in with tweens.

## The on-screen keyboard

A gamepad has no letters, so text inputs need an **on-screen keyboard** when the player uses one. Add one with
**Create > UI > On-Screen Keyboard** (one per UI is enough; put it in your UI document to reuse it): a panel along
the bottom with digits, three rows of letters, Backspace, and Shift, punctuation, Space and Done. It starts hidden.

* When a **gamepad** starts typing in a text input (the south button on a focused field), the keyboard shows with
  its first key focused. The D-pad moves between keys and the south button presses one; Shift capitalises the
  next letter (the keys show capitals while it's on).
* **Done** submits the field (On Submit) and hides the keyboard; the **East** button (or Escape) cancels. Either way
  the focus goes back to the field.
* With a mouse or a keyboard, it never shows.

It's ordinary UI: restyle the keys (sliced images, colors, button states, a font), move them, or remove the ones
you don't need. Each key is a button with a **UI Keyboard Key**: **Character** keys type their Text (letters are
capitalised by Shift), and the others are Backspace, Space, Shift, Enter (a new line in a multi-line field,
otherwise it submits) and Done. The root has the **UI Keyboard** component.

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

An element's events call methods on scripts. In the Inspector's **Events** section, each event is a
**Target · Script.Method** picker listing the methods the scene's scripts have (the element's own first); a name can
also be typed. **+ Add event** adds more:

| Event | When |
|---|---|
| On Click | pressed and released over it, or Enter, Space or the south button while it's focused |
| On Hover | the pointer comes over it |
| On Press / On Release | the mouse or touch goes down on it / lets go afterwards (over it or not) |
| On Focus | the keyboard or gamepad comes to it |
| On Value Changed | a toggle, slider or text input's value, changed by the user (not by a script) |
| On Submit | Enter in a text input |

A call with no target goes to the element itself. Every script on the target that has the method runs it,
whatever its language, with the element as the sender. Events arrive at the start of the next update.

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

## Changing the UI from scripts

UI components are components like any other. Show and hide elements with `active`, and set fields directly:

```lua
self.UiText.text = "Coins: " .. coins
scene.find("Health Bar").UiProgressBar.value = health / max_health
scene.find("Pause Menu").active = true      -- its First Selected gets the focus
```

### The UI helper

Every language has the same shortcuts for finding UI elements by name and changing them. They act on the first
element with that name in the Hierarchy:

| What | Lua | C# | C++ |
|---|---|---|---|
| The element | `ui.find(name)` | `UI.Find(name)` | `ui::find(name)` |
| Set a text (a UI Text or a text input) | `ui.set_text(name, text)` | `UI.SetText(name, text)` | `ui::set_text(name, text)` |
| Read a text | `ui.text(name)` | `UI.GetText(name)` | `ui::text(name)` |
| Show / hide (with what it holds) | `ui.show(name)`, `ui.hide(name)` | `UI.Show(name)`, `UI.Hide(name)` | `ui::show(name)`, `ui::hide(name)` |
| A bar's or slider's value, a toggle (1 or 0) | `ui.value(name)`, `ui.set_value(name, v)` | `UI.Value(name)`, `UI.SetValue(name, v)` | `ui::value(name)`, `ui::set_value(name, v)` |
| A sprite sheet cell of an image | `ui.set_frame(name, n)` | `UI.SetFrame(name, n)` | `ui::set_frame(name, n)` |

The setters return false when there's no such element, so a typo shows up. C# also has typed getters that return
the component or null: `UI.Text`, `UI.Image`, `UI.Button`, `UI.ProgressBar`, `UI.Slider`, `UI.Toggle`,
`UI.TextInput`.

```lua
ui.set_text("Coins", "Coins: " .. coins)
ui.set_value("Health", health / max_health)
if paused then ui.show("Pause Menu") end
```

```csharp
UI.SetText("Quest Text", $"Find the {left} ember shards");
if (UI.Image("Heart 1") is UiImage heart) heart.Frame = health > 0 ? 0 : 1;
```

```cpp
ui::set_text("Coins", "Coins: " + std::to_string(coins));
ui::set_value("Health", health / maxHealth);
```

Each UI element's Inspector ends with **Script access**: these lines for that element, ready to copy.

## What the game sees

The UI runs before scripts each frame and takes what it uses:

* **A press on an image or a button** (and the drag after it) isn't seen by the game, nor is a click on a scroll
  view's content. The wheel over a scroll view is the UI's.
* **While a button has the focus**, the arrows, Tab, Enter, Space and the gamepad are the UI's.
* **While a text input is edited**, every key and the typed text are the UI's: W types a "w", it doesn't walk.

In the editor, the same happens in the Game view during Play.

## The UI Designer

Open a canvas in the **UI Designer** tab (next to Game), or double-click a `.ui` file. The editor switches to the
**UI workspace**: **UI Elements** (the canvases and their elements, each with its kind or "hidden") over
**Add Element** (twelve tiles: click to add under the selection, or drag onto the canvas or the tree) on the left,
the designer in the middle, the Assets panel's **UI view** below, the Inspector on the right. Choosing Scene or
Game brings your layout back; both keep your changes.

The designer shows one canvas at a chosen **resolution** (the canvas's own, 16:9 sizes up to 2560 × 1440, a phone,
portrait, 4:3 and 640 × 360 pixel art), over the game camera's view when the scene has one, with a **safe area**
guide. The toolbar's first chip picks the UI: the scene's canvases and the project's UI documents.

* Click to select (the topmost element under the pointer); **drag** to move and the **handles** to resize, snapping
  to 8 canvas units (**Snap 8** off: free). Alt resizes from the center. The **arrow keys** nudge by 1 unit
  (Shift: 8). Elements dropped from Add Element or the Assets panel land where they're dropped. The selected
  element shows its **distances** to its parent's edges on the sides it's anchored to, in canvas units.
* **State** shows every button in one state (Normal, Hover, Pressed, Focused, Disabled), to judge each look.
* With a button selected, **blue arrows** show where Down and Right go for the keyboard and gamepad.
* **Preview** makes the UI live without Play: click, Tab, type, drag sliders and scroll. Scripts don't run; the
  status line says which method each event would call. Stopping (or Esc) puts back every value it changed.
* Everything is an ordinary edit: undo, the Hierarchy and the Inspector follow.

### The eye, the lock and finding an element

Each row in **UI Elements** has an **eye** and a **lock** on the right. They show when you point at the row, and
stay visible while they change something: a locked element, or an eye that differs from the game.

* **The eye** decides what the designer shows, without changing the game. An element marked "hidden" doesn't
  appear in the game until a script or an event shows it: a pause menu, a banner, a prompt. Click its eye to see
  and edit it on the canvas. The game still starts with it hidden, and its row still says "hidden". Click the eye
  of a visible element to get it out of the way while you work on what's behind it; the game still shows it. Rows
  the designer isn't showing are drawn faint. Preview uses what the eye shows, so you can try a hidden menu's
  buttons. During Play, the designer shows the game as it is.
* **The lock** keeps an element as it is. It can't be picked on the canvas: clicks go through to what's beneath,
  so you can work on a background without grabbing the elements on top of it. It can't be moved, resized, nudged
  or dragged to another place in the tree, and the Inspector shows its properties read-only with an **Unlock**
  button. Locking an element locks everything inside it; their rows show a faint lock.
* Both are saved with the scene, appear in the undo history ("Show in Designer", "Lock UI Element"), and only
  affect the editor.
* **Selecting an element anywhere,** on the canvas, in the Scene view or from a script check, expands its parents
  in UI Elements and the Hierarchy and scrolls its row into view. If you collapse a parent afterwards, it stays
  collapsed.

## The Inspector for UI

A UI element's Inspector has a type badge by its name and short sections (mockups 09 and 11):

* **Rect:** the anchor icon (the preset popover), Position, Size, Pivot; the raw anchors only when no preset fits.
* **Image:** Sprite, **Draw As**, and each mode's settings; a sliced image shows its borders over a thumbnail, and
  **Edit...** opens the 9-slice editor (drag the four borders, or type them).
* **Text:** the text, Font (**Fonts...** beside it opens the picker) and **Style**, Size with Auto-fit, Color, Align and
  Vertical buttons, Wrap with Overflow, Letter and Line spacing; then **Outline** and **Shadow**, each with a switch.
* **Button:** Transition, and tabs for the five states (Tint or Image, Text color, Scale over a time, Sound).
* **Navigation:** Automatic (the nearest each way), Explicit (only the Up, Down, Left and Right neighbours you
  name: a direction without one goes nowhere) or Skip, and **First focus**.
* **Events** and **Script access** (above).

## UI documents and components (.ui)

A UI you reuse can be its own file:

* **A UI document** is a whole UI (a pause menu, a HUD): **Save as UI Document** on a canvas, or **+ UI Document**
  in the Assets panel's UI view. Its root has a UI Canvas and stretches over whatever holds it, so it works as a
  canvas on its own and as an element inside another UI.
* **A UI component** is a group of elements (a button with its label, a health bar, a dialog box): **Save as UI
  Component** on any element. It keeps its place, and the file opens in the designer at its own size.

Both are `.ui` files in `UI/`, shown in the Assets panel's UI view. Drag one onto the designer's canvas or a row of
UI Elements to place it. Copies keep their overrides and follow changes to the file, like prefabs.

## Fonts

New projects get **Inter** (`Assets/Fonts/Inter-Regular.ttf`, SIL Open Font License); a UI Text with no font uses
it, or the project's first font. **Choose Font...** in the Inspector opens the font picker, which can also copy an
installed font into the project when its license allows embedding (it says when it doesn't); **Add Font...** in
the Assets panel's UI view opens it too. Any `.ttf` or `.otf`
in the Assets folder works.

### Text in every script (D-441)

Arabic, Hebrew, Hindi, Thai and the others are written as they should be: letters join, combine and change places, and lines run from right to left where they're read so.

* **Add a font that has the script** to Assets, and that's all. Characters that a text's font lacks come from the project's other fonts, in the order of their paths. The [Noto fonts](https://fonts.google.com/noto) cover nearly every script and are free
  for games (SIL Open Font License: keep its file beside them).
* **Direction** on a UI Text is Auto: each paragraph goes as its first letter is read. Set Right To Left for an Arabic text that begins with a Latin word or a number.
* **Align** follows the reading: Left is where it begins, so Arabic starts at the right edge, and Right is where it ends. Center is the same for all. Elements keep their places: anchor them so that a menu works both ways.
* **Text fields** too: the caret, the arrows, clicks and selections follow the direction, and an accent goes with its letter.
* **Letter** spacing is left out of scripts whose letters join.
* Thai, Lao and Khmer wrap only at spaces, so put a zero-width space (U+200B) where a line may end.

### Emoji in color (D-442)

Copy an emoji font into Assets, such as [Noto Color Emoji](https://fonts.google.com/noto/specimen/Noto+Color+Emoji) (SIL Open Font License), and write emoji in any text. They're found as other missing characters are, keep their colors whatever the text's,
and fade with it. A shadow and an outline follow their shape.

* The font may keep them as shapes (COLR), which stay sharp at any size, or as pictures (CBDT, sbix). SVG fonts aren't read.
* A whole emoji font is 5 to 10 MB. HarfBuzz's `hb-subset` cuts out the ones you use: `hb-subset Noto-COLRv1.ttf --text="🍏🍞" -o Emoji.ttf`.
* A symbol that the text's own font has too, such as ❤, shows in color with U+FE0F after it, which emoji keyboards add.

## Not yet

* Variable-font styles.
