#pragma once

#include "ayana/platform/Input.h"

#include <string>

namespace ayana::platform {

enum class EventType : u8 {
    None,
    Quit,                 // application quit requested (Cmd-Q, last window closed)
    WindowCloseRequested, // user clicked the close button
    WindowResized,        // logical size (points) changed: width/height
    WindowPixelSizeChanged, // backbuffer size (pixels) changed: width/height
    WindowScaleChanged,   // display content scale changed
    WindowFocusGained,
    WindowFocusLost,
    KeyDown,
    KeyUp,
    MouseMove,            // x/y position in points, dx/dy relative motion
    MouseButtonDown,
    MouseButtonUp,
    MouseWheel,           // wheelX/wheelY; from two fingers on a trackpad (macOS) also `trackpad`, `began` and dx/dy
    Pinch,                // two fingers on a trackpad, apart or together: `scale`, more than 1 for apart
    GamepadAdded,
    GamepadRemoved,
    GamepadButtonDown,
    GamepadButtonUp,
    GamepadAxisMoved,     // axisValue in [-1, 1] (triggers [0, 1])
    TextInput,            // text typed (UTF-8), while the window's text input is on
    FileDropped,          // a file or folder dropped on the window: its path in `text`
};

// A translated platform event. Only the fields relevant to `type` are set.
struct Event {
    EventType type = EventType::None;
    u32 windowId = 0;

    Key key = Key::Unknown;
    bool repeat = false;
    Modifiers mods;

    MouseButton mouseButton = MouseButton::Left;
    f32 x = 0, y = 0;   // position in points
    f32 dx = 0, dy = 0; // relative motion in points
    f32 wheelX = 0, wheelY = 0;
    bool trackpad = false; // dx/dy: how far the fingers went, in points, to the right and down, whatever the scroll direction is set to
    bool began = false;    // the fingers were just put down
    f32 scale = 1;

    u32 gamepadId = 0;
    GamepadButton gamepadButton = GamepadButton::South;
    GamepadAxis gamepadAxis = GamepadAxis::LeftX;
    f32 axisValue = 0;

    i32 width = 0, height = 0;

    std::string text; // TextInput; FileDropped: the path
};

} // namespace ayana::platform
