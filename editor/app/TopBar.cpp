// The editor's single 40 pt top bar (STYLE.md section 5, D-313):
//
//   [traffic lights | logo + menus] Ayana  Project / Scene ▾
//                          [▶][❚❚][▶|]
//                                  [search] [AI] [history] [Layout ▾] [– □ ×]
//
// macOS keeps the native traffic lights (integrated title bar) and the menus in
// the system menu bar; Windows / Linux use a borderless window with the menus
// inline and our own window buttons. Also: layouts and panel areas.

#include "../panels/GamePanel.h"
#include "../panels/Panel.h"
#include "../panels/UiDesignerPanel.h"
#include "EditorApp.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace ayana::editor {

namespace {

constexpr ImGuiWindowFlags kTopBarFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollWithMouse |
                                          ImGuiWindowFlags_NoNavFocus;

// A square icon button in the bar: no frame, hover background, optional pressed state.
bool barIconButton(const char* id, const char* icon, const char* tooltip, bool active = false, bool disabled = false) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float s = m.topBarControl;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, {s, s}) && !disabled;
    const bool hovered = ImGui::IsItemHovered() && !disabled;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active) dl->AddRectFilled(p, {p.x + s, p.y + s}, c.bgSelected.u32(), m.radiusButton);
    else if (hovered) dl->AddRectFilled(p, {p.x + s, p.y + s}, c.bgHover.u32(), m.radiusButton);
    const ImU32 col = disabled ? c.textFaint.u32() : active ? c.accentText.u32() : hovered ? c.textPrimary.u32()
                                                                                          : c.textSecondary.u32();
    ui::drawIcon(dl, icon, {p.x + s * 0.5f, p.y + s * 0.5f}, m.iconTopBar, col);
    if (tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayNormal))
        ImGui::SetTooltip("%s", tooltip);
    return pressed;
}

std::string shortcut(bool mac, const char* macText, const char* otherText) { return mac ? macText : otherText; }

} // namespace

