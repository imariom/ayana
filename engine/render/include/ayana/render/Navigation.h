#pragma once

#include "ayana/core/Types.h"
#include "ayana/platform/InputState.h"

namespace ayana::render {

// Whose mouse buttons move an editor's view (D-470).
//   Ayana:   Alt + left: around the pivot      Middle: slide
//   Blender: Middle: around the pivot          Shift + middle: slide      Ctrl or Cmd + middle: closer and farther
//            Alt + left stands for the middle button, for a trackpad or a mouse without one
//            Two fingers on a trackpad do what the middle button does, with the same Shift, Ctrl and Cmd
// In both the wheel and a pinch come closer, and the right button flies (3D) or slides (2D).
enum class NavigationStyle : u8 { Ayana, Blender };

enum class ViewDrag : u8 { None, Orbit, Pan, Zoom };

// What the middle button, or two fingers, do in Blender's style with the keys that are held.
inline ViewDrag blenderDrag(const platform::InputState& input) {
    using platform::Key;
    const auto held = [&](Key a, Key b) { return input.keyDown(a) || input.keyDown(b); };
    if (held(Key::LeftShift, Key::RightShift)) return ViewDrag::Pan;
    if (held(Key::LeftCtrl, Key::RightCtrl) || held(Key::LeftSuper, Key::RightSuper)) return ViewDrag::Zoom;
    return ViewDrag::Orbit;
}

// The drag that a button pressed this frame starts, and that button.
struct StartedDrag {
    ViewDrag drag = ViewDrag::None;
    platform::MouseButton button = platform::MouseButton::Middle;
};
inline StartedDrag startedDrag(NavigationStyle style, const platform::InputState& input) {
    using platform::Key;
    using platform::MouseButton;
    const auto held = [&](Key a, Key b) { return input.keyDown(a) || input.keyDown(b); };
    const bool middle = input.mousePressed(MouseButton::Middle);
    const bool altLeft = input.mousePressed(MouseButton::Left) && held(Key::LeftAlt, Key::RightAlt);
    if (!middle && !altLeft) return {};
    const MouseButton button = middle ? MouseButton::Middle : MouseButton::Left;
    if (style == NavigationStyle::Ayana) return {middle ? ViewDrag::Pan : ViewDrag::Orbit, button};
    return {blenderDrag(input), button};
}

// How much smaller (below 1) or larger what's shown gets when the mouse is dragged down by this many points: up comes closer.
inline constexpr float kZoomPerPoint = 0.006f;

} // namespace ayana::render
