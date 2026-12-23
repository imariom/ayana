#pragma once

#include <imgui.h>

#include <array>
#include <map>
#include <string>
#include <string_view>

// Keyboard shortcuts that people can change (D-334). Written as "Mod+Shift+S" (Mod: Cmd on macOS, else Ctrl), and named by
// the command's place in the menus: "File/Save". Only the changed ones are kept, in the preferences.

namespace ayana::editor {

using ShortcutMap = std::map<std::string, std::string>; // command -> keys; "": none

ImGuiKeyChord parseShortcut(std::string_view keys); // ImGuiKey_None for what isn't one
std::string pressedShortcut();                      // the one pressed in this frame, written so; "": none
// Whether it's a key on its own, or with Shift: it has to wait while someone types in a field.
bool isTypingKey(std::string_view keys);

// The Scene view's tools, which aren't in a menu: Select, Move, Rotate, Scale, Rect.
struct ToolShortcut {
    const char* command; // "Scene View/Move"
    const char* keys;    // before it's changed
};
inline constexpr std::array<ToolShortcut, 5> kToolShortcuts{{{"Scene View/Select", "Q"}, {"Scene View/Move", "W"}, {"Scene View/Rotate", "E"},
                                                             {"Scene View/Scale", "R"}, {"Scene View/Rect", "T"}}};

} // namespace ayana::editor
