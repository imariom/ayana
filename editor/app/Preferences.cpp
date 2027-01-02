#include "Preferences.h"

#include "CodeTheme.h"
#include "CommandPalette.h"
#include "EditorApp.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"
#include "../panels/InspectorFields.h"
#include "assist/Anthropic.h"
#include "assist/OpenAI.h"

#include <ayana/core/FuzzyMatch.h>
#include <ayana/core/Log.h>
#include <ayana/rhi/Device.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <functional>
#include <span>
#include <vector>

namespace ayana::editor {

const char* toString(Preferences::ThemeChoice t) {
    switch (t) {
    case Preferences::ThemeChoice::DarkGray: return "dark-gray";
    case Preferences::ThemeChoice::LightGray: return "light-gray";
    case Preferences::ThemeChoice::System: return "system";
    }
    return "dark-gray";
}

namespace {
constexpr const char* kAccentNames[] = {"neutral", "violet", "blue", "teal", "orange"};
float number(const std::string& v, float fallback, float lo, float hi) {
    char* end = nullptr;
    const float f = std::strtof(v.c_str(), &end);
    // NaN passes through std::clamp (every comparison with it is false): a hand-edited "nan" is refused.
    return end && *end == '\0' && !v.empty() && std::isfinite(f) ? std::clamp(f, lo, hi) : fallback;
}
template <typename E, usize N>
E named(const std::string& v, const std::array<const char*, N>& names, E usual) {
    const auto it = std::ranges::find(names, std::string_view(v));
    return it == names.end() ? usual : static_cast<E>(it - names.begin());
}
bool flag(const std::string& v) { return v == "1" || v == "true" || v == "on"; }
} // namespace

void Preferences::load(const std::filesystem::path& file) {
    std::ifstream f(file);
    std::string line;
    while (std::getline(f, line)) set(line);
}

bool Preferences::set(const std::string& line) {
    const auto eq = line.find('=');
    if (eq == std::string::npos) return false;
    const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    {
        if (k == "theme") {
            // dark, gray and light are the older themes' names (D-301).
            theme = v == "system" ? ThemeChoice::System
                    : themeModeFromString(v) == ThemeMode::LightGray ? ThemeChoice::LightGray
                                                                     : ThemeChoice::DarkGray;
        } else if (k == "accent_color" || (k == "accent" && v != "violet")) {
            // "accent" is the pre-D-083 key, always written: only a color chosen then (blue, teal, orange) counts.
            for (int i = 0; i < 5; ++i)
                if (v == kAccentNames[i]) accent = static_cast<AccentPreset>(i);
        } else if (k == "ui_scale") uiScale = number(v, uiScale, 0.75f, 2.0f);
        else if (k == "density") comfortable = v == "comfortable";
        else if (k == "code_font_size") codeFontSize = number(v, codeFontSize, 10.0f, 16.0f);
        else if (k == "play_tint") tintWhilePlaying = flag(v);
        else if (k == "reduce_motion") reduceMotion = flag(v);
        else if (k == "all_settings") allSettings = flag(v);
        else if (k == "startup") startInHub = v != "last_project";
        else if (k == "recovery_copy") recoveryCopy = flag(v);
        else if (k == "autosave_minutes") autosaveMinutes = static_cast<int>(number(v, 0.0f, 0.0f, 60.0f));
        else if (k == "scene_navigation") blenderNavigation = v == "blender";
        else if (k == "show_grid") showGrid = flag(v);
        else if (k == "onion_skin") onionSkin = flag(v);
        else if (k == "show_pixel_grid") showPixelGrid = flag(v);
        else if (k == "show_rulers") showRulers = flag(v);
        else if (k == "snap") snapEnabled = flag(v);
        else if (k == "snap_surface") snapSurface = flag(v);
        else if (k == "snap_surface_turn") snapSurfaceTurn = flag(v);
        else if (k == "snap_rotate_on") snapRotateEnabled = flag(v);
        else if (k == "snap_scale_on") snapScaleEnabled = flag(v);
        else if (k == "show_all_colliders") showColliders = flag(v);
        else if (k == "show_shadow_casters") showShadowCasters = flag(v);
        else if (k == "show_game_colliders") showGameColliders = flag(v);
        else if (k == "local_axes") localAxes = flag(v);
        else if (k == "show_stats") showStats = flag(v);
        else if (k == "shading_3d") shading3D = v == "unlit" ? 1 : v == "wireframe" ? 2 : 0;
        else if (k == "scene_lighting_2d") sceneLighting2D = flag(v);
        else if (k == "show_cell") showCellCoords = flag(v);
        else if (k == "snap_move") snapMove = number(v, snapMove, 0.01f, 100.0f);
        else if (k == "snap_angle") snapAngle = number(v, snapAngle, 1.0f, 90.0f);
        else if (k == "snap_scale") snapScale = number(v, snapScale, 0.01f, 10.0f);
        else if (k == "script_editor") scriptEditor = v;
        else if (k == "image_editor") imageEditor = v;
        else if (k == "git_status") gitStatus = flag(v);
        else if (k == "rhi") rhi = v;
        else if (k == "gpu_validation") gpuValidation = flag(v);
        else if (k == "panel_windows") panelWindows = flag(v);
        else if (k == "throttle_unfocused") throttleUnfocused = flag(v);
        else if (k == "status_stats") statusStats = flag(v);
        else if (k == "first_steps") firstSteps = static_cast<int>(number(v, -1.0f, -1.0f, 31.0f));
        else if (k == "ai_provider") aiProvider = v == "openai" || v == "anthropic" ? v : "mock";
        else if (k == "openai_model") openaiModel = v;
        else if (k == "openai_effort") openaiEffort = v == "high" ? v : "medium";
        else if (k == "anthropic_model") anthropicModel = v;
        else if (k == "anthropic_effort") anthropicEffort = v == "high" ? v : "medium";
        else if (k == "layout") layout = v;
        else if (k == "code_panel_size") codeLook.size = number(v, codeLook.size, CodeLook::kSmallest, CodeLook::kLargest);
        else if (k == "code_font") codeLook.font = v.empty() || v.size() > 100 ? CodeLook::kUsualFont : v; // whether it's there is seen when it's loaded
        else if (k == "code_line_height") codeLook.lineHeight = number(v, codeLook.lineHeight, CodeLook::kLowest, CodeLook::kHighest);
        else if (k == "code_cursor") codeLook.cursor = named(v, kCodeCursorStyles, CodeLook{}.cursor);
        else if (k == "code_cursor_motion") codeLook.motion = named(v, kCodeCursorMotions, CodeLook{}.motion);
        else if (k == "code_theme") codeLook.theme = isCodeTheme(v) ? v : CodeLook{}.theme;
        else if (k == "code_map") codeLook.map = flag(v);
        else if (k == "code_map_left") codeLook.mapLeft = flag(v);
        else if (k == "code_map_width") codeLook.mapWidth = static_cast<int>(number(v, static_cast<float>(codeLook.mapWidth), 40.0f, 300.0f));
        else if (k == "code_map_blocks") codeLook.mapBlocks = flag(v);
        else if (k == "code_map_view") codeLook.mapViewAlways = flag(v);
        else if (k.starts_with("panel.Ext.")) extensionPanels.insert(k.substr(6)); // panel.Ext.studio.tools.Placer=open
        else if (k.starts_with("key.")) shortcuts[k.substr(4)] = v; // key.File/Save=Mod+S
        else return false;
    }
    return true;
}

bool Preferences::save(const std::filesystem::path& file) const {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    f << "theme=" << toString(theme) << '\n'
      << "accent_color=" << kAccentNames[static_cast<int>(accent)] << '\n'
      << "ui_scale=" << uiScale << '\n'
      << "density=" << (comfortable ? "comfortable" : "compact") << '\n'
      << "code_font_size=" << codeFontSize << '\n'
      << "code_panel_size=" << codeLook.size << '\n'
      << "code_font=" << codeLook.font << '\n'
      << "code_line_height=" << codeLook.lineHeight << '\n'
      << "code_cursor=" << kCodeCursorStyles[static_cast<usize>(codeLook.cursor)] << '\n'
      << "code_cursor_motion=" << kCodeCursorMotions[static_cast<usize>(codeLook.motion)] << '\n'
      << "code_theme=" << codeLook.theme << '\n'
      << "code_map=" << codeLook.map << '\n'
      << "code_map_left=" << codeLook.mapLeft << '\n'
      << "code_map_width=" << codeLook.mapWidth << '\n'
      << "code_map_blocks=" << codeLook.mapBlocks << '\n'
      << "code_map_view=" << codeLook.mapViewAlways << '\n'
      << "play_tint=" << tintWhilePlaying << '\n'
      << "reduce_motion=" << reduceMotion << '\n'
      << "all_settings=" << allSettings << '\n'
      << "startup=" << (startInHub ? "hub" : "last_project") << '\n'
      << "autosave_minutes=" << autosaveMinutes << '\n'
      << "recovery_copy=" << recoveryCopy << '\n'
      << "scene_navigation=" << (blenderNavigation ? "blender" : "ayana") << '\n'
      << "show_grid=" << showGrid << '\n'
      << "onion_skin=" << onionSkin << '\n'
      << "show_pixel_grid=" << showPixelGrid << '\n'
      << "show_rulers=" << showRulers << '\n'
      << "snap=" << snapEnabled << '\n'
      << "snap_surface=" << snapSurface << '\n'
      << "snap_surface_turn=" << snapSurfaceTurn << '\n'
      << "snap_rotate_on=" << snapRotateEnabled << '\n'
      << "snap_scale_on=" << snapScaleEnabled << '\n'
      << "show_all_colliders=" << showColliders << '\n'
      << "show_shadow_casters=" << showShadowCasters << '\n'
      << "show_game_colliders=" << showGameColliders << '\n'
      << "local_axes=" << localAxes << '\n'
      << "show_stats=" << showStats << '\n'
      << "shading_3d=" << (shading3D == 1 ? "unlit" : shading3D == 2 ? "wireframe" : "lit") << '\n'
      << "scene_lighting_2d=" << sceneLighting2D << '\n'
      << "show_cell=" << showCellCoords << '\n'
      << "snap_move=" << snapMove << '\n'
      << "snap_angle=" << snapAngle << '\n'
      << "snap_scale=" << snapScale << '\n'
      << "script_editor=" << scriptEditor << '\n'
      << "image_editor=" << imageEditor << '\n'
      << "git_status=" << gitStatus << '\n'
      << "rhi=" << rhi << '\n'
      << "gpu_validation=" << gpuValidation << '\n'
      << "panel_windows=" << panelWindows << '\n'
      << "throttle_unfocused=" << throttleUnfocused << '\n'
      << "status_stats=" << statusStats << '\n'
      << "first_steps=" << firstSteps << '\n'
      << "ai_provider=" << aiProvider << '\n'
      << "openai_model=" << openaiModel << '\n'
      << "openai_effort=" << openaiEffort << '\n'
      << "anthropic_model=" << anthropicModel << '\n'
      << "anthropic_effort=" << anthropicEffort << '\n'
      << "layout=" << layout << '\n';
    for (const auto& [command, keys] : shortcuts) f << "key." << command << '=' << keys << '\n';
    for (const std::string& id : extensionPanels) f << "panel." << id << "=open\n";
    return static_cast<bool>(f);
}

} // namespace ayana::editor

