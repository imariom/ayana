#pragma once

namespace ayana::editor {

// How the Code panel shows a file (TODO 8.9, D-422); kept with the preferences.
struct CodeLook {
    static constexpr float kSmallest = 8.0f, kLargest = 32.0f, kUsual = 13.0f;
    static constexpr int kNarrow = 70, kMedium = 110, kWide = 160;
    float size = kUsual; // of the letters
    bool map = true;     // the whole file, small, beside the text
    bool mapLeft = false;
    int mapWidth = kMedium;
    bool mapBlocks = false;   // plain blocks in place of small letters
    bool mapViewAlways = true; // false: the part in view is marked only under the mouse
};

} // namespace ayana::editor