void EditorApp::drawTopBar() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float barH = m.topBarHeight, ctrlH = m.topBarControl;
    const float fs = m.fontTopBar;
    const float width = vp->Size.x;
    const bool mac = m_nativeMenus || m_integratedTitle;
    const bool haveMenus = !m_nativeMenus; // menus drawn in the bar (Windows / Linux)

    // Responsive levels (STYLE.md section 5): the window width sets the minimum
    // level (< 1200: compact, < 900: narrow); the bar then steps further down
    // until its three groups fit.
    //   0 full · 1 no scene name, the Layout button is its icon · 2 menus behind ☰ · 3 the "A" instead of the logo
    constexpr float kWordmarkH = 21.0f, kWordmarkW = kWordmarkH * 832.0f / 240.0f; // as in the Hub (D-309)
    constexpr float kPlayW = 36.0f;                                                 // each of Play, Pause and Step
    // As close to the window buttons as in the Hub (D-309).
    const float inset = m_integratedTitle ? m_window->titleBarLeftInset() / m_imgui->scale() : 0.0f;
    const float logoX = inset > 0.0f ? inset - 17.5f : 12.0f;
    std::string layoutName = m_currentLayout;
    if (const auto textW = [&](const std::string& t) { return ui::textSize(fonts().regular, fs, t).x; }; textW(layoutName) > 130.0f) {
        while (!layoutName.empty() && textW(layoutName + "…") > 130.0f) {
            while ((static_cast<unsigned char>(layoutName.back()) & 0xC0) == 0x80 && layoutName.size() > 1) layoutName.pop_back();
            layoutName.pop_back(); // whole UTF-8 characters
        }
        layoutName += "…";
    }
    const auto layoutWidth = [&](int level) {
        return 8.0f + 16.0f + (level >= 1 ? 0.0f : 8.0f + ui::textSize(fonts().regular, fs, layoutName).x) + 22.0f;
    };
    auto groupWidths = [&](int level) {
        float left = logoX + (level >= 3 ? m.logoSize : kWordmarkW) + 14.0f;
        if (haveMenus) left += level >= 2 ? ctrlH + 16.0f : m_menusWidth + 24.0f;
        const std::string sceneLabel = level >= 1 ? std::string() : " / " + m_ctx.sceneFile + (m_ctx.sceneDirty ? " •" : "");
        left += 8.0f + ui::textSize(fonts().semibold, fs + 0.5f, m_ctx.projectName).x +
                ui::textSize(fonts().regular, fs, sceneLabel).x + 28.0f;
        const float right = (m_customChrome ? 3.0f * m.windowButtonWidth : 0.0f) + 12.0f + layoutWidth(level) + 6.0f +
                            3.0f * (ctrlH + 2.0f);
        return std::array<float, 3>{left, 3.0f * kPlayW, right};
    };
    int level = width < m.topBarNarrowWidth ? 3 : width < m.topBarCompactWidth ? 1 : 0;
    for (; level < 3; ++level) {
        if (level == 2 && !haveMenus) continue;
        const auto w = groupWidths(level);
        if (w[0] + w[1] + w[2] + 32.0f <= width) break;
    }
    if (m_options.debugTopBarLevel >= 0) level = ImClamp(m_options.debugTopBarLevel, 0, 3);
    const bool compact = level >= 1;                 // no scene name, no layout name
    const bool menuButton = haveMenus && level >= 2; // menus behind the menu button
    const bool narrow = level >= 3;                  // the "A"
    const bool inlineMenus = haveMenus && !menuButton;
    const ImU32 barBg = m_ctx.playing && m_prefs.tintWhilePlaying ? c.playChrome.u32() : c.bgWindow.u32();
    ui::setMenuMotion(hubMotionOn() && !m_prefs.reduceMotion);

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10.0f, (barH - fs) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, barBg);
    ImGui::PushStyleColor(ImGuiCol_MenuBarBg, barBg);
    ImGui::PushFont(fonts().regular, fs);
    const bool open = ImGui::BeginViewportSideBar("##TopBar", vp, ImGuiDir_Up, barH,
                                                  kTopBarFlags | (inlineMenus ? ImGuiWindowFlags_MenuBar : 0));
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    if (!open) {
        ImGui::PopFont();
        ImGui::End();
        return;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetWindowPos();
    const float cy = o.y + barH * 0.5f;
    const float ctrlY = IM_ROUND(cy - ctrlH * 0.5f);
    std::vector<ImRect> controls; // everything that isn't window-drag space
    auto lastItem = [&] { controls.emplace_back(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()); };
    // With a menu bar the whole bar *is* the menu bar, which ImGui clips out of
    // the window's content: draw everything under a full-bar clip rect.
    ImGui::PushClipRect(o, {o.x + width, o.y + barH}, false);

    // --- Left: [traffic lights] logo, [menus | menu button], project / scene ---
    float x = o.x + logoX;
    if (narrow) {
        drawLogo(dl, {x, IM_ROUND(cy - m.logoSize * 0.5f)}, m.logoSize);
        x += m.logoSize + 14.0f;
    } else {
        drawWordmark(dl, {x, IM_ROUND(cy - kWordmarkH * 0.5f)}, kWordmarkH);
        x += kWordmarkW + 14.0f;
    }
    if (inlineMenus && ImGui::BeginMenuBar()) {
        const float menusX = x - 6.0f;
        ImGui::SetCursorScreenPos({menusX, o.y});
        ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset = IM_ROUND((barH - ImGui::GetFontSize()) * 0.5f); // in the bar's middle
        ImGui::PushStyleColor(ImGuiCol_Text, c.textPrimary.u32());
        drawImGuiMenus(false);
        ImGui::PopStyleColor();
        x = ImGui::GetCursorScreenPos().x + 6.0f;
        m_menusWidth = x - menusX;
        controls.emplace_back(ImVec2{menusX, o.y}, ImVec2{x, o.y + barH});
        ImGui::EndMenuBar();
    } else if (menuButton) {
        ImGui::SetCursorScreenPos({x - 6.0f, ctrlY});
        if (barIconButton("##menus", icons::kMenu, "Menu")) ImGui::OpenPopup("##menuPopup");
        lastItem();
        x += ctrlH - 2.0f;
        ImGui::SetNextWindowPos({ImGui::GetItemRectMin().x, o.y + barH + 2.0f});
        if (ui::beginPopup("##menuPopup")) {
            drawImGuiMenus(true);
            ui::endPopup();
        }
    }
    if (haveMenus) {
        // Separator between the menus and the project switcher.
        dl->AddLine({x + 2.0f, cy - 8.0f}, {x + 2.0f, cy + 8.0f}, c.borderPanel.u32());
        x += 12.0f;
    }

    // Project / scene switcher: "Sandbox / Main.scene ▾" (compact: "Sandbox ▾").
    ImVec2 projectMenuPos, layoutMenuPos;
    {
        const std::string& proj = m_ctx.projectName;
        const std::string scene = compact ? std::string() : m_ctx.sceneFile + (m_ctx.sceneDirty ? " •" : "");
        const ImVec2 ps = ui::textSize(fonts().semibold, fs + 0.5f, proj);
        const ImVec2 ss = scene.empty() ? ImVec2{} : ui::textSize(fonts().regular, fs, " / " + scene);
        const float w = 8.0f + ps.x + ss.x + 8.0f + 12.0f + 8.0f;
        ImGui::SetCursorScreenPos({x - 8.0f, ctrlY});
        if (ImGui::InvisibleButton("##project", {w, ctrlH})) ImGui::OpenPopup("##projectMenu");
        lastItem();
        ui::debugRect("bar.project");
        projectMenuPos = {x - 8.0f, o.y + barH + 4.0f};
        const bool hovered = ImGui::IsItemHovered();
        if (hovered || ImGui::IsPopupOpen("##projectMenu")) dl->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), c.bgHover.u32(), m.radiusButton);
        float tx = x;
        ui::drawText(dl, fonts().semibold, fs + 0.5f, {tx, IM_ROUND(cy - ps.y * 0.5f)}, c.textPrimary.u32(), proj);
        tx += ps.x;
        if (!scene.empty()) {
            const ImVec2 sl = ui::textSize(fonts().regular, fs, " / ");
            ui::drawText(dl, fonts().regular, fs, {tx, IM_ROUND(cy - sl.y * 0.5f)}, c.textFaint.u32(), " / ");
            ui::drawText(dl, fonts().regular, fs, {tx + sl.x, IM_ROUND(cy - sl.y * 0.5f)}, c.textSecondary.u32(), scene);
            tx += ss.x;
        }
        ui::drawIcon(dl, icons::kChevronDown, {tx + 14.0f, cy}, 12.0f, c.textSecondary.u32());
        x += w - 8.0f;
        if (hovered && !ui::anyPopupOpen())
            ImGui::SetTooltip("%s", m_project ? m_project->root.string().c_str() : "Project and scene");
    }
    const float leftEnd = x;

    // --- Right (laid out first so the center can avoid it): window buttons, Layout, history, AI, search ---
    float right = o.x + width;
    if (m_customChrome) {
        drawWindowButtons({right, o.y}, controls);
        right -= 3.0f * m.windowButtonWidth;
    }
    right -= 12.0f;
    {
        // The current layout and its menu.
        const float w = layoutWidth(level);
        const ImVec2 p0{right - w, ctrlY}, p1{right, ctrlY + ctrlH};
        ImGui::SetCursorScreenPos(p0);
        if (ImGui::InvisibleButton("##layout", {w, ctrlH})) ImGui::OpenPopup("##layoutMenu");
        lastItem();
        ui::debugRect("bar.layout");
        layoutMenuPos = {p1.x, o.y + barH + 4.0f};
        const bool hovered = ImGui::IsItemHovered(), on = hovered || ImGui::IsPopupOpen("##layoutMenu");
        dl->AddRectFilled(p0, p1, on ? c.bgHover.u32() : c.bgRaised.u32(), m.radiusButton);
        dl->AddRect(p0, p1, c.borderControl.u32(), m.radiusButton);
        ui::drawIcon(dl, icons::kLayoutTemplate, {p0.x + 16.0f, cy}, m.iconTopBar - 1.0f, c.textSecondary.u32());
        if (!compact) {
            const ImVec2 ts = ui::textSize(fonts().regular, fs, layoutName);
            ui::drawText(dl, fonts().regular, fs, {p0.x + 32.0f, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), layoutName);
        }
        ui::drawIcon(dl, icons::kChevronDown, {p1.x - 13.0f, cy}, 12.0f, c.textSecondary.u32());
        if (hovered && !ui::anyPopupOpen()) ImGui::SetTooltip("Layout: %s", m_currentLayout.c_str());
        right = p0.x - 6.0f;
    }
    {
        const auto button = [&](const char* id, const char* icon, const char* tip, const char* rect) {
            right -= ctrlH;
            ImGui::SetCursorScreenPos({right, ctrlY});
            const bool pressed = barIconButton(id, icon, tip);
            lastItem();
            ui::debugRect(rect);
            right -= 2.0f;
            return pressed;
        };
        const float historyRight = right;
        if (button("##history", icons::kHistory, "Undo History", "bar.history"))
            openFloatingPanel("History", {historyRight, o.y + barH + 8.0f}, {300.0f, 420.0f});
        if (button("##ai", icons::kSparkles, "Assist (AI)", "bar.ai")) showPanel("Assist");
        const std::string searchTip = "Search (" + shortcut(mac, "⌘K", "Ctrl+K") + ")";
        if (button("##search", icons::kSearch, searchTip.c_str(), "bar.search")) {
            m_searchActivated = true;
            openPalette(); // (D-039)
        }
        m_searchRect = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    }
    const float rightStart = right;

    // --- Center: Play, Pause and Step on one gray, as in Unity (D-313). The accent marks what's on: Play shows Stop on it
    //     while playing, and Pause is on it while paused.
    {
        const float groupW = 3.0f * kPlayW;
        // Centered on the window; if that collides, centered in the free space between the sides.
        float gx = o.x + (width - groupW) * 0.5f;
        if (gx < leftEnd + 16.0f || gx + groupW > rightStart - 16.0f)
            gx = leftEnd + ImMax(16.0f, (rightStart - leftEnd - groupW) * 0.5f);
        gx = IM_ROUND(gx);
        dl->AddRectFilled({gx, ctrlY}, {gx + groupW, ctrlY + ctrlH}, c.playGroup.u32(), m.radiusButton);
        // Draws one button's background and returns whether it was pressed; `icon` gets its color.
        const auto button = [&](int i, const char* id, const char* rect, bool on, bool enabled, const std::string& tip, ImU32& icon) {
            const ImVec2 p0{gx + kPlayW * static_cast<float>(i), ctrlY}, p1{p0.x + kPlayW, ctrlY + ctrlH};
            ImGui::SetCursorScreenPos(p0);
            const bool pressed = ImGui::InvisibleButton(id, {kPlayW, ctrlH}) && enabled;
            const bool hovered = ImGui::IsItemHovered();
            lastItem();
            ui::debugRect(rect);
            const ImDrawFlags corners = i == 0 ? ImDrawFlags_RoundLeft : i == 2 ? ImDrawFlags_RoundRight : ImDrawFlags_RoundNone;
            if (on) dl->AddRectFilled(p0, p1, c.brand.u32(), m.radiusButton, corners);
            else if (hovered && enabled) dl->AddRectFilled(p0, p1, c.playGroupHover.u32(), m.radiusButton, corners);
            icon = on ? c.playGroupOnIcon.u32() : c.playGroupIcon.withAlpha(enabled ? 1.0f : 0.45f).u32();
            if (hovered && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", tip.c_str());
            return pressed;
        };
        const auto middle = [&](int i) { return ImVec2{gx + kPlayW * (static_cast<float>(i) + 0.5f), cy}; };
        ImU32 icon = 0;
        const bool playing = m_ctx.playing, waiting = m_waitingPlay != WaitingPlay::No;
        if (button(0, "##play", "bar.play", playing, true, (playing ? "Stop (" : waiting ? "Play starts when the scripts are compiled. Press again to cancel (" : m_ctx.playWith > 1 ? "Play with " + std::to_string(m_ctx.playWith) + " players (" : "Play (") + shortcut(mac, "⌘P", "Ctrl+P") + ")", icon))
            playing ? stop() : askPlay();
        const ImVec2 ic = middle(0);
        if (playing) dl->AddRectFilled({ic.x - 5.0f, ic.y - 5.0f}, {ic.x + 5.0f, ic.y + 5.0f}, icon, 1.0f);
        else if (waiting) ui::drawIcon(dl, icons::kLoaderCircle, ic, m.iconSize, icon);
        else dl->AddTriangleFilled({ic.x - 4.5f, ic.y - 6.0f}, {ic.x - 4.5f, ic.y + 6.0f}, {ic.x + 6.0f, ic.y}, icon);
        if (button(1, "##pause", "bar.pause", m_ctx.playing && m_ctx.paused, m_ctx.playing,
                   (m_ctx.paused ? "Resume (" : "Pause (") + shortcut(mac, "⇧⌘P", "Ctrl+Shift+P") + ")", icon))
            togglePause();
        const ImVec2 pc = middle(1);
        for (const float side : {-3.5f, 3.5f})
            dl->AddRectFilled({pc.x + side - 1.5f, pc.y - 5.5f}, {pc.x + side + 1.5f, pc.y + 5.5f}, icon, 0.5f);
        if (button(2, "##step", "bar.step", false, true, "Step Frame (" + shortcut(mac, "⌥⌘P", "Ctrl+Alt+P") + ")", icon)) stepFrame();
        const ImVec2 sc = middle(2);
        dl->AddTriangleFilled({sc.x - 5.5f, sc.y - 5.5f}, {sc.x - 5.5f, sc.y + 5.5f}, {sc.x + 3.0f, sc.y}, icon);
        dl->AddRectFilled({sc.x + 3.5f, sc.y - 5.5f}, {sc.x + 6.0f, sc.y + 5.5f}, icon, 0.5f);
        for (const float i : {1.0f, 2.0f}) {
            const float lx = gx + kPlayW * i;
            dl->AddLine({lx, ctrlY}, {lx, ctrlY + ctrlH}, barBg);
        }
    }

    // --- Popups ---
    drawProjectMenu(projectMenuPos);
    drawLayoutMenu(layoutMenuPos);
    // Bottom hairline.
    dl->AddLine({o.x, o.y + barH - 0.5f}, {o.x + width, o.y + barH - 0.5f}, c.borderPanel.u32());

    // Empty space drags the window; double-click maximizes / zooms (macOS: handled by AppKit).
    if (m_integratedTitle || m_customChrome) {
        std::vector<platform::RectF> rects;
        for (const ImRect& r : controls) rects.push_back({r.Min.x - o.x, r.Min.y - o.y, r.GetWidth(), r.GetHeight()});
        setTitleDragRegion({0.0f, 0.0f, width, barH}, rects);
    }
    if (m_customChrome && ImGui::IsWindowHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        const bool overControl = std::any_of(controls.begin(), controls.end(), [&](const ImRect& r) { return r.Contains(mp); });
        if (!overControl) m_window->toggleMaximize(); // where the OS didn't already handle it
    }
    ImGui::PopClipRect();
    ImGui::PopFont();
    ImGui::End();
}

