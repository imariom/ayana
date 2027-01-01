#pragma once

// Game UI (polish phase 3, D-102): UI elements are scene objects with UI components, under an object with a UI
// Canvas. Layout runs each frame (updateUi) and turns them into screen-space quads the renderer draws over the
// game. Coordinates are canvas units with the origin at the top-left and y down; a canvas unit is one pixel at
// the canvas's resolution.

#include "ayana/ecs/Entity.h"
#include "ayana/math/Math.h"
#include "ayana/reflect/Annotations.h"
#include "ayana/render/Font.h"
#include "ayana/scene/Accessibility.h"

#include <string>
#include <span>
#include <string_view>
#include <vector>

namespace ayana::platform {
class InputState;
}
namespace ayana::render {
struct RenderWorld;
class TextureCache;
class FontCache;
} // namespace ayana::render

namespace ayana::scene {

class Scene;
using EntityId = ecs::Entity;

AYANA_ENUM()
enum class UiScaleMode : u8 {
    ScaleWithScreen, // the canvas's resolution fills the screen (by width, height or between, per Match)
    WholeSteps,      // the same, rounded down to whole steps: crisp pixel art (never below 1)
    ConstantPixels,  // one canvas unit is one screen pixel
};

AYANA_ENUM()
enum class UiRenderMode : u8 {
    Screen, // over the game, scaled to the screen
    World,  // in the scene at the canvas object's place, sorted with the sprites (polish 3.27)
};

// The root of a UI: everything under it with a UI Rect is laid out on the screen.
AYANA_COMPONENT(DisplayName = "UI Canvas", Category = "UI", Icon = "app-window",
                Tooltip = "The screen that UI elements are on. Put every element under an object with one.")
struct UiCanvas {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "The size the UI is designed at, in canvas units")
    math::vec2 resolution{1920.0f, 1080.0f};
    UiScaleMode scaleMode = UiScaleMode::ScaleWithScreen;
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Step = 0.05, Tooltip = "Scale with Screen: 0 follows the width, 1 the height")
    float match = 0.5f;
    AYANA_FIELD(Tooltip = "Canvases with a higher order draw over lower ones")
    i32 order = 0;
    AYANA_FIELD(Advanced, DisplayName = "Inside Bars", Tooltip = "With a 2D camera that has a Resolution: on its picture. Off: on all of the window, over the bars too")
    bool insideBars = true; // D-458
    AYANA_FIELD(Advanced, Tooltip = "Focused for the keyboard and gamepad when the canvas shows (a menu's first button)")
    ecs::Entity firstSelected{};
    AYANA_FIELD(Tooltip = "World: in the scene at this object's place (health bars, signs), sorted with sprites by Order")
    UiRenderMode renderMode = UiRenderMode::Screen;
    AYANA_FIELD(SortingLayer, DisplayName = "Sorting Layer", Tooltip = "World: Project Settings lists the layers, from back to front; empty is Default")
    std::string sortingLayer; // a layer of the project's, by name (D-214)
    AYANA_FIELD(Advanced, Min = 0.01, Tooltip = "World: canvas units per world unit (16 matches 16-pixel art)")
    float pixelsPerUnit = 16.0f;
    AYANA_FIELD(Advanced, Tooltip = "World: lit by the scene's 2D lights, like a sprite (off: always full brightness)")
    bool lit = false;

    AYANA_FIELD(Hidden, Transient)
    bool offeredFocus = false; // its first selected element was focused once

    AYANA_FIELD(Hidden, Transient)
    float scale = 1.0f; // screen pixels per canvas unit, as of the last layout
    AYANA_FIELD(Hidden, Transient)
    math::vec2 area{}; // the canvas's size in canvas units, as of the last layout
};

// Where an element is, relative to its parent's rectangle. Anchors and pivot are fractions of the parent (0, 0 =
// top-left; 1, 1 = bottom-right). With both anchors at one point, `position` is the pivot's offset from it and
// `size` the element's size. When the anchors are apart on an axis, the element stretches with the parent:
// `size` is then how much bigger (or, negative, smaller) than the anchored area it is.
AYANA_COMPONENT(DisplayName = "UI Rect", Category = "UI", Icon = "frame",
                Tooltip = "Where a UI element is and how large. Its anchors tie it to a side, a corner or the whole of its parent.")
struct UiRect {
    math::vec2 position{};
    math::vec2 size{100.0f, 100.0f};
    AYANA_FIELD(Step = 0.01)
    math::vec2 pivot{0.5f, 0.5f};
    AYANA_FIELD(Step = 1, Tooltip = "Degrees around the pivot, counter-clockwise like an object's Rotation Z. What's on the element turns with it")
    float rotation = 0.0f;
    AYANA_FIELD(Step = 0.01, Tooltip = "Shown when no anchor preset matches")
    math::vec2 anchorMin{0.5f, 0.5f};
    AYANA_FIELD(Step = 0.01)
    math::vec2 anchorMax{0.5f, 0.5f};

    AYANA_FIELD(Hidden, Transient)
    math::vec4 rect{}; // where layout put it: x, y, width, height in canvas units
    AYANA_FIELD(Hidden, Transient)
    math::vec4 screenRect{}; // the same in screen pixels
    AYANA_FIELD(Hidden, Transient)
    math::vec4 turned{1.0f, 0.0f, 0.0f, 0.0f}; // how it's turned on the screen, with all it's on: a UiTurn
};

