// The editor's single 40 pt top bar (docs/design/mockups/topbar, STYLE.md section 5):
//
//   [traffic lights | logo + menus] logo  Project / Scene ▾  [3D|2D]
//                     [▶ Play] [❚❚] [▶|] │ [● macOS · Metal ▾] [hammer]
//                                        [Search ⌘K] [◧][⬓][◨] (AY) [– □ ×]
//
// macOS keeps the native traffic lights (integrated title bar) and the menus in
// the system menu bar; Windows / Linux use a borderless window with the menus
// inline and our own window buttons. Also: layout presets and panel toggles.

#include "../panels/Panel.h"
#include "EditorApp.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cstring>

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
    //   0 full · 1 no scene name, short search · 2 menus behind ☰ · 3 search icon, target dot
    const std::string target = m_ctx.targetLabel.empty() ? std::string("macOS · Metal") : m_ctx.targetLabel;
    auto groupWidths = [&](int level) {
        const float inset = m_integratedTitle ? (m_window->titleBarLeftInset() / m_imgui->scale()) : 12.0f;
        float left = inset + m.logoSize + 12.0f;
        if (haveMenus) left += level >= 2 ? ctrlH + 16.0f : m_menusWidth + 24.0f;
        const std::string sceneLabel = level >= 1 ? std::string() : " / " + m_ctx.sceneFile;
        left += 8.0f + ui::textSize(fonts().semibold, fs + 0.5f, m_ctx.projectName).x +
                ui::textSize(fonts().regular, fs, sceneLabel).x + 28.0f + 4.0f;
        left += m.segmentWidth * 2.0f + 6.0f;
        const float targetW = level >= 3 ? ctrlH : 30.0f + ui::textSize(fonts().regular, fs, target).x + 22.0f;
        const float playW = 34.0f + ui::textSize(fonts().regular, fs, "Stop").x;
        // [save undo redo] │ [▶ Play ❚❚ ▶|] │ [● target ▾] │ [⚒]  (D-082)
        const float center = 3.0f * ctrlH + 4.0f + 17.0f + playW + 2.0f * (ctrlH + 2.0f) + 17.0f + targetW + 17.0f + ctrlH;
        const float search = level >= 3 ? ctrlH + 10.0f : (level >= 1 ? m.searchWidthCompact : m.searchWidth) + 12.0f;
        const float right = (m_customChrome ? 3.0f * m.windowButtonWidth : 0.0f) + 12.0f + m.avatarSize + 10.0f +
                            3.0f * ctrlH + 12.0f + search;
        return std::array<float, 3>{left, center, right};
    };
    int level = width < m.topBarNarrowWidth ? 3 : width < m.topBarCompactWidth ? 1 : 0;
    for (; level < 3; ++level) {
        if (level == 2 && !haveMenus) continue;
        const auto w = groupWidths(level);
        if (w[0] + w[1] + w[2] + 32.0f <= width) break;
    }
    if (m_options.debugTopBarLevel >= 0) level = ImClamp(m_options.debugTopBarLevel, 0, 3);
    const bool compact = level >= 1;                 // no scene name, shorter search
    const bool menuButton = haveMenus && level >= 2; // menus behind the menu button
    const bool narrow = level >= 3;                  // search icon, target dot only
    const bool inlineMenus = haveMenus && !menuButton;
    const ImU32 barBg = m_ctx.playing && m_prefs.tintWhilePlaying ? c.playChrome.u32() : c.bgWindow.u32();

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

    // --- Left: [traffic lights] logo, [menus | menu button], project / scene, 3D|2D ---
    float x = o.x + (m_integratedTitle ? (m_window->titleBarLeftInset() / m_imgui->scale()) : 12.0f);
    ui::drawLogo(dl, {x, IM_ROUND(cy - m.logoSize * 0.5f)}, m.logoSize, barBg);
    x += m.logoSize + 12.0f;
    if (inlineMenus && ImGui::BeginMenuBar()) {
        const float menusX = x - 6.0f;
        ImGui::SetCursorScreenPos({menusX, o.y});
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
    {
        const std::string& proj = m_ctx.projectName;
        const std::string scene = compact ? std::string() : m_ctx.sceneFile + (m_ctx.sceneDirty ? " •" : "");
        const ImVec2 ps = ui::textSize(fonts().semibold, fs + 0.5f, proj);
        const ImVec2 ss = scene.empty() ? ImVec2{} : ui::textSize(fonts().regular, fs, " / " + scene);
        const float w = 8.0f + ps.x + ss.x + 8.0f + 12.0f + 8.0f;
        ImGui::SetCursorScreenPos({x - 8.0f, ctrlY});
        if (ImGui::InvisibleButton("##project", {w, ctrlH})) ImGui::OpenPopup("##projectMenu");
        lastItem();
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) dl->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), c.bgHover.u32(), m.radiusButton);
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
        x += w + 4.0f;
        if (hovered) ImGui::SetTooltip("Project and scene");
    }
    // 3D | 2D
    {
        ImGui::SetCursorScreenPos({x, ctrlY});
        static constexpr std::array<const char*, 2> dims = {"3D", "2D"};
        ui::segmented("##dim", dims, m_ctx.dimension, ctrlH, m.segmentWidth, fs);
        lastItem();
        x = ImGui::GetItemRectMax().x;
    }
    const float leftEnd = x;

    // --- Right (laid out first so the center can avoid it): window buttons, avatar, toggles, search ---
    float right = o.x + width;
    if (m_customChrome) {
        drawWindowButtons({right, o.y}, controls);
        right -= 3.0f * m.windowButtonWidth;
    }
    right -= 12.0f;
    {
        const float r = m.avatarSize * 0.5f;
        const ImVec2 ac{right - r, cy};
        dl->AddCircleFilled(ac, r, c.accent.u32(), 32);
        const ImVec2 is = ui::textSize(fonts().semibold, m.fontCaption - 0.5f, "AY");
        ui::drawText(dl, fonts().semibold, m.fontCaption - 0.5f, {IM_ROUND(ac.x - is.x * 0.5f), IM_ROUND(ac.y - is.y * 0.5f)},
                     c.onAccent.u32(), "AY");
        ImGui::SetCursorScreenPos({ac.x - r, ac.y - r});
        ImGui::InvisibleButton("##avatar", {r * 2.0f, r * 2.0f});
        lastItem();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Account (sign-in arrives later)");
        right = ac.x - r - 10.0f;
    }
    {
        // Panel toggles: left, bottom, right areas.
        static constexpr std::array<const char*, 3> toggleIcons = {icons::kPanelLeft, icons::kPanelBottom, icons::kPanelRight};
        const std::array<std::string, 3> tips = {
            "Toggle Left Panels (" + shortcut(mac, "⌘1", "Ctrl+1") + ")",
            "Toggle Bottom Panels (" + shortcut(mac, "⌘2", "Ctrl+2") + ")",
            "Toggle Right Panels (" + shortcut(mac, "⌘3", "Ctrl+3") + ")"};
        const float gap = 0.0f;
        float tx = right - 3.0f * ctrlH - 2.0f * gap;
        for (int i = 0; i < 3; ++i) {
            ImGui::SetCursorScreenPos({tx, ctrlY});
            ImGui::PushID(i);
            const bool visible = panelAreaVisible(i);
            if (barIconButton("##area", toggleIcons[static_cast<usize>(i)], tips[static_cast<usize>(i)].c_str()))
                togglePanelArea(i);
            if (!visible) { // hidden area: muted icon with a strike-through cue
                const ImVec2 a = ImGui::GetItemRectMin();
                dl->AddRectFilled(a, ImGui::GetItemRectMax(), barBg);
                ui::drawIcon(dl, toggleIcons[static_cast<usize>(i)], {a.x + ctrlH * 0.5f, a.y + ctrlH * 0.5f}, m.iconTopBar,
                             c.textFaint.u32());
            }
            lastItem();
            ImGui::PopID();
            tx += ctrlH + gap;
        }
        right -= 3.0f * ctrlH + 2.0f * gap + 12.0f;
    }
    {
        // Search (Cmd/Ctrl+K): a field, or an icon that opens one in a popup.
        const char* keycap = mac ? "⌘K" : "Ctrl K";
        if (narrow) {
            ImGui::SetCursorScreenPos({right - ctrlH, ctrlY});
            if (barIconButton("##searchIcon", icons::kSearch, mac ? "Search (⌘K)" : "Search (Ctrl+K)") || m_focusSearch)
                openPalette();
            lastItem();
            m_searchRect = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            right -= ctrlH + 10.0f;
        } else {
            const float w = compact ? m.searchWidthCompact : m.searchWidth;
            ImGui::SetCursorScreenPos({right - w, ctrlY});
            ui::searchField("##globalsearch", m_search, sizeof(m_search), "Search", w, ctrlH, keycap);
            lastItem();
            m_searchRect = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            if (GImGui->ActiveId == ImGui::GetID("##globalsearch")) m_searchActivated = true;
            // The field opens the command palette (D-039); text typed before it opened carries over.
            if (ImGui::IsItemActivated() || m_focusSearch) {
                openPalette();
                std::snprintf(m_palette.query, sizeof(m_palette.query), "%s", m_search);
                m_search[0] = 0;
                ImGui::ClearActiveID();
            }
            right -= w + 12.0f;
        }
        m_focusSearch = false;
    }
    const float rightStart = right;

    // --- Center, Visual Studio-like (D-082): flat icon groups split by hairlines:
    //     [Save Undo Redo] │ [▶ Play  ❚❚  ▶|] │ [● target ▾] │ [⚒ Build & Run]
    {
        const float sq = ctrlH;
        const ImU32 green = c.statusOk.u32(), red = c.statusError.u32();
        const char* playLabel = m_ctx.playing ? "Stop" : "Play";
        const float playW = 34.0f + ui::textSize(fonts().regular, fs, "Stop").x; // fixed: Play and Stop the same width
        const float targetW = narrow ? sq : 30.0f + ui::textSize(fonts().regular, fs, target).x + 22.0f;
        const float sepW = 17.0f;
        const float groupW = 3.0f * sq + 4.0f + sepW + playW + 2.0f * (sq + 2.0f) + sepW + targetW + sepW + sq;
        // Centered on the window; if that collides, centered in the free space between the sides.
        float gx = o.x + (width - groupW) * 0.5f;
        if (gx < leftEnd + 16.0f || gx + groupW > rightStart - 16.0f)
            gx = leftEnd + ImMax(16.0f, (rightStart - leftEnd - groupW) * 0.5f);
        float cx = gx;
        const auto separator = [&] {
            const float x = IM_ROUND(cx + sepW * 0.5f) + 0.5f;
            dl->AddLine({x, cy - 9.0f}, {x, cy + 9.0f}, c.borderPanel.u32());
            cx += sepW;
        };
        const auto flatHover = [&](ImVec2 p0, float w, bool hovered) {
            if (hovered) dl->AddRectFilled(p0, {p0.x + w, p0.y + ctrlH}, c.bgHover.u32(), m.radiusButton);
        };
        // File and history.
        ImGui::SetCursorScreenPos({cx, ctrlY});
        const std::string saveTip = "Save Scene (" + shortcut(mac, "⌘S", "Ctrl+S") + ")";
        if (barIconButton("##save", icons::kSave, saveTip.c_str(), false, m_ctx.playing)) saveScene();
        lastItem();
        cx += sq + 2.0f;
        ImGui::SetCursorScreenPos({cx, ctrlY});
        const std::string undoTip = "Undo (" + shortcut(mac, "⌘Z", "Ctrl+Z") + ")";
        if (barIconButton("##undo", icons::kUndo2, undoTip.c_str(), false, !m_commands.canUndo())) m_commands.undo();
        lastItem();
        cx += sq + 2.0f;
        ImGui::SetCursorScreenPos({cx, ctrlY});
        const std::string redoTip = "Redo (" + shortcut(mac, "⇧⌘Z", "Ctrl+Y") + ")";
        if (barIconButton("##redo", icons::kRedo2, redoTip.c_str(), false, !m_commands.canRedo())) m_commands.redo();
        lastItem();
        cx += sq;
        separator();
        // Play / Stop: a filled green triangle or red square with its label, flat like Visual Studio's Start.
        {
            const ImVec2 p0{cx, ctrlY};
            ImGui::SetCursorScreenPos(p0);
            const bool pressed = ImGui::InvisibleButton("##play", {playW, ctrlH});
            const bool hovered = ImGui::IsItemHovered();
            lastItem();
            flatHover(p0, playW, hovered);
            const ImVec2 ic{p0.x + 15.0f, cy};
            if (m_ctx.playing) {
                dl->AddRectFilled({ic.x - 5.0f, ic.y - 5.0f}, {ic.x + 5.0f, ic.y + 5.0f}, red, 1.5f);
            } else {
                dl->AddTriangleFilled({ic.x - 5.0f, ic.y - 6.5f}, {ic.x - 5.0f, ic.y + 6.5f}, {ic.x + 6.5f, ic.y}, green);
            }
            const ImVec2 ts = ui::textSize(fonts().regular, fs, playLabel);
            ui::drawText(dl, fonts().regular, fs, {p0.x + 27.0f, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), playLabel);
            if (hovered && !ui::anyPopupOpen())
                ImGui::SetTooltip("%s (%s)", m_ctx.playing ? "Stop" : "Play", mac ? "⌘P" : "Ctrl+P");
            if (pressed) m_ctx.playing ? stop() : play();
            cx += playW + 2.0f;
        }
        ImGui::SetCursorScreenPos({cx, ctrlY});
        const std::string pauseTip = "Pause (" + shortcut(mac, "⇧⌘P", "Ctrl+Shift+P") + ")";
        if (barIconButton("##pause", icons::kPause, pauseTip.c_str(), m_ctx.paused, !m_ctx.playing)) togglePause();
        lastItem();
        cx += sq + 2.0f;
        ImGui::SetCursorScreenPos({cx, ctrlY});
        const std::string stepTip = "Step Frame (" + shortcut(mac, "⌥⌘P", "Ctrl+Alt+P") + ")";
        if (barIconButton("##step", icons::kStepForward, stepTip.c_str())) stepFrame();
        lastItem();
        cx += sq;
        separator();
        // Run target: a flat dropdown.
        {
            const ImVec2 p0{cx, ctrlY};
            ImGui::SetCursorScreenPos(p0);
            if (ImGui::InvisibleButton("##target", {targetW, ctrlH})) ImGui::OpenPopup("##targetMenu");
            const bool hovered = ImGui::IsItemHovered();
            lastItem();
            flatHover(p0, targetW, hovered);
            if (narrow && hovered && !ui::anyPopupOpen()) ImGui::SetTooltip("Run target: %s", target.c_str());
            const float dotX = narrow ? cx + sq * 0.5f : cx + 13.0f;
            dl->AddCircleFilled({dotX, cy}, 3.5f, c.statusOk.u32(), 16);
            if (!narrow) {
                const ImVec2 ts = ui::textSize(fonts().regular, fs, target);
                ui::drawText(dl, fonts().regular, fs, {cx + 24.0f, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), target);
                ui::drawIcon(dl, icons::kChevronDown, {cx + targetW - 13.0f, cy}, 12.0f, c.textSecondary.u32());
            }
            cx += targetW;
        }
        separator();
        ImGui::SetCursorScreenPos({cx, ctrlY});
        const std::string buildTip = "Build & Run (" + shortcut(mac, "⌘B", "Ctrl+B") + ") arrives in M5";
        if (barIconButton("##build", icons::kHammer, buildTip.c_str()))
            log::info("Build & Run arrives with the packaging pipeline (M5)");
        lastItem();
    }

    // --- Popups ---
    if (ui::beginPopup("##projectMenu")) {
        ui::menuHeading("Project");
        ui::menuItem((m_project ? m_project->root.string() : std::string("No project open")).c_str(), nullptr, false, false);
        ui::menuSeparator();
        ui::menuHeading("Scenes");
        const std::string current = sceneAssetPath();
        if (m_assets.isOpen())
            for (const assets::AssetInfo* a : m_assets.all())
                if (a->type == assets::AssetType::Scene && ui::menuItem(a->path.c_str(), nullptr, a->path == current))
                    openScene(m_assets.absolutePath(a->path).string());
        if (current.empty()) ui::menuItem((m_ctx.sceneFile + " (not saved)").c_str(), nullptr, true, false);
        ui::menuSeparator();
        if (ui::menuItem("New Scene", mac ? "⌘N" : "Ctrl+N")) newScene();
        if (ui::menuItem("Open Scene...", mac ? "⌘O" : "Ctrl+O")) openSceneDialog();
        if (ui::menuItem("Save", mac ? "⌘S" : "Ctrl+S", false, !m_ctx.playing)) saveScene();
        ui::menuSeparator();
        if (ui::menuItem("Open Project...")) openProjectDialog();
        if (ui::menuItem("Project Hub")) showHub();
        // The most recent other projects.
        int shown = 0;
        for (const assets::RecentProjects::Entry& e : m_recent.entries()) {
            if (shown == 5) break;
            if (m_project && e.path == m_project->root) continue;
            if (shown++ == 0) {
                ui::menuSeparator();
                ui::menuHeading("Recent");
            }
            const std::string label = e.path.filename().string() + "##" + e.path.string();
            if (ui::menuItem(label.c_str())) {
                const std::filesystem::path dir = e.path;
                confirmDiscard([this, dir] { openProjectFromHub(dir); });
            }
        }
        ui::endPopup();
    }
    if (ui::beginPopup("##targetMenu")) {
        ui::menuHeading("Run target");
#if defined(__APPLE__)
        constexpr const char* kThisMachine = "This Mac · ";
#elif defined(_WIN32)
        constexpr const char* kThisMachine = "This PC · ";
#else
        constexpr const char* kThisMachine = "This computer · ";
#endif
        ui::menuItem((kThisMachine + (m_ctx.targetLabel.empty() ? std::string("macOS · Metal") : m_ctx.targetLabel)).c_str(),
                        nullptr, true);
        ui::menuSeparator();
        ui::menuItem("Linux · Vulkan (M2)", nullptr, false, false);
        ui::menuItem("Windows · Vulkan (M2)", nullptr, false, false);
        ui::menuItem("Devices and consoles (M5)", nullptr, false, false);
        ui::endPopup();
    }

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
    Layout layout = captureLayout(m_dockspace, closedPanelIds());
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

