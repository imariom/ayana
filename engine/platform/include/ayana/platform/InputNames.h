#pragma once

// The names scripts, input actions and the headless player use for keys, mouse buttons and gamepad controls
// (M3-G steps 9 and 10, D-181, D-182). Names ignore case.

#include "ayana/platform/Input.h"

#include <optional>
#include <string_view>

namespace ayana::platform {

// "a".."z", "0".."9", "f1".."f12", "space", "page_up", "left_shift", "kp7", ... "shift", "ctrl", "alt" and
// "super" name the left key (input.down checks both sides).
std::optional<Key> keyFromName(std::string_view name);
// "left", "right", "middle", "x1", "x2".
std::optional<MouseButton> mouseButtonFromName(std::string_view name);
// "a", "b", "x", "y" (by position: bottom, right, left, top), "back", "guide", "start", "left_stick", "right_stick",
// "left_shoulder", "right_shoulder", "dpad_up", "dpad_down", "dpad_left", "dpad_right".
std::optional<GamepadButton> padButtonFromName(std::string_view name);
// "left_x", "left_y", "right_x", "right_y", "left_trigger", "right_trigger".
std::optional<GamepadAxis> padAxisFromName(std::string_view name);

// The canonical names (lower case; the left/right modifier names, never "shift"); "" for none.
std::string_view keyName(Key key);
std::string_view mouseButtonName(MouseButton button);
std::string_view padButtonName(GamepadButton button);
std::string_view padAxisName(GamepadAxis axis);

} // namespace ayana::platform