// Layout knows no turns (9.1, D-440): `rect` and `screenRect` are where an element would be without any. This takes a point from there to where
// it's shown, and back: cosine and sine of the turn (screen pixels, y down), then a move.
struct UiTurn {
    math::vec4 v{1.0f, 0.0f, 0.0f, 0.0f};
    bool none() const { return v == math::vec4{1.0f, 0.0f, 0.0f, 0.0f}; }
    math::vec2 shown(math::vec2 p) const { return {p.x * v.x - p.y * v.y + v.z, p.x * v.y + p.y * v.x + v.w}; }
    math::vec2 laidOut(math::vec2 p) const { return {(p.x - v.z) * v.x + (p.y - v.w) * v.y, (p.y - v.w) * v.x - (p.x - v.z) * v.y}; }
    UiTurn then(const UiTurn& outer) const; // this one, inside something that's turned itself
    static UiTurn about(math::vec2 point, float degrees); // counter-clockwise as seen
};
// The box around where `r` is shown, turned as it is (screen pixels: x, y, width, height).
math::vec4 uiShownBounds(math::vec4 r, const UiTurn& turn);
math::vec2 uiShownCenter(const UiRect& r);

// The eye and the lock in the UI Elements panel (D-128) and in the Hierarchy (D-390): how the UI Designer shows an
// element, and the Scene view an object. Editor only: the game, scripts and the player ignore it. Saved with the scene,
// on what has one of them set. (Named for the UI it was made for: scene files say it.)
AYANA_COMPONENT(Hidden, NoScript)
struct UiEditorFlags {
    bool show = false;   // shown in the designer although inactive (a menu the game opens later)
    bool hide = false;   // hidden in the designer, or in the Scene view, although active
    bool locked = false; // not picked with the mouse, moved, resized or edited (its children too)
};

AYANA_ENUM()
enum class UiLayoutMode : u8 { Row, Column, Grid };

AYANA_ENUM()
enum class UiAlign : u8 { Start, Center, End, Stretch };

// Places the element's children (D-106), in Hierarchy order, instead of their anchors: in a row, a column or a
// grid. Inactive children take no room. Children keep their own size, except where Stretch says otherwise.
AYANA_COMPONENT(DisplayName = "UI Layout", Category = "UI", Icon = "columns",
                Tooltip = "Places the elements under this one for you, in a row, a column or a grid.")
struct UiLayout {
    bool enabled = true;
    UiLayoutMode mode = UiLayoutMode::Row;
    AYANA_FIELD(Min = 0, Tooltip = "Between children (Grid: both ways)")
    float spacing = 8.0f;
    AYANA_FIELD(Tooltip = "Inside the edges: left, top, right, bottom")
    math::vec4 padding{};
    AYANA_FIELD(Tooltip = "Along the row or column: Start, Center, End, or Stretch to share the room")
    UiAlign justify = UiAlign::Start;
    AYANA_FIELD(Tooltip = "Across it: Start, Center, End, or Stretch to fill it")
    UiAlign align = UiAlign::Center;
    AYANA_FIELD(Min = 1, Tooltip = "Grid: cells in a row")
    i32 columns = 3;
    AYANA_FIELD(Tooltip = "Grid: every cell's size")
    math::vec2 cellSize{100.0f, 100.0f};
    AYANA_FIELD(Tooltip = "The element takes the size of what it holds (on axes its anchors don't stretch)")
    bool fitContent = false;
};

// A method to call on an object's scripts (D-108): Lua `function name(self, sender)`, C# `public void Name()` or
// `Name(Entity sender)`, C++ `void name()` or `name(Entity)` registered with AYANA_METHOD.
AYANA_STRUCT()
struct UiCall {
    AYANA_FIELD(Tooltip = "Whose scripts; none: this element's")
    ecs::Entity target{};
    std::string method;
};

// What happens to an element that scripts can answer (polish 3.17).
AYANA_ENUM()
enum class UiEventKind : u8 {
    Click,        // pressed and released over it (Enter, Space, the south button)
    Hover,        // the pointer came over it
    Press,        // pressed on it
    Release,      // let go after pressing on it (over it or not)
    Focus,        // the keyboard and gamepad came to it
    ValueChanged, // a toggle, slider or text input's value, changed by the user
    Submit,       // Enter in a text input
};

// One more method to call when something happens to the element (the Inspector's "+ Add event").
AYANA_STRUCT()
struct UiEventHandler {
    UiEventKind kind = UiEventKind::Click;
    UiCall call;
};

// The element's other event handlers (polish 3.17), beside its On Click, On Value Changed and On Submit.
AYANA_COMPONENT(DisplayName = "UI Events", Category = "UI", Icon = "pointer-click",
                Tooltip = "Runs script functions when more happens to the element than a click, such as the mouse entering it.")
struct UiEvents {
    std::vector<UiEventHandler> handlers;
};

// --- The on-screen keyboard (polish 3.26) ---

AYANA_ENUM()
enum class UiKeyAction : u8 {
    Character, // types its Text (capitalised while Shift is on)
    Backspace,
    Space,
    Shift,     // capitals for the next character
    Enter,     // a new line in a multi-line field, else submits
    Done,      // submits and closes the keyboard
};

// A key of an on-screen keyboard: a button that types into the field the keyboard is open for.
AYANA_COMPONENT(DisplayName = "UI Keyboard Key", Category = "UI", Icon = "type",
                Tooltip = "One key of an on-screen keyboard.")
struct UiKeyboardKey {
    UiKeyAction action = UiKeyAction::Character;
    AYANA_FIELD(Tooltip = "Character: what it types (lower case; Shift capitalises letters)")
    std::string text;
};

