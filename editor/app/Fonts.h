#pragma once

#include <imgui.h>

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
    ImFont* path = nullptr;       // file paths: the system's monospace (SF Mono, Cascadia, DejaVu / Ubuntu Mono), else JetBrains Mono (D-310)
    ImFont* heading = nullptr;    // Space Grotesk 700: headings, logo
    ImFont* icons = nullptr;      // Lucide icon font
};

// Loads all fonts into the current ImGui context and makes Inter the default.
void loadFonts();
const Fonts& fonts();

} // namespace ayana::editor