// The project / scene button's menu, with the look of the Hub's menus (D-313): the scene, the project, then other projects.
void EditorApp::drawProjectMenu(ImVec2 pos) {
    const bool mac = m_nativeMenus || m_integratedTitle;
    ImGui::SetNextWindowPos(pos, ImGuiCond_Appearing);
    if (!ui::beginPopup("##projectMenu", 240.0f)) return;
    const std::string current = sceneAssetPath();
    std::vector<std::string> scenes;
    if (m_assets.isOpen())
        for (const assets::AssetInfo* a : m_assets.all())
            if (a->type == assets::AssetType::Scene) scenes.push_back(a->path);
    if (ui::beginMenu("Switch Scene", !scenes.empty(), icons::kLayers)) {
        for (const std::string& path : scenes)
            if (ui::iconMenuItem(nullptr, path.c_str(), nullptr, path == current) && path != current)
                openScene(m_assets.absolutePath(path).string());
        ui::endMenu();
    }
    if (ui::iconMenuItem(icons::kPlus, "New Scene", shortcut(mac, "⌘N", "Ctrl+N").c_str())) newScene();
    if (ui::iconMenuItem(icons::kFolderOpen, "Open Scene...", shortcut(mac, "⌘O", "Ctrl+O").c_str())) openSceneDialog();
    if (ui::iconMenuItem(icons::kSave, "Save Scene", shortcut(mac, "⌘S", "Ctrl+S").c_str(), false, !m_ctx.playing)) saveScene();
    if (ui::iconMenuItem(icons::kCopy, "Save Scene As...", shortcut(mac, "⇧⌘S", "Ctrl+Shift+S").c_str(), false, !m_ctx.playing)) saveSceneAs();
    ui::menuSeparator();
    if (ui::iconMenuItem(icons::kSettings, "Project Settings...", nullptr, false, m_project.has_value())) m_projectUi.open = true;
    if (ui::iconMenuItem(icons::kHammer, "Build Game...", nullptr, false, m_project.has_value())) m_buildUi.open = true;
    if (ui::iconMenuItem(icons::kFolder, ui::revealLabel(), nullptr, false, m_project.has_value()))
        m_platform->revealInFileManager(m_project->root.string());
    ui::menuSeparator();
    if (ui::beginMenu("Switch Project", true, icons::kHistory)) { // the most recent others
        int shown = 0;
        for (const assets::RecentProjects::Entry& e : m_recent.entries()) {
            if (shown == 8) break;
            if (m_project && e.path == m_project->root) continue;
            ++shown;
            const std::string label = e.path.filename().string() + "##" + e.path.string();
            if (ui::iconMenuItem(nullptr, label.c_str())) {
                const std::filesystem::path dir = e.path;
                confirmDiscard([this, dir] { openProjectFromHub(dir); });
            }
        }
        if (shown) ui::menuSeparator();
        if (ui::iconMenuItem(icons::kFolderOpen, "Open Project...")) openProjectDialog();
        ui::endMenu();
    }
    if (ui::iconMenuItem(icons::kLayoutGrid, "Project Hub")) showHub();
    ui::endPopup();
}