// An on-screen keyboard (polish 3.26): shown, with its first key focused, when a gamepad starts typing in a text
// input; its keys (UI Keyboard Key) type into that field. Done submits, the gamepad's East button (or Escape)
// cancels; either way it hides and the focus goes back to the field. Create > UI > On-Screen Keyboard makes one.
AYANA_COMPONENT(DisplayName = "UI Keyboard", Category = "UI", Icon = "type",
                Tooltip = "An on-screen keyboard that appears when a gamepad starts typing in a text input.")
struct UiKeyboard {
    bool enabled = true;

    AYANA_FIELD(Hidden, Transient)
    bool open = false;
    AYANA_FIELD(Hidden, Transient)
    ecs::Entity target{}; // the text input it types into
    AYANA_FIELD(Hidden, Transient)
    bool shift = false;
};

// --- Animation (polish 3.25) ---

AYANA_ENUM()
enum class UiTweenProperty : u8 {
    Move,  // From and To: offsets from the element's place, in canvas units
    Scale, // From and To: x and y scale, from its centre
    Fade,  // From Alpha and To Alpha: 0 (invisible) to 1
    Color, // From Color and To Color: a tint on everything it shows
    Rotate, // From Angle and To Angle: degrees around its pivot, over its own Rotation. Clicks follow
};

AYANA_ENUM()
enum class UiEase : u8 { Linear, In, Out, InOut, Back, Bounce, Elastic };

AYANA_ENUM()
enum class UiTweenLoop : u8 { Once, Loop, PingPong };

AYANA_ENUM()
enum class UiTweenStart : u8 {
    OnShow,   // each time the element shows (a menu opening)
    OnEvent,  // on one of its UI events (Trigger)
    ByScript, // ui.play / UI.Play
};

// One animated property of a UI Tween.
AYANA_STRUCT()
struct UiTweenTrack {
    UiTweenProperty property = UiTweenProperty::Move;
    AYANA_FIELD(Tooltip = "Move: an offset in canvas units. Scale: x and y")
    math::vec2 from{0.0f, 40.0f};
    math::vec2 to{0.0f, 0.0f};
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01)
    float fromAlpha = 0.0f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01)
    float toAlpha = 1.0f;
    AYANA_FIELD(Color)
    math::vec4 fromColor{1.0f, 1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Color)
    math::vec4 toColor{1.0f, 1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Step = 1, Tooltip = "Rotate: degrees, counter-clockwise, over the element's own Rotation")
    float fromAngle = 0.0f;
    AYANA_FIELD(Step = 1)
    float toAngle = 0.0f;
    AYANA_FIELD(Min = 0.01, Step = 0.01, Tooltip = "Seconds")
    float duration = 0.3f;
    AYANA_FIELD(Min = 0, Step = 0.01, Tooltip = "Seconds before it starts")
    float delay = 0.0f;
    UiEase ease = UiEase::Out;
    UiTweenLoop loop = UiTweenLoop::Once;

    AYANA_FIELD(Hidden, Transient)
    float time = 0.0f;
    AYANA_FIELD(Hidden, Transient)
    i32 state = 0; // 0 not played (as designed), 1 playing, 2 done (holds its end)
    AYANA_FIELD(Hidden, Transient)
    bool reversed = false; // playing To back to From
};

// Animates an element and everything on it (polish 3.25): moves, scales, turns, fades and tints, drawn over where layout
// put it (clicks still go to that place, turned as it's shown). Before it first plays the element looks as designed; after a Once track
// finishes it holds its end. Plays in the game and in the UI Designer's Preview.
AYANA_COMPONENT(DisplayName = "UI Tween", Category = "UI", Icon = "sparkles",
                Tooltip = "Animates the element: moves, scales, turns, fades or tints it.")
struct UiTween {
    bool enabled = true;
    UiTweenStart start = UiTweenStart::OnShow;
    AYANA_FIELD(Tooltip = "On Event: which of the element's events plays it")
    UiEventKind trigger = UiEventKind::Click;
    std::vector<UiTweenTrack> tracks;

    AYANA_FIELD(Hidden, Transient)
    bool wasShown = false;
};

// What a tween does to its element right now, all tracks together.
struct UiTweenEffect {
    math::vec2 offset{};       // canvas units
    math::vec2 scale{1, 1};
    float angle = 0.0f; // degrees
    float alpha = 1.0f;
    math::vec4 tint{1, 1, 1, 1};
    bool identity() const;
};
UiTweenEffect uiTweenEffect(const UiTween& tween);
float uiEase(UiEase ease, float t);
// Plays every track from its start (`reverse`: from its end back), or stops it (the element as designed).
void uiTweenPlay(UiTween& tween, bool reverse = false);
void uiTweenStop(UiTween& tween);
struct UiEvent;
// Moves the tweens on by `dt` and starts those that show or whose event happened (updateUiInput calls it).
void updateUiTweens(Scene& scene, float dt, const std::vector<UiEvent>& events);

AYANA_ENUM()
enum class UiTransition : u8 {
    Tint,   // the element's image takes the state's color
    Images, // the element's image shows the state's picture (none set: its own)
};

// Something to press (D-107): the mouse, a touch, or (3.8) the keyboard and gamepad. Its look follows its state,
// through the UI Image on the same element.
AYANA_COMPONENT(DisplayName = "UI Button", Category = "UI", Icon = "pointer-click",
                Tooltip = "Something to press with the mouse, a touch, the keyboard or a gamepad.")
