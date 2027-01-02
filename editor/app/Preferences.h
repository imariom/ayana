#pragma once

// Per-user editor preferences (mockup 08, D-040), saved as key=value lines in
// <settings folder>/editor-settings.txt. Scripted runs and screenshots ignore
// them (defaults) so their output stays the same on every machine.

#include "../panels/CodeLook.h"
#include "Theme.h"

#include "Shortcuts.h"

#include <ayana/core/Types.h>

#include <filesystem>
#include <set>
#include <string>

namespace ayana::editor {

struct Preferences {
    ShortcutMap shortcuts; // only the changed ones (D-334)
    enum class ThemeChoice : u8 { DarkGray, LightGray, System }; // D-301

    // General
    bool startInHub = true;  // false: reopen the last project
    int autosaveMinutes = 0; // 0: off
    bool recoveryCopy = true; // keep unsaved work to restore after a crash (D-093)
    // Appearance
    ThemeChoice theme = ThemeChoice::DarkGray;
    AccentPreset accent = AccentPreset::Neutral;
    float uiScale = 1.0f; // 0.75 .. 2.0
    bool comfortable = false;
    float codeFontSize = 11.5f;
    bool tintWhilePlaying = true;
    bool reduceMotion = false;
    bool allSettings = false; // the Inspector's More open at first (D-323)
    // Scene View (defaults for new sessions)
    bool blenderNavigation = false; // whose mouse buttons move the view (D-470)
    bool showGrid = true;
    bool onionSkin = false;
    bool showPixelGrid = true;
    bool showRulers = true;
    bool snapEnabled = false;
    bool snapSurface = false;
    bool snapSurfaceTurn = false;
    bool snapRotateEnabled = false;
    bool snapScaleEnabled = false;
    bool showColliders = false; // every object's; the selection's are always shown (D-393)
    bool showShadowCasters = false;
    bool showGameColliders = false; // D-135
    bool localAxes = true;
    bool showStats = false;
    int shading3D = 0; // render::Shading
    bool sceneLighting2D = true;
    bool showCellCoords = true;
    float snapMove = 0.5f;
    float snapAngle = 15.0f;
    float snapScale = 0.1f;
    CodeLook codeLook; // the Code panel (D-422)
    // External tools ("" = the system's default application)
    std::string scriptEditor;
    std::string imageEditor;
    // Source control
    bool gitStatus = true;
    // Platforms & SDKs (next launch)
    std::string rhi; // "" = the platform default, "metal", "vulkan"
    bool gpuValidation = false;
    // Performance
    bool panelWindows = true; // panels outside the main window are windows of their own (D-241)
    bool throttleUnfocused = true; // about 10 fps while the window isn't focused
    bool statusStats = true;       // the frame rate and memory in the status bar (off for clean screenshots)
    int firstSteps = -1; // EditorContext's: how far the First Steps card is, or closed (D-397)
    // Layout (View > Layout)
    std::string layout = "Default";
    std::set<std::string, std::less<>> extensionPanels; // those that were open (D-407)
    // AI (Preferences > AI, M3-B1): what Assist talks to. Keys are never here: they're in the OS's store (D-197).
    std::string aiProvider = "mock"; // "mock" (examples, no AI service), "openai" or "anthropic"
    std::string openaiModel;         // "" = the default (assist::openAIModels' first)
    std::string openaiEffort = "medium";
    std::string anthropicModel;      // "" = the default (assist::anthropicModels' first)
    std::string anthropicEffort = "medium";

    void load(const std::filesystem::path& file);
    bool set(const std::string& keyEqualsValue); // one line of the file; false: unknown key
    bool save(const std::filesystem::path& file) const;
};

const char* toString(Preferences::ThemeChoice t);

} // namespace ayana::editor