// The Layout button's menu (D-313): the layouts, the current one checked, and what can be done with them.
void EditorApp::drawLayoutMenu(ImVec2 topRight) {
    ImGui::SetNextWindowPos(topRight, ImGuiCond_Appearing, {1.0f, 0.0f});
    if (!ui::beginPopup("##layoutMenu", 220.0f)) return;
    const auto choice = [this](const std::string& name) {
        if (ui::iconMenuItem(nullptr, name.c_str(), nullptr, name == m_currentLayout)) requestLayout(name);
    };
    for (const std::string& name : builtinLayoutNames()) choice(name);
    const std::vector<std::string> user = m_layoutStore.userLayouts();
    if (!user.empty()) ui::menuSeparator();
    for (const std::string& name : user) choice(name);
    ui::menuSeparator();
    if (ui::iconMenuItem(icons::kSave, "Save Layout...")) m_openSaveLayout = true;
    if (ui::iconMenuItem(icons::kUpload, "Save Layout to File...")) saveLayoutToFile();
    if (ui::iconMenuItem(icons::kFolderOpen, "Load Layout from File...")) loadLayoutFromFile();
    if (ui::beginMenu("Delete Layout", !user.empty(), icons::kTrash)) {
        for (const std::string& name : user)
            if (ui::iconMenuItem(nullptr, name.c_str())) m_deleteLayout = name;
        ui::endMenu();
    }
    if (ui::iconMenuItem(icons::kRotateCw, "Reset All Layouts...")) m_resetAllLayouts = true;
    ui::endPopup();
}