struct UiButton {
    AYANA_FIELD(Tooltip = "Off: shown disabled and can't be pressed")
    bool enabled = true;
    UiTransition transition = UiTransition::Tint;
    AYANA_FIELD(Color)
    math::vec4 normalColor{1.0f, 1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Color)
    math::vec4 hoverColor{0.9f, 0.9f, 0.95f, 1.0f};
    AYANA_FIELD(Color)
    math::vec4 pressedColor{0.72f, 0.72f, 0.78f, 1.0f};
    AYANA_FIELD(Color)
    math::vec4 focusedColor{0.95f, 0.95f, 1.0f, 1.0f};
    AYANA_FIELD(Color)
    math::vec4 disabledColor{0.6f, 0.6f, 0.6f, 0.55f};
    AYANA_FIELD(Asset = Texture)
    std::string hoverImage;
    AYANA_FIELD(Asset = Texture)
    std::string pressedImage;
    AYANA_FIELD(Asset = Texture)
    std::string focusedImage;
    AYANA_FIELD(Asset = Texture)
    std::string disabledImage;
    // Per state (polish 3.16, mockup 11): the color the button's texts take (multiplied), its scale (from its
    // centre, with everything on it) and a sound when it enters the state.
    AYANA_FIELD(Color)
    math::vec4 normalText{1.0f, 1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Color)
    math::vec4 hoverText{1.0f, 1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Color)
    math::vec4 pressedText{1.0f, 1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Color)
    math::vec4 focusedText{1.0f, 1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Color)
    math::vec4 disabledText{1.0f, 1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Min = 0.1, Max = 4, Step = 0.01)
    float normalScale = 1.0f;
    AYANA_FIELD(Min = 0.1, Max = 4, Step = 0.01)
    float hoverScale = 1.0f;
    AYANA_FIELD(Min = 0.1, Max = 4, Step = 0.01)
    float pressedScale = 1.0f;
    AYANA_FIELD(Min = 0.1, Max = 4, Step = 0.01)
    float focusedScale = 1.0f;
    AYANA_FIELD(Min = 0.1, Max = 4, Step = 0.01)
    float disabledScale = 1.0f;
    AYANA_FIELD(Min = 0, Step = 0.01, Tooltip = "Seconds a change of scale takes")
    float scaleTime = 0.08f;
    AYANA_FIELD(Asset = Audio)
    std::string hoverSound;
    AYANA_FIELD(Asset = Audio)
    std::string pressedSound;
    AYANA_FIELD(Asset = Audio)
    std::string focusedSound;

    AYANA_FIELD(Tooltip = "Pressing it calls this method on the target's scripts")
    UiCall onClick;

    AYANA_FIELD(Hidden, Transient)
    bool hovered = false;
    AYANA_FIELD(Hidden, Transient)
    bool pressed = false; // pressed on it and not let go yet
    AYANA_FIELD(Hidden, Transient)
    bool focused = false; // the keyboard and gamepad act on it (D-108)
    AYANA_FIELD(Hidden, Transient)
    i32 lastState = 0; // for the sounds: the state last frame
    AYANA_FIELD(Hidden, Transient)
    float scaleNow = 1.0f; // the drawn scale, moving to the state's
    AYANA_FIELD(Hidden, Transient)
    float scaleFrom = 1.0f;
    AYANA_FIELD(Hidden, Transient)
    float scaleTo = 1.0f;
    AYANA_FIELD(Hidden, Transient)
    float scaleT = 1.0f; // 0..1 of the way
};

// Which element the keyboard and gamepad go to from this one (D-108). None: the nearest that way.
AYANA_COMPONENT(DisplayName = "UI Navigation", Category = "UI", Icon = "move",
                Tooltip = "Which element the keyboard and gamepad go to next from this one. Left empty, it's the nearest that way.")
struct UiNavigation {
    ecs::Entity up{};
    ecs::Entity down{};
    ecs::Entity left{};
    ecs::Entity right{};
    AYANA_FIELD(Tooltip = "Never focused by the keyboard or gamepad (the mouse still works)")
    bool skip = false;
    AYANA_FIELD(Tooltip = "Only the neighbours named here: a direction without one goes nowhere (polish 3.20)")
    bool explicitOnly = false;
};

AYANA_ENUM()
enum class UiFillDirection : u8 { LeftToRight, RightToLeft, TopToBottom, BottomToTop };

// A bar that shows a value (D-109). Its Fill element shows the fraction: a Filled image is cut to it, any other
// is shortened to it along the direction (so a Sliced fill keeps its ends).
AYANA_COMPONENT(DisplayName = "UI Progress Bar", Category = "UI", Icon = "gauge",
                Tooltip = "A bar that shows a value, such as health or loading.")
struct UiProgressBar {
    float value = 0.5f;
    float min = 0.0f;
    float max = 1.0f;
    UiFillDirection direction = UiFillDirection::LeftToRight;
    AYANA_FIELD(Tooltip = "The element that shows the value (none: this one)")
    ecs::Entity fill{};
};

// On or off (D-109): a checkbox, or a radio button with a group. Pressing it (a UI Button on the same element)
// flips it. Its Checkmark element shows only while it's on.
AYANA_COMPONENT(DisplayName = "UI Toggle", Category = "UI", Icon = "toggle",
                Tooltip = "Something that's on or off: a checkbox, or one choice of a group. Needs a UI Button on the same element.")
struct UiToggle {
    bool isOn = true;
    AYANA_FIELD(Tooltip = "Shown while on (with what it holds)")
    ecs::Entity checkmark{};
    AYANA_FIELD(Tooltip = "Toggles with the same group are radio buttons: one is on at a time")
    ecs::Entity group{};
    AYANA_FIELD(Tooltip = "Called on the target's scripts when the user changes it")
    UiCall onValueChanged;
};

