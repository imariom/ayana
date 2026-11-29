#pragma once

// The command palette (Cmd/Ctrl K, mockup 03, D-039): one search over menu
// commands, scene objects, assets and docs. Drawn by EditorApp (CommandPalette.cpp).

#include <ayana/core/Types.h>

#include <imgui.h>

#include <functional>
#include <string>
#include <vector>

namespace ayana::editor {

// "Mod+Shift+S" as shown in menus: "⇧⌘S" on macOS, "Ctrl Shift S" elsewhere.
std::string displayShortcut(const std::string& shortcut, bool mac);

struct PaletteEntry {
    enum Group : u8 { Commands, Objects, Assets, Docs };
    Group group = Commands;
    std::string label;
    std::string detail;   // menu, parent path, folder, "Manual"
    std::string shortcut; // display form ("⌘S", "Ctrl S")
    const char* icon = nullptr;
    ImU32 iconColor = 0;
    const char* tileText = nullptr; // a short label instead of an icon ("LUA")
    bool accentTile = false;        // the primary command (Play)
    std::function<void()> run;
    int score = 0;
    std::vector<usize> matched; // positions in `label` to draw bold
};

struct PaletteState {
    bool open = false;
    bool focusInput = false;
    char query[256] = {};
    int filter = 0; // 0 All, 1 Commands, 2 Objects, 3 Assets, 4 Docs
    int active = 0; // index in the visible list
    bool scrollToActive = false;
    std::vector<std::string> recent; // commands run from the palette, newest first
    struct Doc {
        std::string title;
        std::string path;
    };
    std::vector<Doc> docs; // read once
    bool docsLoaded = false;
    float lastHeight = 420.0f; // the card's height last frame (for its shadow)
};

} // namespace ayana::editor