// Minimize / maximize-restore / close, flush with the top-right corner (Windows / Linux).
void EditorApp::drawWindowButtons(ImVec2 topRight, std::vector<ImRect>& controls) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float w = m.windowButtonWidth, h = m.topBarHeight;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    struct Button {
        const char* id;
        const char* icon;
        const char* tip;
    };
    const bool maximized = m_window->isMaximized();
    const Button buttons[3] = {{"##minimize", icons::kMinus, "Minimize"},
                               {"##maximize", maximized ? icons::kCopy : icons::kSquare, maximized ? "Restore" : "Maximize"},
                               {"##close", icons::kX, "Close"}};
    for (int i = 0; i < 3; ++i) {
        const ImVec2 p{topRight.x - w * static_cast<float>(3 - i), topRight.y};
        ImGui::SetCursorScreenPos(p);
        const bool pressed = ImGui::InvisibleButton(buttons[i].id, {w, h});
        const bool hovered = ImGui::IsItemHovered();
        controls.emplace_back(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        const bool isClose = i == 2;
        if (hovered) dl->AddRectFilled(p, {p.x + w, p.y + h}, isClose ? c.windowCloseHover.u32() : c.bgHover.u32());
        const ImU32 col = hovered && isClose ? c.windowCloseHoverText.u32() : c.textSecondary.u32();
        ui::drawIcon(dl, buttons[i].icon, {p.x + w * 0.5f, p.y + h * 0.5f}, i == 1 ? 12.0f : 14.0f, col);
        if (hovered) ImGui::SetTooltip("%s", buttons[i].tip);
        if (!pressed) continue;
        if (i == 0) m_window->minimize();
        else if (i == 1) m_window->toggleMaximize();
        else requestQuit();
    }
}

// --- Layouts and panel areas ------------------------------------------------------------

std::vector<std::string> EditorApp::panelIds() const {
    std::vector<std::string> ids;
    for (const auto& p : m_panels) ids.emplace_back(p->id());
    return ids;
}

std::vector<std::string> EditorApp::closedPanelIds() const {
    std::vector<std::string> ids;
    for (const auto& p : m_panels)
        if (!p->open) ids.emplace_back(p->id());
    return ids;
}

void EditorApp::requestLayout(const std::string& name) {
    m_pendingLayout = name;
}

void EditorApp::saveCurrentLayoutAs(const std::string& name) {
    Layout layout = captureLayout(m_dockspace, panelIds(), closedPanelIds());
    layout.name = name;
    if (!m_layoutStore.save(layout)) {
        log::error("Couldn't save layout '{}'", name);
        return;
    }
    m_currentLayout = name;
    saveSettings();
    rebuildMenus();
    log::info("Saved layout '{}'", name);
}

void EditorApp::saveLayoutToFile() {
    const std::string name = m_currentLayout + ".layout";
    m_platform->showSaveFileDialog(m_window.get(), {{"Ayana layout", "layout"}}, name, [this](std::vector<std::string> paths) {
        if (!paths.empty()) writeLayoutFile(paths.front());
    });
}