// ---- The Preferences page (mockup 08) --------------------------------------------------------

namespace ayana::editor {

namespace {

constexpr const char* kPages[] = {"General",           "Appearance",     "Scene View",      "Keyboard Shortcuts",
                                  "Code Editor",       "External Tools", "Source Control",  "Platforms & SDKs",
                                  "Performance",       "Accessibility",  "AI"};
constexpr int kPageCount = static_cast<int>(std::size(kPages));
constexpr const char* kPageBlurbs[] = {
    "Startup and saving.",
    "Changes apply instantly. Saved per user, not per project.",
    "How the mouse moves the view, and defaults for the grid and snapping (the Scene view toolbar changes them too).",
    "Every command, and the keys that run it.",
    "How the Code panel shows every open file, and what opens scripts outside Ayana.",
    "Programs that open assets from the Assets panel.",
    "What the editor shows about version control.",
    "Graphics backend and debugging. Applies at next launch.",
    "Keep the editor light while you work elsewhere.",
    "Make the editor easier to see and calmer to use.",
    "What Assist talks to. Keys are kept in the system's secure store, never in a settings file.",
};

ThemeMode resolveTheme(Preferences::ThemeChoice t, bool systemDark) {
    switch (t) {
    case Preferences::ThemeChoice::DarkGray: return ThemeMode::DarkGray;
    case Preferences::ThemeChoice::LightGray: return ThemeMode::LightGray;
    case Preferences::ThemeChoice::System: return systemDark ? ThemeMode::DarkGray : ThemeMode::LightGray;
    }
    return ThemeMode::DarkGray;
}

bool matches(std::string_view query, std::string_view text) { return query.empty() || fuzzyMatch(query, text).has_value(); }

constexpr float kLabelWidth = 190.0f; // where a row's control starts
constexpr float kFieldWidth = 220.0f; // dropdowns and segmented choices

// One settings row: its label on the left, the control beside it. What it does shows when the mouse is over the label;
// on the AI page under the control, since it says what's sent where. Blocks (theme cards, swatches, lists) take the width.
struct Row {
    int page = 0;
    const char* title = "";
    std::string description;
    std::function<void(ImVec2 at)> control; // draws the control with its top-left at `at`
    std::function<void(float width)> block; // a block instead of a row (draws at the cursor)
    const char* keywords = "";             // extra words for the search
};

} // namespace

void EditorApp::openPreferences(int page) {
    m_prefsUi.open = true;
    m_prefsUi.search[0] = 0;
    if (page >= 0 && page < kPageCount) m_prefsUi.page = page;
    m_palette.open = false;
}

void EditorApp::applyPreferences() {
    setTheme(resolveTheme(m_prefs.theme, m_systemDark));
    setAccent(m_prefs.accent);
    setDensity(m_prefs.comfortable);
    setCodeFontSize(m_prefs.codeFontSize);
    inspector::showMoreSettings(m_prefs.allSettings);
    m_ctx.navigation = m_orbit.style = m_pan2D.style = m_prefs.blenderNavigation ? render::NavigationStyle::Blender : render::NavigationStyle::Ayana;
    if (m_imgui) {
        m_imgui->setScale(m_prefs.uiScale);
        // Scripted runs keep every panel inside the window, where their screenshots and clicks are, unless they ask.
        m_ctx.panelWindows = m_imgui->setWindows(m_options.panelWindows || (m_prefs.panelWindows && !m_options.defaultLayout));
    }
    if (ImGui::GetCurrentContext()) ImGui::GetIO().ConfigInputTextCursorBlink = !m_prefs.reduceMotion;
}

void EditorApp::setTitleDragRegion(platform::RectF drag, std::vector<platform::RectF> interactive) {
    // ImGui works in points divided by the interface scale; the window in plain points.
    const float s = m_imgui ? m_imgui->scale() : 1.0f;
    auto scaled = [s](platform::RectF r) { return platform::RectF{r.x * s, r.y * s, r.w * s, r.h * s}; };
    for (platform::RectF& r : interactive) r = scaled(r);
    m_window->setTitleBarDragRegion(scaled(drag), interactive);
}

void EditorApp::drawShortcuts(float width, std::string_view query) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const bool mac = m_nativeMenus || m_integratedTitle;
    PrefsUi& ui_ = m_prefsUi;
    if (!ui_.capture.empty()) { // the next keys pressed are the ones
        const std::string keys = pressedShortcut();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            ui_.capture.clear();
            rebuildMenus();
        } else if (!keys.empty()) {
            setShortcut(std::exchange(ui_.capture, {}), keys);
        }
    }
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const std::string note = !ui_.shortcutNote.empty() ? ui_.shortcutNote : "Click a command's keys to change them.";
    ui::drawText(d, fonts().regular, m.fontUi, {start.x, IM_ROUND(start.y + 4.0f)}, (ui_.shortcutNote.empty() ? c.textMuted : c.statusWarning).u32(), note);
    ImGui::SetCursorScreenPos({start.x + width - 84.0f, start.y});
    if (ui::secondaryButton("##resetKeys", nullptr, "Reset All", {84.0f, m.inputHeight}, m_prefs.shortcuts.empty())) {
        m_prefs.shortcuts.clear();
        ui_.shortcutNote.clear();
        saveSettings();
        rebuildMenus();
    }
    ui::debugRect("keys.reset-all");

    // The Scene view's tools, then the menus' commands in their order there.
    std::vector<std::string> commands;
    for (const ToolShortcut& t : kToolShortcuts) commands.emplace_back(t.command);
    const std::function<void(const platform::MenuItem&, const std::string&)> walk = [&](const platform::MenuItem& item, const std::string& path) {
        for (const platform::MenuItem& child : item.children) walk(child, path + "/" + child.label);
        if (item.children.empty() && m_defaultKeys.contains(path)) commands.push_back(path);
    };
    for (const platform::MenuItem& top : m_menus) walk(top, top.label);

    ImVec2 p{start.x, start.y + m.inputHeight + 8.0f};
    const ImVec2 top = p;
    const float rowH = 28.0f;
    std::string group;
    for (const std::string& command : commands) {
        const std::string keys = shortcutOf(command), shownKeys = displayShortcut(keys, mac);
        if (!query.empty() && !matches(query, command + " " + shownKeys + " " + keys)) continue;
        const usize slash = command.rfind('/');
        const std::string where = command.substr(0, slash), label = command.substr(slash + 1);
        if (where != group) { // File, Edit, ...
            group = where;
            std::string title = where;
            for (usize at = 0; (at = title.find('/', at)) != std::string::npos; at += 5) title.replace(at, 1, "  \xe2\x80\xba  ");
            p.y += 6.0f;
            ui::drawText(d, fonts().semibold, m.fontUi, {p.x, IM_ROUND(p.y + 5.0f)}, c.textSecondary.u32(), title);
            p.y += rowH - 2.0f;
        }
        ImGui::PushID(command.c_str());
        const ImRect row(p, {p.x + width, p.y + rowH});
        const bool hovered = ImGui::IsWindowHovered() && row.Contains(ImGui::GetIO().MousePos), waiting = ui_.capture == command;
        if (hovered || waiting) d->AddRectFilled(row.Min, row.Max, c.bgHover.u32(), m.radiusButton);
        const float cy = p.y + rowH * 0.5f;
        ui::drawText(d, fonts().regular, m.fontUi, {p.x + 12.0f, IM_ROUND(cy - m.fontUi * 0.6f)}, c.textPrimary.u32(), label);
        constexpr float kKeys = 150.0f, kSmall = 20.0f;
        const ImVec2 at{row.Max.x - kKeys - kSmall * 2.0f - 12.0f, cy - 11.0f}, to{at.x + kKeys, cy + 11.0f};
        ImGui::SetCursorScreenPos(at);
        if (ImGui::InvisibleButton("##keys", {to.x - at.x, to.y - at.y})) {
            ui_.capture = waiting ? std::string() : command;
            ui_.shortcutNote.clear();
            rebuildMenus(); // without their keys while it waits
        }
        ui::debugRect("keys." + command);
        const bool over = ImGui::IsItemHovered();
        d->AddRectFilled(at, to, c.bgInput.u32(), m.radiusButton);
        d->AddRect(at, to, (waiting ? c.brand : over ? c.textMuted : c.borderControl).u32(), m.radiusButton);
        const std::string text = waiting ? "Press the keys..." : shownKeys.empty() ? "None" : shownKeys;
        ImFont* font = fonts().regular;
        const ImVec2 ts = ui::textSize(font, m.fontUi, text);
        ui::drawText(d, font, m.fontUi, {IM_ROUND((at.x + to.x - ts.x) * 0.5f), IM_ROUND(cy - ts.y * 0.5f)}, (waiting || shownKeys.empty() ? c.textMuted : c.textPrimary).u32(), text);
        if (!keys.empty() && hovered) {
            ImGui::SetCursorScreenPos({to.x + 4.0f, cy - kSmall * 0.5f});
            if (ui::iconButton("##none", icons::kX, kSmall, "No keys")) setShortcut(command, {});
        }
        if (m_prefs.shortcuts.contains(command)) { // what it was
            ImGui::SetCursorScreenPos({to.x + 4.0f + kSmall, cy - kSmall * 0.5f});
            if (ui::iconButton("##usual", icons::kUndo2, kSmall, std::format("Back to {}", m_defaultKeys[command].empty() ? "none" : displayShortcut(m_defaultKeys[command], mac)).c_str()))
                setShortcut(command, m_defaultKeys[command]);
        }
        ImGui::PopID();
        p.y += rowH;
    }
    if (p.y == top.y) {
        ui::drawText(d, fonts().regular, m.fontUi, top, c.textMuted.u32(), "No command matches.");
        p.y += rowH;
    }
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy({width, p.y - start.y + 8.0f});
}

