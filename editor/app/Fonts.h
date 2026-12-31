#pragma once

#include "../code/FontFiles.h"

#include <imgui.h>

#include <string>
#include <vector>

namespace ayana::editor {

// Fonts from STYLE.md section 3, embedded in the binary. Dear ImGui (1.92+)
// rasterizes glyphs on demand at the display's framebuffer scale, so text
// stays sharp on Retina without separate atlases per scale.
struct Fonts {
    ImFont* regular = nullptr;    // Inter 400: rows, labels
    ImFont* medium = nullptr;     // Inter 500: captions
    ImFont* semibold = nullptr;   // Inter 600: titles, tabs, buttons
    ImFont* mono = nullptr;       // JetBrains Mono 400: numbers, logs, key caps
    ImFont* monoMedium = nullptr; // JetBrains Mono 500
    ImFont* code = nullptr;       // the Code panel's: `mono`, or the one chosen in Preferences (D-433)
    ImFont* path = nullptr;       // file paths: the system's monospace (SF Mono, Cascadia, DejaVu / Ubuntu Mono), else JetBrains Mono (D-310)
    ImFont* heading = nullptr;    // Space Grotesk 700: headings, logo
    ImFont* icons = nullptr;      // Lucide icon font
};

// Loads all fonts into the current ImGui context and makes Inter the default.
void loadFonts();
const Fonts& fonts();

// The Code panel's font, by its family's name. Between frames: it may have to be loaded. One this computer doesn't have: JetBrains Mono.
void setCodeFont(const std::string& family);
enum class CodeFontState : unsigned char { Used, Looking, Missing };
CodeFontState codeFontState();
const std::vector<FontFile>& codeFontChoices(); // JetBrains Mono, then this computer's; it looks for them from the first call on

} // namespace ayana::editor