// A value the user drags or steps (D-109), between Min and Max. The UI Button on the same element takes the
// presses; the arrows along its direction step it while it's focused. Fill shows the value as a Progress Bar's
// does, and Handle is moved to it.
AYANA_COMPONENT(DisplayName = "UI Slider", Category = "UI", Icon = "sliders",
                Tooltip = "A value the player drags between a smallest and a largest. Needs a UI Button on the same element.")
struct UiSlider {
    float value = 0.5f;
    float min = 0.0f;
    float max = 1.0f;
    AYANA_FIELD(Tooltip = "Only whole numbers")
    bool wholeNumbers = false;
    AYANA_FIELD(Min = 0, Tooltip = "How far an arrow key or the D-pad moves it (0: a tenth of the range; 1 with whole numbers)")
    float step = 0.0f;
    UiFillDirection direction = UiFillDirection::LeftToRight;
    ecs::Entity fill{};
    AYANA_FIELD(Tooltip = "Moved to the value along the slider")
    ecs::Entity handle{};
    AYANA_FIELD(Tooltip = "Called on the target's scripts when the user changes it")
    UiCall onValueChanged;
};

// A text input's state at one point, for undo inside the field (polish 3.23).
AYANA_STRUCT()
struct UiTextSnapshot {
    std::string text;
    i32 caret = 0;
    i32 anchor = 0;
};

// A one-line text field (D-111). The UI Button on the same element gives it hover, focus and its look; a click,
// or Enter on it while focused, starts editing. Its Text element (a UI Text) shows the text, the placeholder when
// empty, a caret and the selection, scrolled to keep the caret in view.
AYANA_COMPONENT(DisplayName = "UI Text Input", Category = "UI", Icon = "text-input",
                Tooltip = "A line of text the player can type in. Needs a UI Button on the same element.")
struct UiTextInput {
    std::string text;
    std::string placeholder = "Type here...";
    AYANA_FIELD(Tooltip = "The UI Text that shows it (none: this element's)")
    ecs::Entity textElement{};
    AYANA_FIELD(Min = 0, Tooltip = "Characters at most (0: no limit)")
    i32 maxLength = 0;
    AYANA_FIELD(Tooltip = "Shows dots instead of the characters (one line)")
    bool password = false;
    AYANA_FIELD(Tooltip = "Several lines: Enter adds one, Cmd/Ctrl+Enter submits (polish 3.24)")
    bool multiline = false;
    AYANA_FIELD(Advanced, Color)
    math::vec4 placeholderColor{1.0f, 1.0f, 1.0f, 0.45f};
    AYANA_FIELD(Advanced, Color)
    math::vec4 caretColor{1.0f, 1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Advanced, Color)
    math::vec4 selectionColor{0.45f, 0.5f, 1.0f, 0.45f};
    AYANA_FIELD(Tooltip = "Called on the target's scripts as the user types")
    UiCall onValueChanged;
    AYANA_FIELD(Tooltip = "Called when the user presses Enter")
    UiCall onSubmit;

    AYANA_FIELD(Hidden, Transient)
    bool editing = false;
    AYANA_FIELD(Hidden, Transient)
    i32 caret = 0; // in characters
    AYANA_FIELD(Hidden, Transient)
    i32 anchor = 0; // the selection's other end (== caret: none)
    AYANA_FIELD(Hidden, Transient)
    float scroll = 0.0f; // how far the text is moved left, canvas units
    AYANA_FIELD(Hidden, Transient)
    float blink = 0.0f; // seconds since the caret last moved
    AYANA_FIELD(Hidden, Transient)
    bool clickPending = false; // place the caret at clickX when next drawn (needs the font)
    AYANA_FIELD(Hidden, Transient)
    bool clickExtend = false; // ... moving only the caret (a drag or Shift+click), not the anchor
    AYANA_FIELD(Hidden, Transient)
    float clickX = 0.0f; // screen pixels
    AYANA_FIELD(Hidden, Transient)
    float clickY = 0.0f;
    // Multi-line moves that need the layout, done when the field is next drawn (polish 3.24).
    AYANA_FIELD(Hidden, Transient)
    i32 pendingLines = 0; // Up (-1) and Down (+1)
    AYANA_FIELD(Hidden, Transient)
    i32 pendingEdge = 0; // the line's start (-1) or end (+1): Home and End
    AYANA_FIELD(Hidden, Transient)
    bool pendingExtend = false; // with Shift: the anchor stays
    AYANA_FIELD(Hidden, Transient)
    bool fromRight = false; // the caret's line is read from right to left: Left goes on, Right goes back (D-441)
    AYANA_FIELD(Hidden, Transient)
    float wantX = -1.0f; // the x Up and Down keep to, screen pixels from the field's left (-1: the caret's)
    // Undo inside the field (polish 3.23): the states before each step, and the ones undone.
    AYANA_FIELD(Hidden, Transient)
    std::vector<UiTextSnapshot> undoStack;
    AYANA_FIELD(Hidden, Transient)
    std::vector<UiTextSnapshot> redoStack;
    AYANA_FIELD(Hidden, Transient)
    i32 lastEdit = 0; // 0: none (a new step next), 1 typing, 2 deleting, 3 paste or cut
};

// A window onto bigger content (D-110): its Content element moves inside it, and everything under the scroll
// view is clipped to its rectangle. Scrolled by the wheel, by dragging, by the gamepad's right stick, and to keep
// the keyboard and gamepad focus in view.
AYANA_COMPONENT(DisplayName = "UI Scroll View", Category = "UI", Icon = "scroll",
                Tooltip = "A window onto something larger, which the player scrolls.")