void EditorApp::loadLayoutFromFile() {
    m_platform->showOpenFileDialog(m_window.get(), {{"Ayana layout", "layout"}}, {}, false, [this](std::vector<std::string> paths) {
        if (!paths.empty()) readLayoutFile(paths.front());
    });
}

bool EditorApp::writeLayoutFile(std::filesystem::path file) {
    if (file.extension() != ".layout") file += ".layout";
    std::ofstream f(file);
    f << serializeLayout(captureLayout(m_dockspace, panelIds(), closedPanelIds()));
    f.close();
    if (!f) {
        log::error("Couldn't save the layout to {}", file.string());
        return false;
    }
    log::info("Saved the layout to {}", file.string());
    return true;
}

bool EditorApp::readLayoutFile(const std::filesystem::path& file) {
    std::ifstream f(file);
    std::ostringstream text;
    text << f.rdbuf();
    std::optional<Layout> layout = f ? parseLayout(text.str()) : std::nullopt;
    if (!layout) {
        log::error("{} isn't an Ayana layout", file.string());
        return false;
    }
    // It joins the saved layouts under the file's name; one that's there already stays.
    const std::string base = file.stem().string();
    const std::vector<std::string> user = m_layoutStore.userLayouts();
    const auto taken = [&](const std::string& n) {
        return LayoutStore::isBuiltin(n) || std::find(user.begin(), user.end(), n) != user.end();
    };
    layout->name = base;
    for (int i = 2; taken(layout->name); ++i) layout->name = base + " " + std::to_string(i);
    if (!m_layoutStore.save(*layout)) {
        log::error("Couldn't save layout '{}'", layout->name);
        return false;
    }
    log::info("Loaded layout '{}'", layout->name);
    requestLayout(layout->name);
    rebuildMenus();
    return true;
}

void EditorApp::deleteLayout(const std::string& name) {
    if (!m_layoutStore.remove(name)) return;
    if (m_currentLayout == name) m_currentLayout = "Default";
    saveSettings();
    rebuildMenus();
    log::info("Deleted layout '{}'", name);
}

void EditorApp::resetAllLayouts() {
    for (const std::string& name : m_layoutStore.userLayouts()) m_layoutStore.remove(name);
    m_layoutBeforeUi.reset(); // the UI workspace's and what it goes back to, too
    m_uiLayout.reset();
    requestLayout("Default");
    rebuildMenus();
    log::info("All layouts reset");
}

int EditorApp::panelArea(const Panel& panel) const {
    // Closed panels have no dock node but remember its id (window or saved settings).
    ImGuiID dockId = 0;
    if (const ImGuiWindow* w = ImGui::FindWindowByName(panel.windowId().c_str())) dockId = w->DockId;
    else if (const ImGuiWindowSettings* ws = ImGui::FindWindowSettingsByID(ImHashStr(panel.windowId().c_str())))
        dockId = ws->DockId;
    const ImGuiDockNode* node = dockId ? ImGui::DockBuilderGetNode(dockId) : nullptr;
    const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(m_dockspace);
    if (!node || !central || node == central) return -1;
    const ImGuiDockNode* root = node;
    while (root->ParentNode) root = root->ParentNode;
    if (root->ID != m_dockspace) return -1; // floating
    const ImVec2 p = node->Pos, s = node->Size;
    const ImVec2 cp = central->Pos, cs = central->Size;
    if (p.y >= cp.y + cs.y - 1.0f) return 1; // below the viewport
    if (p.x + s.x <= cp.x + 1.0f) return 0;  // left of it
    if (p.x >= cp.x + cs.x - 1.0f) return 2; // right of it
    return -1;                               // above / sharing the viewport's column: not an area
}

void EditorApp::assignHiddenPanels() {
    for (int area = 0; area < 3; ++area) {
        std::vector<std::string>& hidden = m_hiddenPanels[static_cast<usize>(area)];
        hidden.clear();
        bool anyOpen = false;
        for (auto& p : m_panels)
            if (panelArea(*p) == area) {
                if (p->open) anyOpen = true;
                else hidden.emplace_back(p->id());
            }
        if (anyOpen) hidden.clear(); // only a fully closed area counts as hidden
    }
}

bool EditorApp::panelAreaVisible(int area) const {
    const std::vector<std::string>& hidden = m_hiddenPanels[static_cast<usize>(area)];
    if (hidden.empty()) return true;
    for (const auto& p : m_panels)
        if (p->open && panelArea(*p) == area) return true;
    return false;
}

void EditorApp::togglePanelArea(int area) {
    std::vector<std::string>& hidden = m_hiddenPanels[static_cast<usize>(area)];
    if (!panelAreaVisible(area)) { // show: reopen exactly what was hidden (ImGui re-docks them in place)
        for (auto& p : m_panels)
            if (std::find(hidden.begin(), hidden.end(), p->id()) != hidden.end()) p->open = true;
        hidden.clear();
        return;
    }
    hidden.clear();
    for (auto& p : m_panels)
        if (p->open && panelArea(*p) == area) hidden.emplace_back(p->id());
    for (auto& p : m_panels)
        if (std::find(hidden.begin(), hidden.end(), p->id()) != hidden.end()) p->open = false;
}