void EditorApp::drawPreferences() {
    if (!m_prefsUi.open) return;
    const ScopedMetrics compact(compactMetrics()); // the Inspector's rows and fields
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ui::beginFloatingWindow("###Preferences", {840.0f, 580.0f}, {640.0f, 360.0f});
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    // Over the Hub, whose own window comes to the front when it's clicked; but not over this window's own dropdowns.
    if ((m_showHub || ImGui::IsWindowAppearing()) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) ImGui::BringWindowToDisplayFront(window);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = window->Pos;
    const float W = window->Size.x, H = window->Size.y;
    constexpr float kHeader = 40.0f, kSide = 176.0f;
    bool close = false;
    const bool captured = !m_prefsUi.capture.empty(); // Esc then only stops waiting for keys

    // --- Title, search, close ---
    {
        const float cy = o.y + kHeader * 0.5f;
        const float fs = m.fontUi + 2.0f;
        const ImVec2 ts = ui::textSize(fonts().semibold, fs, "Preferences");
        ui::drawText(dl, fonts().semibold, fs, {o.x + 14.0f, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), "Preferences");
        constexpr float kSearch = 230.0f, kClose = 24.0f;
        ImGui::SetCursorScreenPos({o.x + W - 10.0f - kClose, cy - kClose * 0.5f});
        if (ui::iconButton("##prefsClose", icons::kX, kClose, "Close (Esc)")) close = true;
        ImGui::SetCursorScreenPos({o.x + W - 18.0f - kClose - kSearch, cy - m.fieldHeight * 0.5f});
        ui::searchField("##prefsSearch", m_prefsUi.search, sizeof(m_prefsUi.search), "Search settings", kSearch, m.fieldHeight);
        dl->AddLine({o.x + 1.0f, o.y + kHeader}, {o.x + W - 1.0f, o.y + kHeader}, c.borderPanel.u32());
    }

    // --- Pages ---
    std::string_view query = m_prefsUi.search;
    dl->AddLine({o.x + kSide, o.y + kHeader}, {o.x + kSide, o.y + H - 1.0f}, c.borderPanel.u32());
    for (int i = 0; i < kPageCount; ++i) {
        const ImVec2 p{o.x + 8.0f, o.y + kHeader + 8.0f + static_cast<float>(i) * (m.rowHeight + 1.0f)};
        const ImVec2 q{o.x + kSide - 8.0f, p.y + m.rowHeight};
        ImGui::SetCursorScreenPos(p);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##page", {q.x - p.x, q.y - p.y})) {
            m_prefsUi.page = i;
            m_prefsUi.search[0] = 0;
            query = {};
        }
        ui::debugRect(std::string("prefs.") + kPages[i]);
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        const bool active = query.empty() && m_prefsUi.page == i;
        ui::rowBackground(dl, p, q, active, hovered);
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, kPages[i]);
        ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 8.0f, IM_ROUND((p.y + q.y - ts.y) * 0.5f)}, (active ? c.textOnSelected : c.textPrimary).u32(), kPages[i]);
    }

    // --- The rows of every page ---
    const ThemeMode activeMode = theme().mode;
    std::vector<Row> rows;
    auto combo = [&](const char* id, const std::string& preview, const std::vector<std::string>& items, int current,
                     auto onPick) {
        return [=, this](ImVec2 at) {
            (void)this;
            ImGui::SetCursorScreenPos(at);
            ImGui::SetNextItemWidth(kFieldWidth);
            if (ui::beginCombo(id, preview.c_str())) {
                for (int i = 0; i < static_cast<int>(items.size()); ++i)
                    if (ui::comboItem(items[static_cast<usize>(i)].c_str(), i == current)) onPick(i);
                ui::endCombo();
            }
        };
    };
    auto toggleRow = [&](int page, const char* title, std::string desc, bool* value, const char* keywords = "",
                         std::function<void()> changed = {}) {
        rows.push_back({page, title, std::move(desc), 
                        [value, title, changed, this](ImVec2 at) {
                            ImGui::SetCursorScreenPos({at.x, IM_ROUND(at.y + (metrics().inputHeight - metrics().checkboxSize) * 0.5f)});
                            if (ui::checkbox(title, *value)) {
                                if (changed) changed();
                                saveSettings();
                            }
                        },
                        {}, keywords});
    };
    auto textRow = [&](int page, const char* title, std::string desc, std::string* value, const char* hint,
                       const char* keywords) {
        rows.push_back({page, title, std::move(desc), 
                        [value, title, hint, this](ImVec2 at) {
                            char buf[512];
                            std::snprintf(buf, sizeof(buf), "%s", value->c_str());
                            ImGui::SetCursorScreenPos(at);
                            ImGui::SetNextItemWidth(320.0f);
                            ImGui::PushID(title);
                            bool edited = false;
                            {
                                ui::PathFont pathFont; // commands with program paths (D-310)
                                edited = ImGui::InputTextWithHint("##text", hint, buf, sizeof(buf));
                            }
                            if (edited) *value = buf;
                            if (ImGui::IsItemDeactivatedAfterEdit()) saveSettings();
                            ImGui::PopID();
                        },
                        {}, keywords});
    };
    auto sectionLabel = [&](const char* text) {
        ImGui::Dummy({0.0f, 4.0f});
        ui::text(text, fonts().semibold, m.fontUi + 1.0f, c.textPrimary.u32());
        ImGui::Dummy({0.0f, 2.0f});
    };
    auto uiScaleRow = [&](int page) {
        rows.push_back({page, "Interface scale", "For 4K monitors and TVs", 
                        [this, page](ImVec2 at) {
                            // Applied on release: the slider would move under the mouse while scaling.
                            static float pending = 0.0f;
                            static int pendingPage = -1;
                            if (pendingPage != page) pending = m_prefs.uiScale;
                            ImGui::SetCursorScreenPos(at);
                            ImGui::PushID(page);
                            ui::slider("##uiScale", pending, 0.75f, 2.0f, 0.05f, kFieldWidth); // 5% steps
                            const bool active = ImGui::IsItemActive();
                            const bool released = ImGui::IsItemDeactivated();
                            ImGui::PopID();
                            pendingPage = active ? page : -1;
                            const float shown = active || released ? pending : m_prefs.uiScale;
                            if (released && pending != m_prefs.uiScale) {
                                m_prefs.uiScale = std::round(pending * 20.0f) / 20.0f;
                                applyPreferences();
                                saveSettings();
                            }
                            const std::string pct = std::format("{:.0f}%", shown * 100.0f);
                            const ImVec2 ts = ui::textSize(fonts().mono, metrics().fontMono, pct);
                            ui::drawText(ImGui::GetWindowDrawList(), fonts().mono, metrics().fontMono,
                                         {at.x + kFieldWidth + 10.0f, IM_ROUND(at.y + (metrics().inputHeight - ts.y) * 0.5f)}, colors().textPrimary.u32(), pct);
                        },
                        {}, "zoom size dpi bigger smaller"});
    };

    // General
    rows.push_back({0, "On startup", "What opens when you launch the editor", 
                    [this](ImVec2 at) {
                        int sel = m_prefs.startInHub ? 0 : 1;
                        static constexpr const char* labels[] = {"Project Hub", "Last project"};
                        ImGui::SetCursorScreenPos(at);
                        if (ui::segmented("##startup", labels, sel, metrics().inputHeight, (kFieldWidth - 6.0f) * 0.5f)) {
                            m_prefs.startInHub = sel == 0;
                            saveSettings();
                        }
                    },
                    {}, "launch open hub recent"});
    {
        static const std::vector<int> minutes = {0, 1, 2, 5, 10, 15, 30};
        std::vector<std::string> labels;
        int cur = 0;
        for (usize i = 0; i < minutes.size(); ++i) {
            labels.push_back(minutes[i] == 0 ? "Off" : std::format("Every {} min", minutes[i]));
            if (minutes[i] == m_prefs.autosaveMinutes) cur = static_cast<int>(i);
        }
        rows.push_back({0, "Autosave", "Saves the open scene when it has unsaved changes (not while playing)", combo("##autosave", labels[static_cast<usize>(cur)], labels, cur,
                              [this](int i) {
                                  m_prefs.autosaveMinutes = minutes[static_cast<usize>(i)];
                                  m_autosaveTimer = 0.0f;
                                  saveSettings();
                              }),
                        {}, "save backup"});
    }
    toggleRow(0, "Recovery copy", "Keeps unsaved work to restore after a crash. It never changes your scene files",
              &m_prefs.recoveryCopy, "crash backup restore autosave");

    // Appearance
    rows.push_back({1, "Theme", "", {}, [&, this](float width) {
                        sectionLabel("Theme");
                        struct Card {
                            const char* label;
                            Preferences::ThemeChoice choice;
                        };
                        static constexpr Card cards[] = {{"Dark gray", Preferences::ThemeChoice::DarkGray},
                                                         {"Light gray", Preferences::ThemeChoice::LightGray},
                                                         {"Match system", Preferences::ThemeChoice::System}};
                        const float gap = 14.0f;
                        const float cw = (std::min(width, 640.0f) - gap * 2.0f) / 3.0f;
                        const float ch = cw * 0.52f + 40.0f;
                        const ImVec2 start = ImGui::GetCursorScreenPos();
                        ImDrawList* d = ImGui::GetWindowDrawList();
                        for (int i = 0; i < 3; ++i) {
                            const Card& card = cards[i];
                            const ImVec2 p{start.x + (cw + gap) * static_cast<float>(i), start.y};
                            ImGui::SetCursorScreenPos(p);
                            ImGui::PushID(i);
                            if (ImGui::InvisibleButton("##theme", {cw, ch}) && m_prefs.theme != card.choice) {
                                m_prefs.theme = card.choice;
                                m_systemDark = m_platform->systemPrefersDark();
                                applyPreferences();
                                saveSettings();
                            }
                            const bool hovered = ImGui::IsItemHovered();
                            ImGui::PopID();
                            const bool on = m_prefs.theme == card.choice;
                            d->AddRectFilled(p, {p.x + cw, p.y + ch}, c.bgPanel.u32(), m.radiusCard);
                            d->AddRect(p, {p.x + cw, p.y + ch},
                                       on ? c.textPrimary.u32() : hovered ? c.borderDashed.u32() : c.borderPanel.u32(),
                                       m.radiusCard, on ? 2.0f : 1.0f);
                            // A miniature editor: side panels and a viewport in that theme's colors.
                            const ImVec2 a{p.x + 10.0f, p.y + 10.0f}, b{p.x + cw - 10.0f, p.y + ch - 34.0f};
                            auto mini = [&](ImVec2 mn, ImVec2 mx, ThemeMode mode, ImDrawFlags corners) {
                                const ThemeColors t = themeColors(mode, m_prefs.accent);
                                d->AddRectFilled(mn, mx, t.bgWindow.u32(), m.radiusButton, corners);
                                const float w = mx.x - mn.x, pad = 6.0f;
                                const float side = w * 0.24f;
                                d->AddRectFilled({mn.x + pad, mn.y + pad}, {mn.x + side, mx.y - pad}, t.bgPanel.u32(), 3.0f);
                                d->AddRectFilled({mx.x - side, mn.y + pad}, {mx.x - pad, mx.y - pad}, t.bgPanel.u32(), 3.0f);
                                d->AddRectFilled({mn.x + side + pad * 0.5f, mn.y + pad}, {mx.x - side - pad * 0.5f, mx.y - pad},
                                                 mixColors(t.bgPanel, t.accent, 0.28f).u32(), 3.0f);
                                d->AddRectFilled({mn.x + pad + 5.0f, mn.y + pad + 7.0f}, {mn.x + side - 5.0f, mn.y + pad + 11.0f},
                                                 t.bgSelected.u32(), 2.0f);
                            };
                            if (card.choice == Preferences::ThemeChoice::System) {
                                const float mid = (a.x + b.x) * 0.5f;
                                d->PushClipRect(a, {mid, b.y}, true);
                                mini(a, b, ThemeMode::DarkGray, ImDrawFlags_RoundAll);
                                d->PopClipRect();
                                d->PushClipRect({mid, a.y}, b, true);
                                mini(a, b, ThemeMode::LightGray, ImDrawFlags_RoundAll);
                                d->PopClipRect();
                            } else {
                                mini(a, b, resolveTheme(card.choice, true), ImDrawFlags_RoundAll);
                            }
                            ImFont* f = on ? fonts().semibold : fonts().regular;
                            const float fs = m.fontUi + 1.0f;
                            const ImVec2 ts = ui::textSize(f, fs, card.label);
                            ui::drawText(d, f, fs, {p.x + 12.0f, IM_ROUND(p.y + ch - 22.0f - ts.y * 0.5f)},
                                         c.textPrimary.u32(), card.label);
                            if (card.choice == Preferences::ThemeChoice::System) {
                                const char* now = m_systemDark ? "now Dark gray" : "now Light gray";
                                const ImVec2 ns = ui::textSize(fonts().regular, m.fontCaption, now);
                                ui::drawText(d, fonts().regular, m.fontCaption,
                                             {p.x + cw - 12.0f - ns.x, IM_ROUND(p.y + ch - 22.0f - ns.y * 0.5f)},
                                             c.textMuted.u32(), now);
                            }
                        }
                        ImGui::SetCursorScreenPos({start.x, start.y + ch});
                        ImGui::Dummy({width, 10.0f});
                        (void)activeMode;
                    }, "dark gray light system mode appearance color"});
    rows.push_back({1, "Accent color", "", {}, [&, this](float width) {
                        sectionLabel("Accent color");
                        const ImVec2 start = ImGui::GetCursorScreenPos();
                        ImDrawList* d = ImGui::GetWindowDrawList();
                        static constexpr const char* names[] = {"Neutral", "Violet", "Blue", "Teal", "Orange"};
                        const float r = 14.0f, step = 38.0f;
                        for (int i = 0; i < 5; ++i) {
                            const ImVec2 center{start.x + r + 4.0f + step * static_cast<float>(i), start.y + r + 4.0f};
                            ImGui::SetCursorScreenPos({center.x - r - 4.0f, center.y - r - 4.0f});
                            ImGui::PushID(i);
                            if (ImGui::InvisibleButton("##accent", {r * 2.0f + 8.0f, r * 2.0f + 8.0f})) {
                                m_prefs.accent = static_cast<AccentPreset>(i);
                                applyPreferences();
                                saveSettings();
                            }
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", names[i]);
                            ImGui::PopID();
                            d->AddCircleFilled(center, r, accentSwatch(static_cast<AccentPreset>(i)).u32(), 32);
                            if (static_cast<int>(m_prefs.accent) == i) d->AddCircle(center, r + 3.0f, c.textPrimary.u32(), 32, 2.0f);
                        }
                        const char* note = "Selection, primary buttons and highlights.";
                        const ImVec2 ns = ui::textSize(fonts().regular, m.fontUi + 0.5f, note);
                        ui::drawText(d, fonts().regular, m.fontUi + 0.5f, {start.x + step * 5.0f + 14.0f, IM_ROUND(start.y + r + 4.0f - ns.y * 0.5f)},
                                     c.textSecondary.u32(), note);
                        ImGui::SetCursorScreenPos({start.x, start.y + r * 2.0f + 8.0f});
                        ImGui::Dummy({width, 12.0f});
                    }, "accent color neutral gray violet blue teal orange"});
    uiScaleRow(1);
    rows.push_back({1, "Density", "Row height in panels and lists", 
                    [this](ImVec2 at) {
                        int sel = m_prefs.comfortable ? 1 : 0;
                        static constexpr const char* labels[] = {"Compact", "Comfortable"};
                        ImGui::SetCursorScreenPos(at);
                        if (ui::segmented("##density", labels, sel, metrics().inputHeight, (kFieldWidth - 6.0f) * 0.5f)) {
                            m_prefs.comfortable = sel == 1;
                            applyPreferences();
                            saveSettings();
                        }
                    },
                    {}, "compact comfortable row height spacing"});
    {
        static const std::vector<float> sizes = {10.0f, 10.5f, 11.0f, 11.5f, 12.0f, 13.0f, 14.0f, 16.0f};
        std::vector<std::string> labels;
        int cur = 0;
        for (usize i = 0; i < sizes.size(); ++i) {
            labels.push_back(std::format("JetBrains Mono · {:g}", sizes[i]));
            if (sizes[i] == m_prefs.codeFontSize) cur = static_cast<int>(i);
        }
        rows.push_back({1, "Code font", "Console, script fields and the Lua prompt", combo("##codeFont", std::format("JetBrains Mono · {:g}", m_prefs.codeFontSize), labels, cur,
                              [this](int i) {
                                  m_prefs.codeFontSize = sizes[static_cast<usize>(i)];
                                  applyPreferences();
                                  saveSettings();
                              }),
                        {}, "mono font size console"});
    }
    toggleRow(1, "Panels in their own windows", "An undocked panel can leave the editor's window, onto another screen too. Off: it floats inside",
              &m_prefs.panelWindows, "undock float detach monitor window", [this] { applyPreferences(); });
    toggleRow(1, "Tint editor while playing", "Warm border so edits in play mode are never a surprise",
              &m_prefs.tintWhilePlaying, "play orange frame");
    toggleRow(1, "Show every setting", "In the Inspector, a component's More is open at first", &m_prefs.allSettings,
              "inspector more advanced component", [this] { applyPreferences(); });
    toggleRow(1, "Reduce motion", "Stops the text cursor blinking and other movement", &m_prefs.reduceMotion,
              "animation blink accessibility", [this] { applyPreferences(); });

    // Scene View
    rows.push_back({2, "Navigation",
                    m_prefs.blenderNavigation ? "Middle mouse turns the view, with Shift it slides, with Ctrl or Cmd it zooms. So do two fingers on a Mac's trackpad, and Alt with the left button"
                                              : "Alt and the left mouse button turn the view, and the middle one slides it",
                    [this](ImVec2 at) {
                        int sel = m_prefs.blenderNavigation ? 1 : 0;
                        static constexpr const char* labels[] = {"Ayana", "Blender"};
                        ImGui::SetCursorScreenPos(at);
                        if (ui::segmented("##navigation", labels, sel, metrics().inputHeight, (kFieldWidth - 6.0f) * 0.5f)) {
                            m_prefs.blenderNavigation = sel == 1;
                            applyPreferences();
                            saveSettings();
                        }
                        ui::debugRect("prefs.navigation");
                    },
                    {}, "mouse trackpad touchpad fingers orbit pan zoom turn rotate middle button blender controls camera"});
    toggleRow(2, "Show grid", "The ground grid in the Scene view", &m_ctx.showGrid, "grid");
    toggleRow(2, "Show pixel grid", "The art's pixels in the 2D view, once zoomed in far enough", &m_ctx.showPixelGrid, "grid 2d");
    toggleRow(2, "Show rulers", "World units along the top and left edges of the 2D view", &m_ctx.showRulers, "2d units");
    toggleRow(2, "Snap moves", "Moving snaps to the move step below (Ctrl inverts)", &m_ctx.snapEnabled, "snapping");
    toggleRow(2, "Snap to surfaces", "In 3D, dragging the middle of the Move gizmo puts things on what's under the mouse (Shift inverts)", &m_ctx.snapSurface, "snapping ground floor");
    toggleRow(2, "Turn to surfaces", "And turns them to stand on it", &m_ctx.snapSurfaceTurn, "snapping normal align");
    toggleRow(2, "Snap rotations", "Rotating snaps to the angle step below (Ctrl inverts)", &m_ctx.snapRotateEnabled,
              "snapping rotate");
    toggleRow(2, "Snap scales", "Scaling snaps to the scale step below (Ctrl inverts)", &m_ctx.snapScaleEnabled,
              "snapping scale");
    auto stepRow = [&](const char* id, const char* title, const char* desc, float* value, std::vector<float> steps,
                       const char* unit) {
        std::vector<std::string> labels;
        int cur = 0;
        for (usize i = 0; i < steps.size(); ++i) {
            labels.push_back(std::format("{:g}{}", steps[i], unit));
            if (steps[i] == *value) cur = static_cast<int>(i);
        }
        rows.push_back({2, title, desc, combo(id, std::format("{:g}{}", *value, unit), labels, cur,
                              [this, value, steps](int i) {
                                  *value = steps[static_cast<usize>(i)];
                                  saveSettings();
                              }),
                        {}, "snap step"});
    };
    stepRow("##snapMove", "Move step", "World units (1/16 is one art pixel in 2D)", &m_ctx.snapMove,
            {0.0625f, 0.1f, 0.25f, 0.5f, 1.0f, 2.0f}, "");
    stepRow("##snapAngle", "Rotate step", "Degrees", &m_ctx.snapAngleDegrees, {5.0f, 10.0f, 15.0f, 30.0f, 45.0f, 90.0f}, "°");
    stepRow("##snapScale", "Scale step", "Added per step", &m_ctx.snapScale, {0.01f, 0.05f, 0.1f, 0.25f, 0.5f}, "");

    // Keyboard Shortcuts: every command of the menus, and the Scene view's tools (D-334).
    rows.push_back({3, "Shortcuts", "", {}, [this](float width) { drawShortcuts(width, m_prefsUi.search); }, "keys keyboard shortcut hotkey"});

    // Code (D-422), External Tools
    {
        CodeLook& look = m_ctx.codeLook;
        const auto beside = [](ImVec2 at, const std::string& what, const Color& color, ImFont* font, float size) { // what's to say about a control, behind it
            const ImVec2 ts = ui::textSize(font, size, what);
            ui::drawText(ImGui::GetWindowDrawList(), font, size, {at.x + kFieldWidth + 10.0f, IM_ROUND(at.y + (metrics().inputHeight - ts.y) * 0.5f)}, color.u32(), what);
        };
        {
            std::vector<std::string> names;
            int cur = 0;
            for (const CodeThemeInfo& t : codeThemes()) {
                if (look.theme == t.id) cur = static_cast<int>(names.size());
                names.emplace_back(t.name);
            }
            rows.push_back({4, "Editor theme", "The colors of scripts, their background and their tabs. The rest of Ayana keeps its own theme (Appearance)",
                            combo("##codeTheme", names[static_cast<usize>(cur)], names, cur, [this](int i) {
                                m_ctx.codeLook.theme = codeThemes()[static_cast<usize>(i)].id;
                                saveSettings();
                            }), {}, "code color dark light gruvbox syntax"});
        }
        rows.push_back({4, "Font family", "The fonts of this computer whose letters are all as wide. JetBrains Mono comes with Ayana", [this, beside](ImVec2 at) {
                            CodeLook& l = m_ctx.codeLook;
                            ImGui::SetCursorScreenPos(at);
                            ImGui::SetNextItemWidth(kFieldWidth);
                            const std::vector<FontFile>& fontsHere = codeFontChoices(); // it begins to look before the list is opened
                            if (ui::beginCombo("##codeFont", l.font.c_str())) {
                                for (const FontFile& f : fontsHere)
                                    if (ui::comboItem(f.family.c_str(), f.family == l.font)) {
                                        l.font = f.family;
                                        saveSettings();
                                    }
                                ui::endCombo();
                            }
                            if (codeFontState() == CodeFontState::Missing) beside(at, "Not on this computer: JetBrains Mono is used", colors().statusWarning, fonts().regular, metrics().fontUi);
                        }, {}, "code typeface monospace letters"});
        static constexpr int sizes[] = {8, 9, 10, 11, 12, 13, 14, 15, 16, 18, 20, 24, 28, 32};
        std::vector<std::string> labels;
        int cur = -1;
        for (const int n : sizes) {
            if (static_cast<float>(n) == look.size) cur = static_cast<int>(labels.size());
            labels.push_back(std::to_string(n));
        }
        rows.push_back({4, "Font size", "8 to 32. In the Code panel, Ctrl (Cmd on a Mac) with +, - or the mouse wheel changes it too, and with 0 it's 13 again",
                        combo("##codeSize", std::format("{:g}", look.size), labels, cur, [this](int i) {
                            m_ctx.codeLook.size = static_cast<float>(sizes[i]);
                            saveSettings();
                        }), {}, "code text letters zoom"});
        rows.push_back({4, "Line height", "How high a line is, in letters' sizes: 1 to 3", [this, beside](ImVec2 at) {
                            float& v = m_ctx.codeLook.lineHeight;
                            ImGui::SetCursorScreenPos(at);
                            ui::slider("##lineHeight", v, CodeLook::kLowest, CodeLook::kHighest, 0.05f, kFieldWidth);
                            v = std::clamp(v, CodeLook::kLowest, CodeLook::kHighest);
                            if (ImGui::IsItemDeactivated()) saveSettings();
                            beside(at, std::format("{:.2f}", v), colors().textPrimary, fonts().mono, metrics().fontMono);
                        }, {}, "code spacing rows"});
        rows.push_back({4, "Cursor style", "The shape of the text cursor", combo("##codeCursor", kCodeCursorStyles[static_cast<usize>(look.cursor)], {kCodeCursorStyles.begin(), kCodeCursorStyles.end()}, static_cast<int>(look.cursor), [this](int i) {
                            m_ctx.codeLook.cursor = static_cast<CodeCursorStyle>(i);
                            saveSettings();
                        }), {}, "code caret block underline"});
        rows.push_back({4, "Cursor animation", m_prefs.reduceMotion ? "It stays still while Reduce motion is on (Accessibility)" : "How the text cursor comes and goes", combo("##codeMotion", kCodeCursorMotions[static_cast<usize>(look.motion)], {kCodeCursorMotions.begin(), kCodeCursorMotions.end()}, static_cast<int>(look.motion), [this](int i) {
                            m_ctx.codeLook.motion = static_cast<CodeCursorMotion>(i);
                            saveSettings();
                        }), {}, "code caret blink smooth phase expand solid"});
        const auto either = [&](const char* title, const char* desc, bool* second, const char* first, const char* other, const char* keywords) {
            rows.push_back({4, title, desc, [this, title, second, first, other](ImVec2 at) {
                                const char* const names[] = {first, other};
                                int sel = *second ? 1 : 0;
                                ImGui::SetCursorScreenPos(at);
                                ImGui::PushID(title);
                                if (ui::segmented("##either", names, sel, metrics().inputHeight, (kFieldWidth - 6.0f) * 0.5f)) {
                                    *second = sel == 1;
                                    saveSettings();
                                }
                                ImGui::PopID();
                            }, {}, keywords});
        };
        toggleRow(4, "Show the map", "The whole file, small, beside the text: a click goes there. A narrow panel has no room for it", &look.map, "minimap code overview");
        either("Map's side", "Which side of the text the map is on", &look.mapLeft, "Right", "Left", "minimap");
        static constexpr int widths[] = {CodeLook::kNarrow, CodeLook::kMedium, CodeLook::kWide};
        const auto w = std::ranges::find(widths, look.mapWidth);
        const std::vector<std::string> names{"Narrow", "Medium", "Wide"};
        const int now = w == std::end(widths) ? -1 : static_cast<int>(w - widths);
        rows.push_back({4, "Map's width", "", combo("##mapWidth", now < 0 ? std::to_string(look.mapWidth) : names[static_cast<usize>(now)], names, now, [this](int i) {
                            m_ctx.codeLook.mapWidth = widths[i];
                            saveSettings();
                        }), {}, "minimap"});
        either("Map's text", "Small letters, or a plain block for each word", &look.mapBlocks, "Letters", "Blocks", "minimap");
        toggleRow(4, "Mark the part in view", "On the map, always. Off: only while the mouse is over it", &look.mapViewAlways, "minimap slider");
        rows.push_back({4, "Reset", "Everything above, as it was at first. The command below stays", [this](ImVec2 at) {
                            ImGui::SetCursorScreenPos(at);
                            if (ui::secondaryButton("##codeReset", nullptr, "Reset to Defaults", {130.0f, metrics().inputHeight}, m_ctx.codeLook == CodeLook{})) {
                                m_ctx.codeLook = {};
                                saveSettings();
                            }
                            ui::debugRect("prefs.reset-code");
                        }, {}, "code editor defaults font theme cursor"});
    }
    textRow(4, "Script editor",
            "Command that opens scripts: {file} is the path, {line} and {col} the location of a Console error. "
            "Empty: the system default",
            &m_prefs.scriptEditor, "e.g. code -g {file}:{line}:{col}", "lua vscode editor ide line error");
    textRow(5, "Image editor", "Command that opens .png and .jpg files ({file} is the path). Empty: the system default",
            &m_prefs.imageEditor, "e.g. open -a Aseprite {file}", "png aseprite photoshop krita");

    // Source Control
    toggleRow(6, "Show Git status", "Branch and changed files in the status bar; a click opens the Git panel", &m_prefs.gitStatus, "git branch vcs");

    // Platforms & SDKs
    {
        std::vector<std::string> labels{"Platform default"};
        int cur = 0;
        for (const rhi::BackendInfo& b : rhi::registeredBackends()) {
            labels.push_back(b.name);
            if (b.name == m_prefs.rhi) cur = static_cast<int>(labels.size()) - 1;
        }
        rows.push_back({7, "Graphics backend", std::format("Used at next launch (now: {})", rhi::toString(m_device->info().backend)), combo("##rhi", labels[static_cast<usize>(cur)], labels, cur,
                              [this, labels](int i) {
                                  m_prefs.rhi = i == 0 ? std::string() : labels[static_cast<usize>(i)];
                                  saveSettings();
                              }),
                        {}, "metal vulkan direct3d d3d12 directx rhi gpu renderer"});
    }
    rows.push_back({7, "This computer", "What the editor and Play run on", 
                    [this, muted = c.textSecondary.u32()](ImVec2 at) { // it was in the top bar (D-313)
                        const std::string text = std::format("{} · {}", m_ctx.targetLabel, m_device->info().adapterName);
                        const float size = metrics().fontUi;
                        const ImVec2 ts = ui::textSize(fonts().regular, size, text);
                        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, size,
                                     {at.x, IM_ROUND(at.y + (metrics().inputHeight - ts.y) * 0.5f)}, muted, text);
                    },
                    {}, "system os platform graphics api gpu metal vulkan device info"});
    toggleRow(7, "GPU validation", "Debug layers for the graphics API (slower). Used at next launch",
              &m_prefs.gpuValidation, "vulkan metal debug validation layer");

    // Performance
    toggleRow(8, "Limit frame rate in the background", "About 10 fps while another app is focused (never while playing)",
              &m_prefs.throttleUnfocused, "fps battery power throttle");
    toggleRow(8, "Show frame rate and memory", "The editor's fps and memory use in the status bar",
              &m_prefs.statusStats, "fps memory status bar stats");

    // Accessibility
    uiScaleRow(9);
    toggleRow(9, "Reduce motion", "Stops the text cursor blinking and other movement", &m_prefs.reduceMotion,
              "animation blink", [this] { applyPreferences(); });

    // AI (M3-B1): Assist's provider, its model and effort, and the key it uses (kept in the OS's store, D-197).
    {
        static constexpr const char* kProviders[] = {"mock", "openai", "anthropic"};
        const std::vector<std::string> providers{"Mock (examples, no AI service)", "OpenAI", "Anthropic"};
        int cur = 0;
        for (int i = 0; i < 3; ++i)
            if (m_prefs.aiProvider == kProviders[i]) cur = i;
        rows.push_back({10, "Assist provider",
                        cur == 0 ? std::string("The mock answers a few example requests and sends nothing")
                                 : std::format("Assist sends your requests and what it reads from the project to {}, with "
                                               "your key",
                                               providers[static_cast<usize>(cur)]), 
                        [this, providers, cur](ImVec2 at) {
                            ImGui::SetCursorScreenPos(at);
                            ImGui::SetNextItemWidth(kFieldWidth);
                            if (ui::beginCombo("##aiProvider", providers[static_cast<usize>(cur)].c_str())) {
                                for (int i = 0; i < 3; ++i)
                                    if (ui::comboItem(providers[static_cast<usize>(i)].c_str(), i == cur)) {
                                        m_prefs.aiProvider = kProviders[i];
                                        saveSettings();
                                        m_assistDirty = true;
                                    }
                                ui::endCombo();
                            }
                        },
                        {}, "ai assist provider openai anthropic claude mock model"});
        // A cloud provider's rows: the model, the effort, the key.
        // The combos keep their ids as pointers, so ids are literals.
        const auto cloudRows = [&](const char* modelId, const char* effortId, const std::vector<std::string>& names,
                                   int current, const char* note,
                                   std::function<void(int)> pickModel, std::string* effort, const char* effortNote,
                                   const char* keyTitle, const char* keywords) {
            rows.push_back({10, "Model", note, combo(modelId, names[static_cast<usize>(current)], names, current,
                                  [this, pickModel](int i) {
                                      pickModel(i);
                                      saveSettings();
                                      m_assistDirty = true;
                                  }),
                            {}, keywords});
            const std::vector<std::string> efforts{"Medium", "High"};
            const int level = *effort == "high" ? 1 : 0;
            rows.push_back({10, "Effort", effortNote, combo(effortId, efforts[static_cast<usize>(level)], efforts, level,
                                  [this, effort](int i) {
                                      *effort = i == 1 ? "high" : "medium";
                                      saveSettings();
                                      m_assistDirty = true;
                                  }),
                            {}, "reasoning effort thinking"});
            rows.push_back({10, keyTitle, assistKeyStatus(), 
                            [this](ImVec2 at) { drawAssistKeyField(at); }, {}, "api key secret keychain"});
        };
        if (cur == 1) {
            const auto& models = assist::openAIModels();
            const assist::OpenAIModel* model = assist::findOpenAIModel(m_prefs.openaiModel);
            if (!model) model = &models.front();
            std::vector<std::string> names;
            for (const assist::OpenAIModel& each : models) names.push_back(each.name);
            cloudRows("##openaiModel", "##openaiEffort", names, static_cast<int>(model - models.data()), model->note,
                      [this](int i) { m_prefs.openaiModel = assist::openAIModels()[static_cast<usize>(i)].id; },
                      &m_prefs.openaiEffort, "High reasons longer and costs more", "OpenAI API key", "openai gpt model");
        } else if (cur == 2) {
            const auto& models = assist::anthropicModels();
            const assist::AnthropicModel* model = assist::findAnthropicModel(m_prefs.anthropicModel);
            if (!model) model = &models.front();
            std::vector<std::string> names;
            for (const assist::AnthropicModel& each : models) names.push_back(each.name);
            cloudRows("##anthropicModel", "##anthropicEffort", names, static_cast<int>(model - models.data()), model->note,
                      [this](int i) { m_prefs.anthropicModel = assist::anthropicModels()[static_cast<usize>(i)].id; },
                      &m_prefs.anthropicEffort, "High thinks longer and costs more", "Anthropic API key",
                      "anthropic claude opus sonnet haiku model");
        }
    }

    // --- Content ---
    ImGui::SetCursorScreenPos({o.x + kSide + 1.0f, o.y + kHeader + 1.0f});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.0f, (m.inputHeight - m.fontUi) * 0.5f}); // fields as tall as their rows
    ImGui::BeginChild("##prefsContent", {W - kSide - 2.0f, H - kHeader - 2.0f}, ImGuiChildFlags_None);
    {
        const float x0 = o.x + kSide + 17.0f;
        const float width = W - kSide - 40.0f; // room for the scrollbar
        ImDrawList* d = ImGui::GetWindowDrawList();
        ImGui::SetCursorScreenPos({x0, ImGui::GetCursorScreenPos().y + 12.0f});
        const bool searching = !query.empty();
        ui::text(searching ? "Search results" : kPages[m_prefsUi.page], fonts().semibold, m.fontUi + 4.0f, c.textPrimary.u32());
        ImGui::SetCursorScreenPos({x0, ImGui::GetCursorScreenPos().y});
        ui::text(searching ? std::format("Settings matching \"{}\"", query) : std::string(kPageBlurbs[m_prefsUi.page]), fonts().regular, m.fontUi, c.textMuted.u32());
        ImGui::SetCursorScreenPos({x0, ImGui::GetCursorScreenPos().y + 8.0f});

        const auto shortcutMatches = [&](std::string_view q) {
            return matches(q, "keyboard shortcuts keys") || std::ranges::any_of(m_defaultKeys, [&](const auto& k) { return matches(q, k.first + " " + shortcutOf(k.first)); });
        };
        // Which rows show: the page's, or every match while searching (once each, grouped by page).
        std::vector<const Row*> visible;
        for (const Row& r : rows) {
            if (!searching) {
                if (r.page == m_prefsUi.page) visible.push_back(&r);
                continue;
            }
            if (r.page == 9 && (std::string_view(r.title) == "Interface scale" || std::string_view(r.title) == "Reduce motion"))
                continue; // the Appearance copies are enough
            if (r.page == 3 ? shortcutMatches(query) : matches(query, std::string(r.title) + " " + r.description + " " + r.keywords + " " + kPages[r.page]))
                visible.push_back(&r);
        }
        int lastPage = -1;
        for (usize i = 0; i < visible.size();) {
            const Row& r = *visible[i];
            if (searching && r.page != lastPage) {
                lastPage = r.page;
                ImGui::SetCursorScreenPos({x0, ImGui::GetCursorScreenPos().y + 6.0f});
                ui::text(kPages[r.page], fonts().semibold, m.fontCaption, c.textMuted.u32());
                ImGui::SetCursorScreenPos({x0, ImGui::GetCursorScreenPos().y + 4.0f});
            }
            if (r.block) {
                ImGui::SetCursorScreenPos({x0, ImGui::GetCursorScreenPos().y});
                ImGui::PushID(static_cast<int>(i));
                ImGui::BeginGroup(); // new lines start at x0
                r.block(width);
                ImGui::EndGroup();
                ImGui::PopID();
                ImGui::SetCursorScreenPos({x0, ImGui::GetCursorScreenPos().y + 10.0f});
                ++i;
                continue;
            }
            const ImVec2 at{x0, ImGui::GetCursorScreenPos().y};
            const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, r.title);
            ui::drawText(d, fonts().regular, m.fontUi, {at.x, IM_ROUND(at.y + (m.inputHeight - ts.y) * 0.5f)}, c.textPrimary.u32(), r.title);
            const bool told = r.page == 10; // AI: what's sent, and where the key is
            if (!told && !r.description.empty() && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(at, {at.x + kLabelWidth - 6.0f, at.y + m.inputHeight})) {
                ImGui::PushTextWrapPos(320.0f);
                ImGui::SetTooltip("%s", r.description.c_str());
                ImGui::PopTextWrapPos();
            }
            ImGui::PushID(static_cast<int>(i));
            r.control({at.x + kLabelWidth, at.y});
            ui::debugRect(std::string("pref.") + r.title, {at.x + kLabelWidth, at.y}, {at.x + kLabelWidth + m.checkboxSize, at.y + m.inputHeight});
            ImGui::PopID();
            float y = at.y + m.inputHeight + 4.0f;
            if (told) {
                ImGui::SetCursorScreenPos({at.x + kLabelWidth, y - 1.0f});
                ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.u32());
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - kLabelWidth);
                ImGui::TextUnformatted(r.description.c_str());
                ImGui::PopTextWrapPos();
                ImGui::PopStyleColor();
                y = ImGui::GetItemRectMax().y + 10.0f;
            }
            ImGui::SetCursorScreenPos(at);
            ImGui::Dummy({width, y - at.y - ImGui::GetStyle().ItemSpacing.y});
            ImGui::SetCursorScreenPos({x0, y});
            ++i;
        }
        if (visible.empty()) ui::text("No settings match.", fonts().regular, m.fontUi, c.textMuted.u32());
        ImGui::Dummy({width, 16.0f});
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && m_prefsUi.capture.empty() && !captured && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        if (m_prefsUi.search[0]) m_prefsUi.search[0] = 0;
        else close = true;
    }
    ImGui::End();
    if (close) {
        if (!m_prefsUi.capture.empty()) {
            m_prefsUi.capture.clear();
            rebuildMenus();
        }
        m_prefsUi.open = false;
        saveSettings();
    }
}

} // namespace ayana::editor