struct UiScrollView {
    AYANA_FIELD(Tooltip = "The element that scrolls (usually a Column that fits its content)")
    ecs::Entity content{};
    bool horizontal = false;
    bool vertical = true;
    AYANA_FIELD(Tooltip = "How far the content is scrolled, in canvas units (0, 0: its top-left showing)")
    math::vec2 scroll{};
    AYANA_FIELD(Min = 0, Tooltip = "Canvas units per wheel notch")
    float wheelSpeed = 60.0f;
    AYANA_FIELD(Tooltip = "Scroll so the element the keyboard or gamepad focuses is in view")
    bool followFocus = true;

    AYANA_FIELD(Hidden, Transient)
    math::vec2 maxScroll{}; // as of the last layout
    AYANA_FIELD(Hidden, Transient)
    bool armed = false; // pressed inside: moving far enough starts a drag
    AYANA_FIELD(Hidden, Transient)
    bool dragging = false;
    AYANA_FIELD(Hidden, Transient)
    math::vec2 dragPointer{};
    AYANA_FIELD(Hidden, Transient)
    math::vec2 dragScroll{};
};

AYANA_ENUM()
enum class UiScrollbarDirection : u8 { Vertical, Horizontal };

// A scrollbar for a scroll view (polish 3.22): this element is the track, its Handle shows how much of the content
// is visible and where. Drag the handle to scroll, or press the track to jump there. Needs a UI Button on the same
// element (Create adds one); it isn't focused by the keyboard or gamepad, which scroll the view themselves.
AYANA_COMPONENT(DisplayName = "UI Scrollbar", Category = "UI", Icon = "scroll",
                Tooltip = "Shows how far a scroll view is scrolled, and scrolls it when dragged. Needs a UI Button on the same element.")
struct UiScrollbar {
    AYANA_FIELD(Tooltip = "The scroll view it scrolls")
    ecs::Entity scrollView{};
    UiScrollbarDirection direction = UiScrollbarDirection::Vertical;
    AYANA_FIELD(Tooltip = "Placed and sized along the track")
    ecs::Entity handle{};
    AYANA_FIELD(Min = 4, Tooltip = "The handle's smallest length, in canvas units")
    float minHandleSize = 24.0f;
    AYANA_FIELD(Tooltip = "Hidden while there's nothing to scroll")
    bool autoHide = true;

    AYANA_FIELD(Hidden, Transient)
    bool dragging = false;
    AYANA_FIELD(Hidden, Transient)
    float grab = 0.0f; // where on the handle it was pressed, screen pixels from its start
};

AYANA_ENUM()
enum class UiImageMode : u8 {
    Simple, // stretched to the rectangle
    Sliced, // 9-slice: the borders keep their size, the middle stretches
    Tiled,  // repeated at its own size
    Filled, // cut to a fraction (progress bars)
};

// An image, or a plain color without one (a panel).
AYANA_COMPONENT(DisplayName = "UI Image", Category = "UI", Icon = "image",
                Tooltip = "Draws a picture, or a plain color without one.")
struct UiImage {
    bool enabled = true;
    AYANA_FIELD(Asset = Texture, DisplayName = "Sprite")
    std::string texture; // none: a plain rectangle of the color
    AYANA_FIELD(Color)
    math::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    AYANA_FIELD(DisplayName = "Draw As")
    UiImageMode mode = UiImageMode::Simple;
    AYANA_FIELD(Tooltip = "Sliced: the border widths in the image's pixels (left, top, right, bottom)")
    math::vec4 border{};
    AYANA_FIELD(Advanced, Min = 0.01, Step = 0.1, Tooltip = "Sliced and Tiled: image pixels per canvas unit is 1 / this")
    float pixelScale = 1.0f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "Filled: how much is shown")
    float fill = 1.0f;
    UiFillDirection fillDirection = UiFillDirection::LeftToRight;
    AYANA_FIELD(Advanced, Tooltip = "A sprite sheet's grid, and the cell shown (counted from the top-left)")
    i32 columns = 1;
    AYANA_FIELD(Advanced)
    i32 rows = 1;
    AYANA_FIELD(Advanced)
    i32 frame = 0;
    AYANA_FIELD(Advanced, Tooltip = "Smooth filtering; off keeps pixel art crisp")
    bool smooth = false;
};

AYANA_ENUM()
enum class UiTextOverflow : u8 {
    Visible,  // drawn past the rectangle
    Clip,     // cut at its edges
    Ellipsis, // shortened to fit, ending in "…"
};

AYANA_COMPONENT(DisplayName = "UI Text", Category = "UI", Icon = "type",
                Tooltip = "Draws text in the UI.")