std::vector<std::string> EditorApp::selectedTabs() const {
    const auto floating = [this](const Panel& p) {
        const ImGuiWindow* w = ImGui::FindWindowByName(p.windowId().c_str());
        ImGuiDockNode* node = w ? w->DockNode : nullptr;
        return w && (node ? ImGui::DockNodeGetRootNode(node)->ID != m_dockspace : w->DockId == 0);
    };
    std::vector<std::string> sides, central;
    for (const auto& p : m_panels)
        if (p->open && p->tabSelected()) (panelArea(*p) < 0 && !floating(*p) ? central : sides).emplace_back(p->id());
    sides.insert(sides.end(), central.begin(), central.end()); // last: the viewport keeps the keyboard focus
    return sides;
}

void EditorApp::toggleFocusMode() {
    // The selected tabs stay selected: hiding the side areas changed the dock tree, and ImGui then selected the
    // central area's last tab (the UI Designer), which also switched to the UI workspace when the mode ended (D-156).
    const std::vector<std::string> selected = selectedTabs();
    if (!m_focusMode) m_focusModeSelected = selected;
    const std::vector<std::string> keep = m_focusMode ? m_focusModeSelected : selected;
    if (!m_focusMode) {
        for (int a = 0; a < 3; ++a) {
            m_focusModeHid[static_cast<usize>(a)] = panelAreaVisible(a) && std::ranges::any_of(m_panels, [&](const auto& p) {
                return p->open && panelArea(*p) == a;
            });
            if (m_focusModeHid[static_cast<usize>(a)]) togglePanelArea(a);
        }
        m_focusMode = true;
    } else {
        for (int a = 0; a < 3; ++a)
            if (m_focusModeHid[static_cast<usize>(a)] && !panelAreaVisible(a)) togglePanelArea(a);
        m_focusMode = false;
    }
    m_focusPanels.clear();
    for (const std::string& id : keep)
        if (std::ranges::any_of(m_panels, [&](const auto& p) { return p->open && p->id() == id; })) m_focusPanels.push_back(id);
    m_focusFrames = 3;
    log::info("Focus mode {}", m_focusMode ? "on" : "off");
}

void EditorApp::toggleFullscreenPanel() {
    if (m_fullscreenRestore) { // back to the layout from before
        m_pendingLayoutData = std::move(m_fullscreenRestore);
        m_fullscreenRestore.reset();
        m_hiddenPanels = m_fullscreenHidden;
        m_focusPanels = {m_fullscreenPanel};
        m_focusFrames = 3;
        m_fullscreenPanel.clear();
        return;
    }
    // The panel under the mouse, else the focused one, else the viewport.
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiWindow* hovered = g.HoveredWindow ? g.HoveredWindow->RootWindow : nullptr;
    const ImGuiWindow* focused = g.NavWindow ? g.NavWindow->RootWindow : nullptr;
    std::string target;
    for (const ImGuiWindow* w : {hovered, focused}) {
        if (!w || !target.empty()) continue;
        for (const auto& p : m_panels)
            if (p->open && ImGui::FindWindowByName(p->windowId().c_str()) == w) target = p->id();
    }
    if (target.empty()) target = m_ctx.dimension == 1 || !m_ctx.playing ? "Scene" : "Game";
    std::vector<std::string> closed = closedPanelIds();
    Layout restore = captureLayout(m_dockspace, panelIds(), closed);
    restore.name = m_currentLayout;
    Layout full;
    full.name = m_currentLayout;
    full.root.panels = {target};
    full.root.selected = target;
    full.root.central = true;
    for (const auto& p : m_panels)
        if (p->id() != target) full.closed.emplace_back(p->id());
    m_fullscreenHidden = m_hiddenPanels;
    m_fullscreenRestore = std::move(restore);
    m_fullscreenPanel = target;
    m_pendingLayoutData = std::move(full);
    m_focusPanels = {target};
    m_focusFrames = 3;
    log::info("Fullscreen panel: {}", target);
}

void EditorApp::updateUiWorkspace() {
    // Not while a layout is being applied or focused, nor in Fullscreen Panel or Focus Mode. Nor in the first frames:
    // started from a saved layout, the dock's tabs haven't been laid out yet and every panel still counts as the
    // selected tab, which switched the editor to the UI workspace on every start (D-156).
    if (!m_layoutBuilt || m_dockFrames < 3 || m_focusFrames > 0 || !m_pendingLayout.empty() || m_pendingLayoutData || m_fullscreenRestore ||
        m_focusMode || !m_uiDesigner)
        return;
    const bool designer = m_uiDesigner->open && m_uiDesigner->tabSelected();
    if (designer == m_uiWorkspace) return;
    Layout now = captureLayout(m_dockspace, panelIds(), closedPanelIds());
    if (designer) {
        now.name = m_currentLayout;
        // (Layouts own their trees: copied through their text form.)
        Layout ui = m_uiLayout ? parseLayout(serializeLayout(*m_uiLayout)).value_or(builtinLayout("UI")) : builtinLayout("UI");
        ui.name = "UI";
        keepFloating(ui, now); // undocked panels stay where they are
        keepSideSizes(ui, now); // and the areas around the viewport as large as they are (D-389)
        m_layoutBeforeUi = std::move(now);
        selectCentralTab(ui, "UiDesigner");
        m_pendingLayoutData = std::move(ui);
    } else {
        now.name = "UI";
        Layout back = m_layoutBeforeUi ? parseLayout(serializeLayout(*m_layoutBeforeUi)).value_or(builtinLayout(m_currentLayout))
                                       : builtinLayout(m_currentLayout);
        back.name = m_currentLayout;
        keepFloating(back, now);
        keepSideSizes(back, now);
        m_uiLayout = std::move(now);
        // (In "2 by 3" the Game view has a place of its own.)
        if (!(m_gamePanel && m_gamePanel->tabSelected() && selectCentralTab(back, "Game"))) selectCentralTab(back, "Scene");
        m_pendingLayoutData = std::move(back);
    }
    m_uiWorkspace = designer;
    m_ctx.uiWorkspace = designer;
}

