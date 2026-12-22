#include "Preferences.h"

#include "CommandPalette.h"
#include "EditorApp.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"
#include "assist/Anthropic.h"
#include "assist/OpenAI.h"

#include <ayana/core/FuzzyMatch.h>
#include <ayana/core/Log.h>
#include <ayana/rhi/Device.h>
#include <imgui_internal.h>

#include <algorithm>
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
        else if (k == "startup") startInHub = v != "last_project";
        else if (k == "recovery_copy") recoveryCopy = flag(v);
        else if (k == "autosave_minutes") autosaveMinutes = static_cast<int>(number(v, 0.0f, 0.0f, 60.0f));
        else if (k == "show_grid") showGrid = flag(v);
        else if (k == "onion_skin") onionSkin = flag(v);
        else if (k == "show_pixel_grid") showPixelGrid = flag(v);
        else if (k == "show_rulers") showRulers = flag(v);
        else if (k == "snap") snapEnabled = flag(v);
        else if (k == "snap_surface") snapSurface = flag(v);
        else if (k == "snap_surface_turn") snapSurfaceTurn = flag(v);
        else if (k == "snap_rotate_on") snapRotateEnabled = flag(v);
        else if (k == "snap_scale_on") snapScaleEnabled = flag(v);
        else if (k == "show_colliders") showColliders = flag(v);
        else if (k == "show_shadow_casters") showShadowCasters = flag(v);
        else if (k == "show_game_colliders") showGameColliders = flag(v);
        else if (k == "local_axes") localAxes = flag(v);
        else if (k == "show_stats") showStats = flag(v);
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
        else if (k == "ai_provider") aiProvider = v == "openai" || v == "anthropic" ? v : "mock";
        else if (k == "openai_model") openaiModel = v;
        else if (k == "openai_effort") openaiEffort = v == "high" ? v : "medium";
        else if (k == "anthropic_model") anthropicModel = v;
        else if (k == "anthropic_effort") anthropicEffort = v == "high" ? v : "medium";
        else if (k == "layout") layout = v;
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
      << "play_tint=" << tintWhilePlaying << '\n'
      << "reduce_motion=" << reduceMotion << '\n'
      << "startup=" << (startInHub ? "hub" : "last_project") << '\n'
      << "autosave_minutes=" << autosaveMinutes << '\n'
      << "recovery_copy=" << recoveryCopy << '\n'
      << "show_grid=" << showGrid << '\n'
      << "onion_skin=" << onionSkin << '\n'
      << "show_pixel_grid=" << showPixelGrid << '\n'
      << "show_rulers=" << showRulers << '\n'
      << "snap=" << snapEnabled << '\n'
      << "snap_surface=" << snapSurface << '\n'
      << "snap_surface_turn=" << snapSurfaceTurn << '\n'
      << "snap_rotate_on=" << snapRotateEnabled << '\n'
      << "snap_scale_on=" << snapScaleEnabled << '\n'
      << "show_colliders=" << showColliders << '\n'
      << "show_shadow_casters=" << showShadowCasters << '\n'
      << "show_game_colliders=" << showGameColliders << '\n'
      << "local_axes=" << localAxes << '\n'
      << "show_stats=" << showStats << '\n'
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
      << "ai_provider=" << aiProvider << '\n'
      << "openai_model=" << openaiModel << '\n'
      << "openai_effort=" << openaiEffort << '\n'
      << "anthropic_model=" << anthropicModel << '\n'
      << "anthropic_effort=" << anthropicEffort << '\n'
      << "layout=" << layout << '\n';
    return static_cast<bool>(f);
}

} // namespace ayana::editor

// ---- The Preferences page (mockup 08) --------------------------------------------------------