struct UiText {
    bool enabled = true;
    AYANA_FIELD(Multiline)
    std::string text = "Text";
    AYANA_FIELD(Tooltip = "A localization key (menu.start): it shows the current language's string instead of Text")
    std::string key; // M3-G step 19, D-191
    AYANA_FIELD(Asset = Font, Tooltip = "None: Fonts/Inter-Regular.ttf, or the project's first font")
    std::string font;
    AYANA_FIELD(Min = 1, Max = 1000, Tooltip = "The em size, in canvas units")
    float size = 32.0f;
    AYANA_FIELD(Color)
    math::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    render::TextAlign align = render::TextAlign::Left;
    render::TextVAlign verticalAlign = render::TextVAlign::Top;
    AYANA_FIELD(Tooltip = "Which way it's read. Auto: as its first letter is. In text read from right to left, Align Left begins on the right")
    render::TextDirection direction = render::TextDirection::Auto;
    AYANA_FIELD(Min = 0.1, Step = 0.05)
    float lineSpacing = 1.0f;
    AYANA_FIELD(Step = 0.1, Tooltip = "Canvas units added after each character (negative: tighter)")
    float letterSpacing = 0.0f;
    bool wrap = true;
    AYANA_FIELD(Tooltip = "What happens to text that doesn't fit the rectangle")
    UiTextOverflow overflow = UiTextOverflow::Visible;
    AYANA_FIELD(Tooltip = "Shrinks the size (down to Min Size) until the text fits")
    bool autoFit = false;
    AYANA_FIELD(Min = 1)
    float minSize = 8.0f;
    AYANA_FIELD(Tooltip = "An outline around each character (polish 3.15)")
    bool outline = false;
    AYANA_FIELD(Color)
    math::vec4 outlineColor{0.05f, 0.04f, 0.1f, 1.0f};
    AYANA_FIELD(Min = 0, Step = 0.25, Tooltip = "In canvas units")
    float outlineWidth = 1.0f;
    AYANA_FIELD(Tooltip = "A drop shadow")
    bool shadow = true;
    AYANA_FIELD(Color, Tooltip = "Transparent: none")
    math::vec4 shadowColor{0.0f, 0.0f, 0.0f, 0.0f};
    math::vec2 shadowOffset{2.0f, 2.0f};
    AYANA_FIELD(Tooltip = "Smooth edges; off for pixel fonts at whole sizes")
    bool smooth = true;
};

// Lays out every canvas for a screen of `screen` pixels (writes UiRect::rect and screenRect, UiCanvas::scale) and,
// when `out` is given, adds their quads to out->ui, canvases in order, elements in Hierarchy order. Textures and
// fonts are optional: without them images draw as plain rectangles and text isn't drawn.
// `only`: draw just this canvas (the UI Designer); all are laid out.
// World canvases (polish 3.27) are laid out at their resolution and added to out->sprites, at the canvas object's
// place, instead of out->ui; with `only` (the UI Designer) they're drawn like a screen canvas.
// `forceState` (0..4, the UI Designer's State preview): every button drawn in that state.
void updateUi(Scene& scene, math::vec2 screen, render::RenderWorld* out = nullptr,
              render::TextureCache* textures = nullptr, render::FontCache* fonts = nullptr, EntityId only = EntityId{},
              int forceState = -1);

// Only the world canvases, as sprites (the Scene view): screen canvases aren't laid out or drawn.
void drawWorldUi(Scene& scene, render::RenderWorld& out, render::TextureCache* textures = nullptr,
                 render::FontCache* fonts = nullptr);

// --- Input (D-107) ---

struct UiInput;
// World canvases are hit through the 2D camera whose part of the screen the pointer is in (D-452). `pointer` and `screen` in pixels.
void lookThroughPointer(const Scene& scene, UiInput& input, math::vec2 screen, float density);

// What the player asked for (Accessibility.h), on the game's picture: the captions there are now, over everything, and the color filter. Call it
// last. `seenAs`: the picture as someone with that color vision sees it, for the editor.
void drawAccessibility(render::RenderWorld& out, math::vec2 screen, render::TextureCache* textures, render::FontCache* fonts, ColorVision seenAs = ColorVision::Normal);

// This frame's pointer and keys, in screen pixels like updateUi's. Pressed and released are this frame only.
struct UiInput {
    bool pointerInside = false; // over the game's screen
    math::vec2 pointer{};
    bool down = false, pressed = false, released = false; // the left button, or a touch
    // Navigation (D-108), pressed this frame: arrows or the D-pad and left stick, Tab and Shift+Tab, Enter or Space
    // or the gamepad's south button.
    bool up = false, downKey = false, left = false, right = false, next = false, previous = false, submit = false;
    float wheel = 0.0f;     // notches, positive away from the user (up)
    math::vec2 stick{};     // the gamepad's right stick, for scrolling (D-110)
    float dt = 1.0f / 60.0f;
    // The game's 2D camera, for the pointer over world canvases (polish 3.27): the world point at the screen's
    // centre and screen pixels per world unit; without it world UI isn't hit.
    struct WorldView {
        bool valid = false;
        math::vec2 center{};
        float pixelsPerUnit = 1.0f;
        math::vec2 screen{};
    } world;
    bool cancel = false; // the gamepad's East button: closes an on-screen keyboard (polish 3.26)
    // Editing text (D-111): the text typed, and the editing keys this frame (with key repeat).
    struct Edit {
        std::string typed;
        bool left = false, right = false, home = false, end = false, backspace = false, del = false;
        bool shift = false, word = false; // word: Alt (macOS) or Ctrl elsewhere, moving by words
        bool selectAll = false, copy = false, cut = false, paste = false, enter = false, escape = false;
        bool undo = false, redo = false; // Cmd/Ctrl+Z, Cmd/Ctrl+Shift+Z or Ctrl+Y (polish 3.23)
        // Multi-line (polish 3.24): the arrows up and down, Cmd/Ctrl held (Cmd/Ctrl+Enter submits), Cmd+Up / Down
        // (the text's start and end), and the gamepad's south button (submits).
        bool up = false, down = false, command = false, docStart = false, docEnd = false, padSubmit = false;
        std::string pasteText; // the clipboard, filled by the caller when paste is set
    } edit;
};
struct UiEvent {
    enum class Kind : u8 { Click, ValueChanged, Submit, Hover, Press, Release, Focus };
    Kind kind = Kind::Click;
    EntityId element;
};
struct UiFrame {
    std::vector<UiEvent> events;
    bool pointerOverUi = false; // the pointer is over an element that stops it (an image or a button)
    bool usedPointer = false;   // the UI took this frame's press: the game shouldn't see it
    bool usedKeys = false;      // something has the keyboard focus: the navigation keys are the UI's
    bool usedWheel = false;     // a scroll view took the wheel
    std::vector<std::string> sounds; // buttons' state sounds to play (polish 3.16)
    bool typing = false;        // a text input is being edited: every key and the typed text are the UI's (D-111)
    bool copied = false;        // put `clipboard` on the clipboard
    std::string clipboard;
};
// This frame's navigation from the keyboard and a gamepad. `memory` remembers last frame's gamepad (it reports
// held buttons only).
struct UiPadMemory {
    bool up = false, down = false, left = false, right = false, submit = false, cancel = false;
};
void readUiKeys(const platform::InputState& input, UiPadMemory& memory, UiInput& out);
// Takes the keys a focused UI used away from the game (all of them while typing).
void consumeUiKeys(platform::InputState& input, bool typing = false);
// The methods an event calls: the element's own (On Click, On Value Changed, On Submit) and its UI Events'
// handlers of that kind, in order. Each call's target is resolved (none: the element). (polish 3.17)
struct UiResolvedCall {
    EntityId target;
    std::string method;
};
std::vector<UiResolvedCall> uiCallsFor(const Scene& scene, const UiEvent& event);
UiEventKind uiEventKind(UiEvent::Kind kind);
const char* uiEventName(UiEventKind kind); // "On Click", "On Hover", ...