void EditorApp::toggleFocusMode() {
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
    Layout restore = captureLayout(m_dockspace, closed);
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

void EditorApp::showPanel(const std::string& id) {
    for (auto& p : m_panels)
        if (p->id() == id) p->open = true;
    for (auto& hidden : m_hiddenPanels) std::erase(hidden, id);
    m_focusPanels = {id};
    m_focusFrames = 2;
}

void EditorApp::debugLayouts(u64 frame) {
    auto sceneWidth = [] {
        const ImGuiWindow* w = ImGui::FindWindowByName("###Scene");
        return w ? std::to_string(static_cast<int>(w->Size.x)) + " x " + std::to_string(static_cast<int>(w->Size.y)) : "?";
    };
    auto openPanels = [this] {
        std::string s;
        for (auto& p : m_panels)
            if (p->open) s += std::string(s.empty() ? "" : ",") + p->id();
        return s;
    };
    switch (frame) {
    case 10: log::info("layouts: '{}' scene {} open [{}]", m_currentLayout, sceneWidth(), openPanels()); break;
    case 11: togglePanelArea(0); togglePanelArea(1); break;
    case 14:
        log::info("layouts: left+bottom hidden -> scene {}, left visible {}, bottom visible {}, open [{}]", sceneWidth(),
                  panelAreaVisible(0), panelAreaVisible(1), openPanels());
        break;
    case 15: togglePanelArea(0); break;
    case 18: log::info("layouts: left shown again -> scene {}, open [{}]", sceneWidth(), openPanels()); break;
    case 19: saveCurrentLayoutAs("Debug Test"); break;
    case 20: requestLayout("2D"); break;
    case 24: log::info("layouts: '{}' -> scene {}, open [{}]", m_currentLayout, sceneWidth(), openPanels()); break;
    case 25: requestLayout("Debug Test"); break;
    case 29:
        log::info("layouts: reloaded '{}' -> scene {}, open [{}] (bottom panels stay closed), bottom visible {}",
                  m_currentLayout, sceneWidth(), openPanels(), panelAreaVisible(1));
        togglePanelArea(1);
        break;
    case 31:
        log::info("layouts: bottom toggled on -> open [{}]", openPanels());
        m_layoutStore.remove("Debug Test");
        requestLayout("Default");
        break;
    case 35: log::info("layouts: '{}' -> scene {}", m_currentLayout, sceneWidth()); break;
    case 36: toggleFocusMode(); break;
    case 39: log::info("layouts: focus mode -> scene {}, open [{}]", sceneWidth(), openPanels()); break;
    case 40: toggleFocusMode(); break;
    case 43:
        log::info("layouts: focus mode off -> scene {}, open [{}]", sceneWidth(), openPanels());
        ImGui::SetWindowFocus("###Console");
        break;
    case 44: toggleFullscreenPanel(); break;
    case 48: {
        const ImGuiWindow* w = ImGui::FindWindowByName("###Console");
        log::info("layouts: fullscreen '{}' -> console {}, open [{}]", m_fullscreenPanel,
                  w ? std::format("{:.0f} x {:.0f}", w->Size.x, w->Size.y) : "?", openPanels());
        toggleFullscreenPanel();
        break;
    }
    case 52: log::info("layouts: fullscreen off -> '{}' scene {}, open [{}]", m_currentLayout, sceneWidth(), openPanels()); break;
    default: break;
    }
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
        if (ui::secondaryButton("##cancel", nullptr, "Cancel", {80.0f, m.inputHeight})) ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        if ((ui::primaryButton("##save", nullptr, "Save", {80.0f, m.inputHeight}) || enter) && valid) {
            saveCurrentLayoutAs(name);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowSize({420.0f, 0.0f});
    if (ui::beginDialog("Manage Layouts", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) {
        const std::vector<std::string> user = m_layoutStore.userLayouts();
        if (user.empty()) ImGui::TextDisabled("No saved layouts. Use View > Layout > Save Layout As...");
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