void EditorApp::showPanel(const std::string& id) {
    for (auto& p : m_panels)
        if (p->id() == id) p->open = true;
    for (auto& hidden : m_hiddenPanels) std::erase(hidden, id);
    m_focusPanels = {id};
    m_focusFrames = 2;
}

void EditorApp::drawLayoutDialogs() {
    const ThemeMetrics& m = metrics();
    if (m_openSaveLayout) {
        ImGui::OpenPopup("Save Layout");
        std::snprintf(m_layoutName, sizeof(m_layoutName), "%s",
                      LayoutStore::isBuiltin(m_currentLayout) ? "My Layout" : m_currentLayout.c_str());
        m_openSaveLayout = false;
    }
    if (m_openManageLayouts) {
        ImGui::OpenPopup("Manage Layouts");
        m_renamingLayout.clear();
        m_openManageLayouts = false;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 14.0f});
    ImGui::SetNextWindowSize({360.0f, 0.0f});
    if (ui::beginDialog("Save Layout", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextUnformatted("Name");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-1.0f);
        const bool enter = ImGui::InputText("##layoutName", m_layoutName, sizeof(m_layoutName),
                                            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        const std::string name = m_layoutName;
        const bool builtin = LayoutStore::isBuiltin(name);
        const bool valid = !name.empty() && !builtin && name.find_first_of("/\\:") == std::string::npos;
        if (builtin) ImGui::TextDisabled("Built-in layouts can't be overwritten.");
        ImGui::Dummy({0, 6.0f});
        if (ui::secondaryButton("##cancel", nullptr, "Cancel", {80.0f, m.inputHeight}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        if ((ui::primaryButton("##save", nullptr, "Save", {80.0f, m.inputHeight}) || enter) && valid) {
            saveCurrentLayoutAs(name);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    // Deleting asks first: a saved layout can't be brought back.
    if (!m_deleteLayout.empty() || m_resetAllLayouts) {
        if (!m_askingAboutLayouts) ImGui::OpenPopup("Delete Layouts");
        m_askingAboutLayouts = true;
        ImGui::SetNextWindowSize({380.0f, 0.0f});
        if (ui::beginDialog("Delete Layouts", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) {
            const usize saved = m_layoutStore.userLayouts().size();
            const std::string text = !m_resetAllLayouts ? "Delete the layout \"" + m_deleteLayout + "\"? This can't be undone."
                                     : saved == 0       ? std::string("Go back to the Default layout, as it was at first?")
                                                        : "Delete your saved layouts (" + std::to_string(saved) +
                                                              ") and go back to the Default layout? This can't be undone.";
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(text.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Dummy({0, 6.0f});
            const bool cancel = ui::secondaryButton("##cancel", nullptr, "Cancel", {80.0f, m.inputHeight}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
            ImGui::SameLine();
            const bool yes = ui::primaryButton("##yes", nullptr, m_resetAllLayouts ? "Reset All" : "Delete", {90.0f, m.inputHeight});
            if (yes && m_resetAllLayouts) resetAllLayouts();
            else if (yes) deleteLayout(m_deleteLayout);
            if (yes || cancel) {
                m_deleteLayout.clear();
                m_resetAllLayouts = m_askingAboutLayouts = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        } else if (!ImGui::IsPopupOpen("Delete Layouts")) { // Escape, or its close button
            m_deleteLayout.clear();
            m_resetAllLayouts = m_askingAboutLayouts = false;
        }
    }
    ImGui::SetNextWindowSize({420.0f, 0.0f});
    if (ui::beginDialog("Manage Layouts", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) {
        const std::vector<std::string> user = m_layoutStore.userLayouts();
        if (user.empty()) ImGui::TextDisabled("No saved layouts. Use the Layout button > Save Layout...");
        bool changed = false;
        for (const std::string& name : user) {
            ImGui::PushID(name.c_str());
            if (m_renamingLayout == name) {
                ImGui::SetNextItemWidth(240.0f);
                if (ImGui::InputText("##rename", m_layoutName, sizeof(m_layoutName), ImGuiInputTextFlags_EnterReturnsTrue)) {
                    if (m_layoutStore.rename(name, m_layoutName)) {
                        if (m_currentLayout == name) m_currentLayout = m_layoutName;
                        changed = true;
                    }
                    m_renamingLayout.clear();
                }
            } else {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(name.c_str());
            }
            ImGui::SameLine(260.0f);
            if (ImGui::SmallButton("Rename")) {
                m_renamingLayout = name;
                std::snprintf(m_layoutName, sizeof(m_layoutName), "%s", name.c_str());
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Delete") && m_layoutStore.remove(name)) {
                if (m_currentLayout == name) m_currentLayout = "Default";
                changed = true;
            }
            ImGui::PopID();
        }
        if (changed) {
            saveSettings();
            rebuildMenus();
        }
        ImGui::Dummy({0, 6.0f});
        if (ui::secondaryButton("##close", nullptr, "Close", {80.0f, m.inputHeight})) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

} // namespace ayana::editor