namespace ayana::editor {

namespace {

constexpr const char* kPages[] = {"General",           "Appearance",     "Scene View",      "Keyboard Shortcuts",
                                  "Scripting (Lua)",   "External Tools", "Source Control",  "Platforms & SDKs",
                                  "Performance",       "Accessibility",  "AI"};
constexpr int kPageCount = static_cast<int>(std::size(kPages));
constexpr const char* kPageBlurbs[] = {
    "Startup and saving.",
    "Changes apply instantly. Saved per user, not per project.",
    "Defaults for the grid and snapping (the Scene view toolbar changes them too).",
    "Every menu command and its shortcut.",
    "How .lua scripts open from the Assets panel.",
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

// An on/off switch (36 x 20). The accent stays for Play and primary buttons, as the mockup notes.
bool toggleSwitch(const char* id, bool& value) {
    const ThemeColors& c = colors();
    const ImVec2 size{36.0f, 20.0f};
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, size);
    if (pressed) value = !value;
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 track = value ? c.textPrimary.u32() : (hovered ? c.borderDashed.u32() : c.borderControl.u32());
    dl->AddRectFilled(p, {p.x + size.x, p.y + size.y}, track, metrics().radiusSmall);
    // A square knob: no corner inside a panel is rounder than 2 pt (D-312).
    const float r = size.y * 0.5f - 3.0f;
    const ImVec2 knob{value ? p.x + size.x - 3.0f - r : p.x + 3.0f + r, p.y + size.y * 0.5f};
    dl->AddRectFilled({knob.x - r, knob.y - r}, {knob.x + r, knob.y + r}, value ? c.bgWindow.u32() : c.textMuted.u32(),
                      metrics().radiusSmall * 0.5f);
    return pressed;
}

// One settings row: a title and description on the left, a control on the right. Rows of a page
// sit together in one card; blocks (theme cards, swatches, lists) stand between cards.
struct Row {
    int page = 0;
    const char* title = "";
    std::string description;
    std::function<float()> width;          // the control's width (rows)
    std::function<void(ImVec2 at)> control; // draws the control with its top-left at `at`
    std::function<void(float width)> block; // a block instead of a row (draws at the cursor)
    const char* keywords = "";             // extra words for the search
    float controlHeight = 28.0f;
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

void EditorApp::drawPreferences() {
    if (!m_prefsUi.open) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.bgWindow.u32());
    ImGui::Begin("###Preferences", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    // Above the docked editor, but not above its own combos' popups (they'd open behind the page).
    if (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = vp->Pos;
    const float W = vp->Size.x, H = vp->Size.y;
    const float barH = m.topBarHeight;
    const float sideW = 252.0f;
    bool close = false;

    // --- Title strip: drag area, Done ---
    {
        const ImVec2 doneSize{72.0f, m.topBarControl};
        const ImVec2 doneAt{o.x + W - doneSize.x - (m_customChrome ? 3.0f * m.windowButtonWidth + 12.0f : 12.0f),
                            o.y + (barH - doneSize.y) * 0.5f};
        std::vector<ImRect> controls;
        if (m_customChrome) drawWindowButtons({o.x + W, o.y}, controls);
        ImGui::SetCursorScreenPos(doneAt);
        if (ui::secondaryButton("##prefsDone", nullptr, "Done", doneSize)) close = true;
        controls.push_back({doneAt, {doneAt.x + doneSize.x, doneAt.y + doneSize.y}});
        if (m_integratedTitle || m_customChrome) {
            std::vector<platform::RectF> rects;
            for (const ImRect& r : controls) rects.push_back({r.Min.x - o.x, r.Min.y - o.y, r.GetWidth(), r.GetHeight()});
            setTitleDragRegion({0.0f, 0.0f, W, barH}, rects);
        }
    }

    // --- Sidebar: title, search, pages ---
    dl->AddLine({o.x + sideW - 0.5f, o.y + barH}, {o.x + sideW - 0.5f, o.y + H}, c.borderPanel.u32());
    std::string_view query = m_prefsUi.search;
    {
        float y = o.y + barH + 12.0f;
        ui::drawText(dl, fonts().heading, m.fontHeading, {o.x + 20.0f, y}, c.textPrimary.u32(), "Preferences");
        y += 40.0f;
        ImGui::SetCursorScreenPos({o.x + 12.0f, y});
        ui::searchField("##prefsSearch", m_prefsUi.search, sizeof(m_prefsUi.search), "Search settings", sideW - 24.0f,
                        m.fieldHeight + 4.0f);
        y += m.fieldHeight + 20.0f;
        for (int i = 0; i < kPageCount; ++i) {
            const ImVec2 p{o.x + 12.0f, y};
            const ImVec2 size{sideW - 24.0f, 32.0f};
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##page", size)) {
                m_prefsUi.page = i;
                m_prefsUi.search[0] = 0;
                query = {};
            }
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            const bool active = query.empty() && m_prefsUi.page == i;
            if (active) dl->AddRectFilled(p, {p.x + size.x, p.y + size.y}, c.bgRaised.u32(), m.radiusButton);
            else if (hovered) dl->AddRectFilled(p, {p.x + size.x, p.y + size.y}, c.bgHover.u32(), m.radiusButton);
            ImFont* f = active ? fonts().semibold : fonts().regular;
            const float fs = m.fontUi + 1.0f;
            const ImVec2 ts = ui::textSize(f, fs, kPages[i]);
            ui::drawText(dl, f, fs, {p.x + 12.0f, IM_ROUND(p.y + (size.y - ts.y) * 0.5f)},
                         active ? c.textPrimary.u32() : c.textSecondary.u32(), kPages[i]);
            y += size.y + 2.0f;
        }
    }

    // --- The rows of every page ---
    const ThemeMode activeMode = theme().mode;
    std::vector<Row> rows;
    auto comboWidth = [] { return 200.0f; };
    auto combo = [&](const char* id, const std::string& preview, const std::vector<std::string>& items, int current,
                     auto onPick) {
        return [=, this](ImVec2 at) {
            (void)this;
            ImGui::SetCursorScreenPos(at);
            ImGui::SetNextItemWidth(comboWidth());
            if (ImGui::BeginCombo(id, preview.c_str())) {
                for (int i = 0; i < static_cast<int>(items.size()); ++i)
                    if (ImGui::Selectable(items[static_cast<usize>(i)].c_str(), i == current)) onPick(i);
                ImGui::EndCombo();
            }
        };
    };
    auto toggleRow = [&](int page, const char* title, std::string desc, bool* value, const char* keywords = "",
                         std::function<void()> changed = {}) {
        rows.push_back({page, title, std::move(desc), [] { return 36.0f; },
                        [value, title, changed, this](ImVec2 at) {
                            ImGui::SetCursorScreenPos({at.x, at.y + 4.0f});
                            if (toggleSwitch(title, *value)) {
                                if (changed) changed();
                                saveSettings();
                            }
                        },
                        {}, keywords});
    };
    auto textRow = [&](int page, const char* title, std::string desc, std::string* value, const char* hint,
                       const char* keywords) {
        rows.push_back({page, title, std::move(desc), [] { return 320.0f; },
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
        rows.push_back({page, "Interface scale", "For 4K monitors and TVs", [] { return 300.0f; },
                        [this, page](ImVec2 at) {
                            // Applied on release: the slider would move under the mouse while scaling.
                            static float pending = 0.0f;
                            static int pendingPage = -1;
                            if (pendingPage != page) pending = m_prefs.uiScale;
                            // A thin track with a round knob (mockup 08).
                            const float trackW = 230.0f, knobR = 8.0f;
                            const ImVec2 t0{at.x + knobR, at.y + 14.0f};
                            ImGui::SetCursorScreenPos({at.x, at.y});
                            ImGui::PushID(page);
                            ImGui::InvisibleButton("##uiScale", {trackW + knobR * 2.0f, 28.0f});
                            const bool active = ImGui::IsItemActive();
                            const bool hovered = ImGui::IsItemHovered();
                            if (active)
                                pending = 0.75f + std::clamp((ImGui::GetIO().MousePos.x - t0.x) / trackW, 0.0f, 1.0f) * 1.25f;
                            pendingPage = active ? page : -1;
                            {
                                const ThemeColors& tc = colors();
                                ImDrawList* d = ImGui::GetWindowDrawList();
                                const float v = (active ? pending : m_prefs.uiScale);
                                const float kx = t0.x + (v - 0.75f) / 1.25f * trackW;
                                d->AddRectFilled({t0.x, t0.y - 2.0f}, {t0.x + trackW, t0.y + 2.0f}, tc.borderControl.u32(), 2.0f);
                                d->AddRectFilled({t0.x, t0.y - 2.0f}, {kx, t0.y + 2.0f}, tc.textMuted.u32(), 2.0f);
                                d->AddCircleFilled({kx, t0.y}, knobR, hovered || active ? tc.textPrimary.u32() : tc.textSecondary.u32(), 24);
                            }
                            if (ImGui::IsItemDeactivated() && pending != m_prefs.uiScale) {
                                m_prefs.uiScale = std::round(pending * 20.0f) / 20.0f; // 5% steps
                                applyPreferences();
                                saveSettings();
                            }
                            ImGui::PopID();
                            const float shown = active ? std::round(pending * 20.0f) / 20.0f : m_prefs.uiScale;
                            const std::string pct = std::format("{:.0f}%", shown * 100.0f);
                            ImDrawList* d = ImGui::GetWindowDrawList();
                            const ImVec2 ts = ui::textSize(fonts().mono, metrics().fontMono + 1.0f, pct);
                            ui::drawText(d, fonts().mono, metrics().fontMono + 1.0f, {at.x + 300.0f - ts.x, at.y + 14.0f - ts.y * 0.5f},
                                         colors().textPrimary.u32(), pct);
                        },
                        {}, "zoom size dpi bigger smaller"});
    };

    // General
    rows.push_back({0, "On startup", "What opens when you launch the editor", [] { return 230.0f; },
                    [this](ImVec2 at) {
                        int sel = m_prefs.startInHub ? 0 : 1;
                        static constexpr const char* labels[] = {"Project Hub", "Last project"};
                        ImGui::SetCursorScreenPos(at);
                        if (ui::segmented("##startup", labels, sel, 30.0f, 112.0f)) {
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
        rows.push_back({0, "Autosave", "Saves the open scene when it has unsaved changes (not while playing)", comboWidth,
                        combo("##autosave", labels[static_cast<usize>(cur)], labels, cur,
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
    rows.push_back({1, "Theme", "", {}, {}, [&, this](float width) {
                        sectionLabel("Theme");
                        struct Card {
                            const char* label;
                            Preferences::ThemeChoice choice;
                        };
                        static constexpr Card cards[] = {{"Dark gray", Preferences::ThemeChoice::DarkGray},
                                                         {"Light gray", Preferences::ThemeChoice::LightGray},
                                                         {"Match system", Preferences::ThemeChoice::System}};
                        const float gap = 14.0f;
                        const float cw = (width - gap * 3.0f) / 4.0f; // three cards, at the size four had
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
    rows.push_back({1, "Accent color", "", {}, {}, [&, this](float width) {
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
    rows.push_back({1, "Density", "Row height in panels and lists", [] { return 230.0f; },
                    [this](ImVec2 at) {
                        int sel = m_prefs.comfortable ? 1 : 0;
                        static constexpr const char* labels[] = {"Compact", "Comfortable"};
                        ImGui::SetCursorScreenPos(at);
                        if (ui::segmented("##density", labels, sel, 30.0f, 112.0f)) {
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
        rows.push_back({1, "Code font", "Console, script fields and the Lua prompt", comboWidth,
                        combo("##codeFont", std::format("JetBrains Mono · {:g}", m_prefs.codeFontSize), labels, cur,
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
    toggleRow(1, "Reduce motion", "Stops the text cursor blinking and other movement", &m_prefs.reduceMotion,
              "animation blink accessibility", [this] { applyPreferences(); });

    // Scene View
    toggleRow(2, "Show grid", "The ground grid in the Scene view (G)", &m_ctx.showGrid, "grid");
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
        rows.push_back({2, title, desc, comboWidth,
                        combo(id, std::format("{:g}{}", *value, unit), labels, cur,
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

    // Keyboard Shortcuts: every menu command, read-only for now.
    rows.push_back({3, "Shortcuts", "", {}, {}, [&, this](float width) {
                        const bool mac = m_nativeMenus || m_integratedTitle;
                        struct Entry {
                            std::string label, menu, keys;
                        };
                        std::vector<Entry> list;
                        std::function<void(const platform::MenuItem&, const std::string&)> walk =
                            [&](const platform::MenuItem& item, const std::string& menu) {
                                if (item.separator) return;
                                for (const platform::MenuItem& child : item.children)
                                    walk(child, menu.empty() ? item.label : menu + " › " + item.label);
                                if (item.children.empty() && !item.shortcut.empty())
                                    list.push_back({item.label, menu, displayShortcut(item.shortcut, mac)});
                            };
                        for (const platform::MenuItem& top : m_menus) walk(top, {});
                        if (m_nativeMenus) list.push_back({"Preferences...", "Ayana", displayShortcut("Mod+,", mac)});
                        list.push_back({"Command Palette", "", displayShortcut("Mod+K", mac)});
                        const std::string_view q = m_prefsUi.search;
                        ImDrawList* d = ImGui::GetWindowDrawList();
                        const float rowH = 34.0f;
                        int shown = 0;
                        ImVec2 p = ImGui::GetCursorScreenPos();
                        const ImVec2 top = p;
                        for (const Entry& e : list) {
                            if (!q.empty() && !matches(q, e.menu + " " + e.label + " " + e.keys)) continue;
                            if (shown++ > 0) d->AddLine({p.x + 16.0f, p.y}, {p.x + width - 16.0f, p.y}, c.borderPanel.u32());
                            const float cy = p.y + rowH * 0.5f;
                            const float fs = m.fontUi + 1.0f;
                            const ImVec2 ls = ui::textSize(fonts().regular, fs, e.label);
                            ui::drawText(d, fonts().regular, fs, {p.x + 16.0f, IM_ROUND(cy - ls.y * 0.5f)}, c.textPrimary.u32(), e.label);
                            ui::drawText(d, fonts().regular, m.fontUi, {p.x + 280.0f, IM_ROUND(cy - ls.y * 0.5f)}, c.textMuted.u32(), e.menu);
                            const ImVec2 ks = ui::textSize(fonts().mono, m.fontMono + 0.5f, e.keys);
                            const ImVec2 ka{p.x + width - 16.0f - ks.x - 14.0f, cy - 11.0f};
                            d->AddRectFilled(ka, {ka.x + ks.x + 14.0f, cy + 11.0f}, c.bgRaised.u32(), m.radiusSmall);
                            d->AddRect(ka, {ka.x + ks.x + 14.0f, cy + 11.0f}, c.borderControl.u32(), m.radiusSmall);
                            ui::drawText(d, fonts().mono, m.fontMono + 0.5f, {ka.x + 7.0f, IM_ROUND(cy - ks.y * 0.5f)},
                                         c.textSecondary.u32(), e.keys);
                            p.y += rowH;
                        }
                        if (shown) d->AddRect(top, {top.x + width, p.y}, c.borderPanel.u32(), m.radiusCard);
                        else ui::drawText(d, fonts().regular, m.fontUi + 0.5f, top, c.textMuted.u32(), "No shortcut matches.");
                        ImGui::SetCursorScreenPos(top);
                        ImGui::Dummy({width, std::max(p.y - top.y, 24.0f) + 8.0f});
                        ImGui::SetCursorScreenPos({top.x, top.y + std::max(p.y - top.y, 24.0f) + 8.0f});
                        ui::text("Shortcuts can't be changed yet.", fonts().regular, m.fontUi, c.textMuted.u32());
                    }, "keys keyboard shortcut hotkey"});

    // Scripting, External Tools
    textRow(4, "Script editor",
            "Command that opens scripts: {file} is the path, {line} and {col} the location of a Console error. "
            "Empty: the system default",
            &m_prefs.scriptEditor, "e.g. code -g {file}:{line}:{col}", "lua vscode editor ide line error");
    textRow(5, "Image editor", "Command that opens .png and .jpg files ({file} is the path). Empty: the system default",
            &m_prefs.imageEditor, "e.g. open -a Aseprite {file}", "png aseprite photoshop krita");

    // Source Control
    toggleRow(6, "Show Git status", "Branch and changed files in the status bar", &m_prefs.gitStatus, "git branch vcs");

    // Platforms & SDKs
    {
        std::vector<std::string> labels{"Platform default"};
        int cur = 0;
        for (const rhi::BackendInfo& b : rhi::registeredBackends()) {
            labels.push_back(b.name);
            if (b.name == m_prefs.rhi) cur = static_cast<int>(labels.size()) - 1;
        }
        rows.push_back({7, "Graphics backend", std::format("Used at next launch (now: {})", m_device->info().backend == rhi::Backend::Vulkan ? "vulkan" : "metal"),
                        comboWidth,
                        combo("##rhi", labels[static_cast<usize>(cur)], labels, cur,
                              [this, labels](int i) {
                                  m_prefs.rhi = i == 0 ? std::string() : labels[static_cast<usize>(i)];
                                  saveSettings();
                              }),
                        {}, "metal vulkan rhi gpu renderer"});
    }
    rows.push_back({7, "This computer", "What the editor and Play run on", [] { return 260.0f; },
                    [this, muted = c.textSecondary.u32()](ImVec2 at) { // it was in the top bar (D-313)
                        const std::string text = std::format("{} · {}", m_ctx.targetLabel, m_device->info().adapterName);
                        const float size = metrics().fontUi + 0.5f;
                        const ImVec2 ts = ui::textSize(fonts().regular, size, text);
                        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, size,
                                     {at.x + 260.0f - ts.x, IM_ROUND(at.y + (metrics().inputHeight - ts.y) * 0.5f)}, muted, text);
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
                        [] { return 260.0f; },
                        [this, providers, cur](ImVec2 at) {
                            ImGui::SetCursorScreenPos(at);
                            ImGui::SetNextItemWidth(260.0f);
                            if (ImGui::BeginCombo("##aiProvider", providers[static_cast<usize>(cur)].c_str())) {
                                for (int i = 0; i < 3; ++i)
                                    if (ImGui::Selectable(providers[static_cast<usize>(i)].c_str(), i == cur)) {
                                        m_prefs.aiProvider = kProviders[i];
                                        saveSettings();
                                        m_assistDirty = true;
                                    }
                                ImGui::EndCombo();
                            }
                        },
                        {}, "ai assist provider openai anthropic claude mock model"});
        // A cloud provider's rows: the model, the effort, the key.
        // The combos keep their ids as pointers, so ids are literals.
        const auto cloudRows = [&](const char* modelId, const char* effortId, const std::vector<std::string>& names,
                                   int current, const char* note,
                                   std::function<void(int)> pickModel, std::string* effort, const char* effortNote,
                                   const char* keyTitle, const char* keywords) {
            rows.push_back({10, "Model", note, comboWidth,
                            combo(modelId, names[static_cast<usize>(current)], names, current,
                                  [this, pickModel](int i) {
                                      pickModel(i);
                                      saveSettings();
                                      m_assistDirty = true;
                                  }),
                            {}, keywords});
            const std::vector<std::string> efforts{"Medium", "High"};
            const int level = *effort == "high" ? 1 : 0;
            rows.push_back({10, "Effort", effortNote, comboWidth,
                            combo(effortId, efforts[static_cast<usize>(level)], efforts, level,
                                  [this, effort](int i) {
                                      *effort = i == 1 ? "high" : "medium";
                                      saveSettings();
                                      m_assistDirty = true;
                                  }),
                            {}, "reasoning effort thinking"});
            rows.push_back({10, keyTitle, assistKeyStatus(), [] { return 400.0f; },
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
    const float contentX = o.x + sideW;
    ImGui::SetCursorScreenPos({contentX, o.y + barH});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bgWindow.u32());
    ImGui::BeginChild("##prefsContent", {W - sideW, H - barH}, ImGuiChildFlags_None);
    {
        const float maxW = 820.0f;
        const float x0 = contentX + 44.0f;
        const float width = std::min(maxW, W - sideW - 88.0f);
        ImDrawList* d = ImGui::GetWindowDrawList();
        ImGui::SetCursorScreenPos({x0, ImGui::GetCursorScreenPos().y + 28.0f});
        const bool searching = !query.empty();
        const char* title = searching ? "Search results" : kPages[m_prefsUi.page];
        ui::text(title, fonts().heading, 26.0f, c.textPrimary.u32());
        ImGui::SetCursorScreenPos({x0, ImGui::GetCursorScreenPos().y + 2.0f});
        ui::text(searching ? std::format("Settings matching \"{}\"", query) : std::string(kPageBlurbs[m_prefsUi.page]),
                 fonts().regular, m.fontUi + 1.5f, c.textSecondary.u32());
        ImGui::SetCursorScreenPos({x0, ImGui::GetCursorScreenPos().y + 18.0f});

        auto shortcutMatches = [&](std::string_view q) {
            bool any = false;
            std::function<void(const platform::MenuItem&, const std::string&)> walk = [&](const platform::MenuItem& item,
                                                                                            const std::string& menu) {
                for (const platform::MenuItem& child : item.children) walk(child, menu + " " + item.label);
                if (item.children.empty() && !item.shortcut.empty() && matches(q, menu + " " + item.label)) any = true;
            };
            for (const platform::MenuItem& top : m_menus) walk(top, {});
            return any || matches(q, "keyboard shortcuts keys");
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
        const float rowH = 64.0f;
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
            // A card of consecutive rows (same page).
            usize end = i;
            while (end < visible.size() && !visible[end]->block && visible[end]->page == r.page) ++end;
            const ImVec2 top{x0, ImGui::GetCursorScreenPos().y};
            const float cardH = rowH * static_cast<float>(end - i);
            d->AddRectFilled(top, {top.x + width, top.y + cardH}, c.bgPanel.u32(), m.radiusCard);
            d->AddRect(top, {top.x + width, top.y + cardH}, c.borderPanel.u32(), m.radiusCard);
            for (usize k = i; k < end; ++k) {
                const Row& row = *visible[k];
                const float y = top.y + rowH * static_cast<float>(k - i);
                if (k > i) d->AddLine({top.x + 1.0f, y}, {top.x + width - 1.0f, y}, c.borderPanel.u32());
                const float fs = m.fontUi + 1.5f;
                ui::drawText(d, fonts().semibold, fs, {top.x + 20.0f, y + 13.0f}, c.textPrimary.u32(), row.title);
                const float cw = row.width ? row.width() : 0.0f;
                ImGui::PushClipRect({top.x, y}, {top.x + width - cw - 36.0f, y + rowH}, true);
                ui::drawText(d, fonts().regular, m.fontUi + 0.5f, {top.x + 20.0f, y + 34.0f}, c.textMuted.u32(), row.description);
                ImGui::PopClipRect();
                ImGui::PushID(static_cast<int>(k));
                if (row.control) row.control({top.x + width - 20.0f - cw, y + (rowH - row.controlHeight) * 0.5f});
                ImGui::PopID();
            }
            ImGui::SetCursorScreenPos(top);
            ImGui::Dummy({width, cardH + 16.0f});
            i = end;
        }
        if (visible.empty()) ui::text("No settings match.", fonts().regular, m.fontUi + 1.0f, c.textMuted.u32());
        ImGui::Dummy({width, 32.0f});
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        if (m_prefsUi.search[0]) m_prefsUi.search[0] = 0;
        else close = true;
    }
    ImGui::End();
    if (close) {
        m_prefsUi.open = false;
        saveSettings();
    }
}

} // namespace ayana::editor