// Hover, press and click, from the last layout (call updateUi first). A press goes to the topmost element under the
// pointer that has an image or a button; the nearest button from there up the Hierarchy takes it. A click is a
// release over the button that was pressed.
UiFrame updateUiInput(Scene& scene, const UiInput& input);
// Active elements of enabled canvases, in the order they're drawn (the last is on top).
std::vector<EntityId> uiDrawOrder(const Scene& scene);
// A slider's value from a point (screen pixels) on its rectangle, clamped and rounded as it says.
float sliderValueAt(const UiSlider& s, math::vec4 screenRect, math::vec2 point);
// Clamped and rounded as the slider says.
float sliderClamp(const UiSlider& s, float value);
// The screen rectangle `e` is clipped to by the scroll views above it (width < 0: none).
math::vec4 uiClip(const Scene& scene, EntityId e);
// Whether the scroll views above `e` show what's at `point` (screen pixels), turned as they are.
bool uiShownThrough(const Scene& scene, EntityId e, math::vec2 point);
// Whether `e` is hidden by a toggle that's off (it or something above it is the toggle's checkmark).
bool hiddenByToggle(const Scene& scene, EntityId e);
// The state a button shows: 0 normal, 1 hover, 2 pressed, 3 focused, 4 disabled.
int buttonState(const UiButton& b);
// A state's text color, scale and sound (none for normal and disabled).
math::vec4 buttonTextColor(const UiButton& b, int state);
float buttonScale(const UiButton& b, int state);
const std::string& buttonSound(const UiButton& b, int state);
// Where the keyboard and gamepad go from `from` (0 up, 1 down, 2 left, 3 right): its UI Navigation, else the
// nearest selectable that way. None at the edge. (The UI Designer draws these as arrows.)
EntityId uiNavigateFrom(const Scene& scene, EntityId from, int direction);
// Selectable elements (enabled buttons not skipped), in draw order.
std::vector<EntityId> uiSelectables(const Scene& scene);

// Whether a layout on its parent places the element (its anchors and position are then not used).
bool drivenByLayout(const Scene& scene, EntityId e);
// Where a layout puts the children of `container` (rectangle `inner`, its padding not yet taken off): one rectangle
// per entry of `sizes` (the children's own sizes), in canvas units. Also the content's size, for Fit Content.
std::vector<math::vec4> layoutChildren(const UiLayout& layout, math::vec4 container, const std::vector<math::vec2>& sizes);
math::vec2 layoutContentSize(const UiLayout& layout, const std::vector<math::vec2>& sizes);

// The root canvas an element belongs to (itself for one), or no entity.
EntityId canvasOf(const Scene& scene, EntityId e);
// The rectangle an element is laid out in (its parent's, in canvas units, as of the last layout).
math::vec4 parentRect(const Scene& scene, EntityId e);
// Changes the anchors and pivot without moving the element: position and size are worked out again so the
// rectangle stays where it is inside `parent`.
// A turned element whose pivot moved while its rectangle stayed (it was at `pivotWas`, in canvas units) would be shown somewhere else: puts it back.
math::vec2 uiPivotPoint(const UiRect& r, math::vec4 parent);
void uiKeepShown(UiRect& r, math::vec4 parent, math::vec2 pivotWas);
void setAnchors(UiRect& r, math::vec4 parent, math::vec2 anchorMin, math::vec2 anchorMax, math::vec2 pivot);

// The anchor presets the Inspector and the designer offer.
struct AnchorPreset {
    const char* name;
    math::vec2 min, max, pivot;
};
std::span<const AnchorPreset> anchorPresets();
// The preset `r` matches (anchors only), or null.
const AnchorPreset* matchingPreset(const UiRect& r);

// A new UI document (D-104): one root with a UI Canvas, stretched over whatever holds it, so it works on its own
// (a canvas) and inside another document (an element).
Scene makeUiDocument(std::string_view name);
void makeUiRoot(Scene& scene, EntityId root); // gives an object the root's components

// The rectangle an element gets inside its parent's (x, y, width, height). Exposed for tests and the designer.
math::vec4 layoutRect(const UiRect& r, math::vec4 parent);
// Screen pixels per canvas unit.
float canvasScale(const UiCanvas& c, math::vec2 screen);

} // namespace ayana::scene
