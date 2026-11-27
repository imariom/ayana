#pragma once

#include <functional>
#include <string>
#include <vector>

namespace ayana::platform {

// Platform-neutral application menu model. On macOS it becomes the native
// menu bar (Platform::setNativeMenuBar); elsewhere the editor draws it.
//
// Shortcuts use "+"-separated tokens: modifiers Mod (Cmd on macOS, Ctrl
// elsewhere), Ctrl, Alt, Shift, then one key: a letter/digit/punctuation,
// F1..F12, Del, Enter, Space. Example: "Mod+Shift+N".
struct MenuItem {
    std::string label;
    std::string shortcut;
    std::function<void()> action;          // null: no action (submenu or placeholder)
    std::function<bool()> enabled;         // null: enabled if it has an action or children
    std::function<bool()> checked;         // null: never checked
    std::vector<MenuItem> children;        // non-empty: submenu
    bool separator = false;

    static MenuItem separatorItem() {
        MenuItem m;
        m.separator = true;
        return m;
    }
    bool isEnabled() const { return enabled ? enabled() : (static_cast<bool>(action) || !children.empty()); }
    bool isChecked() const { return checked && checked(); }
};

struct AppMenuInfo {
    std::string appName = "Ayana";
    std::function<void()> about;       // "About <app>"
    std::function<void()> preferences; // "Settings..." (Cmd+,)
};

} // namespace ayana::platform
