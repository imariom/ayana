#pragma once

#include "ayana/core/Types.h"
#include "ayana/platform/InputState.h"

namespace ayana::render {

// Whose mouse buttons move an editor's view (D-470).
//   Ayana:   Alt + left: around the pivot      Middle: slide
//   Blender: Middle: around the pivot          Shift + middle: slide      Ctrl or Cmd + middle: closer and farther
//            Alt + left stands for the middle button, for a trackpad or a mouse without one
// In both the wheel comes closer, and the right button flies (3D) or slides (2D).
enum class NavigationStyle : u8 { Ayana, Blender };

enum class ViewDrag : u8 { None, Orbit, Pan, Zoom };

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
    if (held(Key::LeftShift, Key::RightShift)) return {ViewDrag::Pan, button};
    if (held(Key::LeftCtrl, Key::RightCtrl) || held(Key::LeftSuper, Key::RightSuper)) return {ViewDrag::Zoom, button};
    return {ViewDrag::Orbit, button};
}

// How much smaller (below 1) or larger what's shown gets when the mouse is dragged down by this many points: up comes closer.
inline constexpr float kZoomPerPoint = 0.006f;

} // namespace ayana::render
