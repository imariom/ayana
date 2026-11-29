// The command palette (Cmd/Ctrl K, mockup 03, D-039).

#include "EditorApp.h"
#include "EditorCommands.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include "../panels/AssetsPanel.h"
#include "../panels/HierarchyPanel.h"

#include <ayana/core/FuzzyMatch.h>
#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>

namespace ayana::editor {

namespace fs = std::filesystem;

namespace {

constexpr const char* kGroupNames[] = {"COMMANDS", "SCENE OBJECTS", "ASSETS", "DOCS"};
constexpr const char* kChips[] = {"All", "> Commands", "@ Scene objects", "# Assets", "? Docs"};

// Icons for commands, by the words in their label.
const char* commandIcon(const std::string& label) {
    struct Rule {
        const char* word;
        const char* icon;
    };
    static constexpr Rule rules[] = {
        {"Play", icons::kPlay},   {"Pause", icons::kPause},     {"Step", icons::kStepForward}, {"Stop", icons::kSquare},
        {"Save", icons::kFile},   {"Open", icons::kFolderOpen}, {"New", icons::kPlus},         {"Undo", icons::kRotateCw},
        {"Redo", icons::kRotateCw}, {"Layout", icons::kLayoutGrid}, {"Theme", icons::kSun},    {"Delete", icons::kTrash},
        {"Duplicate", icons::kCopy}, {"Copy", icons::kCopy},     {"Import", icons::kUpload},    {"Prefab", icons::kBox},
        {"Hub", icons::kLayoutGrid}, {"Project", icons::kFolder}, {"Panel", icons::kPanelLeft},  {"Frame", icons::kMaximize},
        {"Preferences", icons::kSettings},
    };
    for (const Rule& r : rules)
        if (label.find(r.word) != std::string::npos) return r.icon;
    return icons::kTerminal;
}

} // namespace

// "Mod+Shift+S" -> "⇧⌘S" (macOS) / "Ctrl Shift S".
std::string displayShortcut(const std::string& s, bool mac) {
    if (s.empty()) return {};
    std::vector<std::string> parts;
    for (usize start = 0;;) {
        const usize plus = s.find('+', start + 1);
        parts.push_back(s.substr(start, plus == std::string::npos ? std::string::npos : plus - start));
        if (plus == std::string::npos) break;
        start = plus + 1;
    }
    std::string out;
    for (usize i = 0; i < parts.size(); ++i) {
        std::string p = parts[i];
        const bool key = i + 1 == parts.size();
        if (mac) {
            if (p == "Mod") p = "⌘";
            else if (p == "Shift") p = "⇧";
            else if (p == "Alt") p = "⌥";
            else if (p == "Ctrl") p = "⌃";
            // macOS order: ⌃⌥⇧⌘ then the key.
            out += p;
        } else {
            if (p == "Mod") p = "Ctrl";
            out += (out.empty() ? "" : " ") + p;
        }
        (void)key;
    }
    if (mac) { // put the modifiers in the conventional order
        std::string mods, key = parts.back();
        for (const char* sym : {"⌃", "⌥", "⇧", "⌘"})
            if (out.find(sym) != std::string::npos && out.rfind(sym) != out.size() - key.size()) mods += sym;
        return mods + key;
    }
    return out;
}

void EditorApp::openPalette(int filter) {
    m_palette.open = true;
    m_palette.focusInput = true;
    m_palette.query[0] = 0;
    m_palette.filter = filter;
    m_palette.active = 0;
    if (!m_palette.docsLoaded) { // the Markdown files in docs/ (titles from their first heading)
        m_palette.docsLoaded = true;
#ifdef AYANA_DOCS_DIR
        std::error_code ec;
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(AYANA_DOCS_DIR, ec))
            if (e.path().extension() == ".md") files.push_back(e.path());
        files.push_back(fs::path(AYANA_DOCS_DIR).parent_path() / "README.md");
        std::sort(files.begin(), files.end());
        for (const fs::path& f : files) {
            std::ifstream in(f);
            std::string line, title = f.stem().string();
            while (std::getline(in, line))
                if (line.rfind("# ", 0) == 0) {
                    title = line.substr(2);
                    break;
                }
            if (fs::exists(f, ec)) m_palette.docs.push_back({title, f.string()});
        }
#endif
    }
}

std::vector<PaletteEntry> EditorApp::paletteEntries(std::string_view query, int filter) {
    std::vector<PaletteEntry> out;
    const bool mac = m_nativeMenus || m_integratedTitle;
    auto consider = [&](PaletteEntry e) {
        if (filter != 0 && filter != static_cast<int>(e.group) + 1) return;
        const auto score = fuzzyMatch(query, e.label, &e.matched);
        // Commands can also match their menu ("view layout").
        if (!score && e.group == PaletteEntry::Commands) {
            const auto viaMenu = fuzzyMatch(query, e.detail + " " + e.label);
            if (!viaMenu) return;
            e.score = *viaMenu - 10;
            e.matched.clear();
        } else if (!score) {
            return;
        } else {
            e.score = *score;
        }
        out.push_back(std::move(e));
    };

    // Commands: every enabled menu action (so everything in the menus is here, with its shortcut).
    std::function<void(const platform::MenuItem&, const std::string&)> walk = [&](const platform::MenuItem& item,
                                                                                    const std::string& menu) {
        if (item.separator) return;
        if (!item.children.empty()) {
            const std::string path = menu.empty() ? item.label : menu + " › " + item.label;
            for (const platform::MenuItem& child : item.children) walk(child, path);
            return;
        }
        if (!item.action || !item.isEnabled() || item.label == "Search...") return;
        PaletteEntry e;
        e.group = PaletteEntry::Commands;
        e.label = item.label;
        if (e.label.size() > 3 && e.label.ends_with("...")) e.label.resize(e.label.size() - 3);
        e.detail = menu;
        e.shortcut = displayShortcut(item.shortcut, mac);
        e.icon = commandIcon(e.label);
        e.accentTile = e.label == "Play";
        const auto action = item.action;
        const std::string label = e.label;
        e.run = [this, action, label] {
            std::erase(m_palette.recent, label);
            m_palette.recent.insert(m_palette.recent.begin(), label);
            if (m_palette.recent.size() > 5) m_palette.recent.pop_back();
            action();
        };
        consider(std::move(e));
        // Recently run commands come first.
        if (!out.empty() && out.back().label == label) {
            const auto r = std::find(m_palette.recent.begin(), m_palette.recent.end(), label);
            if (r != m_palette.recent.end()) out.back().score += 20 - 3 * static_cast<int>(r - m_palette.recent.begin());
        }
    };
    if (!m_showHub)
        for (const platform::MenuItem& top : m_menus) walk(top, {});
    if (m_nativeMenus) { // macOS keeps Settings in the app menu, outside m_menus
        platform::MenuItem prefs;
        prefs.label = "Preferences...";
        prefs.shortcut = "Mod+,";
        prefs.action = [this] { openPreferences(); };
        walk(prefs, "Ayana");
    }

    // Scene objects, with their parent path.
    if (!m_showHub)
        for (const scene::EntityId e : m_scene.all()) {
            PaletteEntry pe;
            pe.group = PaletteEntry::Objects;
            pe.label = m_scene.name(e);
            std::string path;
            for (scene::EntityId p = m_scene.parent(e); p != scene::kNoEntity; p = m_scene.parent(p))
                path = m_scene.name(p) + (path.empty() ? "" : " / " + path);
            pe.detail = path.empty() ? m_scene.name() : m_scene.name() + " / " + path;
            pe.icon = entityIcon(m_scene, e);
            pe.iconColor = entityIconColor(m_scene, e);
            pe.run = [this, e] {
                if (!m_scene.exists(e)) return;
                m_ctx.selectOnly(e);
                frameSelected();
            };
            consider(std::move(pe));
        }

    // Assets: scenes and prefabs open, the rest is selected in the Assets panel.
    if (m_assets.isOpen() && !m_showHub)
        for (const assets::AssetInfo* a : m_assets.all()) {
            if (a->type == assets::AssetType::Folder) continue;
            PaletteEntry pe;
            pe.group = PaletteEntry::Assets;
            pe.label = a->name + (a->extension.empty() ? "" : "." + a->extension);
            const auto slash = a->path.find_last_of('/');
            pe.detail = "Assets" + (slash == std::string::npos ? std::string() : "/" + a->path.substr(0, slash));
            pe.icon = assetTypeIcon(a->type);
            pe.iconColor = assetTypeColor(a->type);
            if (a->type == assets::AssetType::Script) pe.tileText = a->extension == "cs" ? "C#" : "LUA";
            const std::string path = a->path;
            const bool opens = a->type == assets::AssetType::Scene || a->type == assets::AssetType::Prefab;
            pe.run = [this, path, opens] {
                if (opens) {
                    openScene(m_assets.absolutePath(path).string());
                } else {
                    m_ctx.selectedAsset = path;
                    m_focusPanels = {"Assets"};
                    m_focusFrames = 2;
                }
            };
            consider(std::move(pe));
        }

    // Docs.
    for (const PaletteState::Doc& d : m_palette.docs) {
        PaletteEntry pe;
        pe.group = PaletteEntry::Docs;
        pe.label = d.title;
        pe.detail = "Manual";
        pe.icon = icons::kFile;
        const std::string path = d.path;
        pe.run = [this, path] { m_platform->openUrl("file://" + path); };
        consider(std::move(pe));
    }

    // Best first within each group (an empty query keeps the natural order: menus, scene, folders).
    std::stable_sort(out.begin(), out.end(), [&](const PaletteEntry& a, const PaletteEntry& b) {
        if (a.group != b.group) return a.group < b.group;
        return query.empty() ? false : a.score > b.score;
    });
    // Per group: a few in "All", more when filtered.
    const usize perGroup = filter == 0 ? (query.empty() ? 4 : 5) : 40;
    std::vector<PaletteEntry> limited;
    int counts[4] = {};
    for (PaletteEntry& e : out)
        if (static_cast<usize>(counts[e.group]++) < perGroup) limited.push_back(std::move(e));
    return limited;
}

void EditorApp::drawPalette() {
    if (!m_palette.open) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImGuiIO& io = ImGui::GetIO();

    // One full-screen window: the dimmed editor, the card's shadow, and the card (a child). A click
    // outside the card closes the palette.
    const float w = std::min(620.0f, vp->Size.x - 32.0f);
    const ImVec2 pos{vp->Pos.x + (vp->Size.x - w) * 0.5f, vp->Pos.y + 86.0f};
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::SetNextWindowFocus(); // above everything, and keyboard input goes here
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.shadow.u32()); // the editor dimmed (dark .6, light .22)
    ImGui::Begin("##palette", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                     ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    const bool clickedOutside = ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    // A large soft shadow under the card (STYLE.md: 0 30px 80px, floating things only).
    {
        ImDrawList* sdl = ImGui::GetWindowDrawList();
        constexpr int kSteps = 12;
        for (int i = kSteps; i >= 1; --i) {
            const float t = static_cast<float>(i) / kSteps;
            const float spread = 80.0f * t;
            sdl->AddRectFilled({pos.x - spread * 0.5f, pos.y + 30.0f * t - spread * 0.4f},
                               {pos.x + w + spread * 0.5f, pos.y + m_palette.lastHeight + 30.0f * t + spread * 0.5f},
                               c.shadow.withAlpha(0.10f / kSteps * static_cast<float>(kSteps - i + 1)).u32(),
                               m.radiusDialog + spread * 0.5f);
        }
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, m.radiusDialog + 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bgRaised.u32());
    ImGui::PushStyleColor(ImGuiCol_Border, c.borderControl.u32());
    ImGui::BeginChild("##card", {w, 0.0f}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleColor(2);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetWindowPos();

    // --- Search row ---
    const float searchH = 50.0f;
    ui::drawIcon(dl, icons::kSearch, {o.x + 24.0f, o.y + searchH * 0.5f}, 17.0f, c.textSecondary.u32());
    ImGui::SetCursorScreenPos({o.x + 44.0f, o.y + (searchH - 24.0f) * 0.5f});
    ImGui::SetNextItemWidth(w - 44.0f - 60.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, 3.0f});
    ImGui::PushFont(fonts().regular, 16.0f);
    if (m_palette.focusInput) {
        ImGui::SetKeyboardFocusHere();
        m_palette.focusInput = false;
    }
    const std::string before = m_palette.query;
    ImGui::InputTextWithHint("##paletteQuery", "Search commands, objects, assets, docs...", m_palette.query,
                             sizeof(m_palette.query));
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (before != m_palette.query) m_palette.active = 0;
    ui::drawText(dl, fonts().mono, 12.0f, {o.x + w - 44.0f, o.y + searchH * 0.5f - 7.0f}, c.textMuted.u32(), "Esc");
    dl->AddLine({o.x, o.y + searchH}, {o.x + w, o.y + searchH}, c.borderPanel.u32());

    // A leading > @ # ? picks the filter (and isn't searched for).
    std::string_view query = m_palette.query;
    int filter = m_palette.filter;
    if (!query.empty()) {
        const char* prefixes = ">@#?";
        if (const char* p = std::strchr(prefixes, query.front()); p && *p) {
            filter = static_cast<int>(p - prefixes) + 1;
            query.remove_prefix(1);
        }
    }

    // --- Filter chips ---
    float y = o.y + searchH + 12.0f;
    {
        float x = o.x + 16.0f;
        for (int i = 0; i < 5; ++i) {
            const ImVec2 ts = ui::textSize(fonts().medium, 13.0f, kChips[i]);
            const ImVec2 a{x, y}, b{x + ts.x + 24.0f, y + 30.0f};
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##chip", {b.x - a.x, b.y - a.y})) {
                m_palette.filter = i;
                m_palette.active = 0;
                m_palette.focusInput = true;
            }
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            const bool on = filter == i;
            if (on) dl->AddRectFilled(a, b, c.bgSelected.u32(), 15.0f);
            else {
                if (hovered) dl->AddRectFilled(a, b, c.bgHover.u32(), 15.0f);
                dl->AddRect(a, b, c.borderControl.u32(), 15.0f);
            }
            ui::drawText(dl, on ? fonts().semibold : fonts().medium, 13.0f, {a.x + 12.0f, IM_ROUND(a.y + (30.0f - ts.y) * 0.5f)},
                         on ? c.textOnSelected.u32() : c.textPrimary.u32(), kChips[i]);
            x = b.x + 8.0f;
        }
        y += 42.0f;
    }

    // --- Results ---
    std::vector<PaletteEntry> entries = paletteEntries(query, filter);
    const int count = static_cast<int>(entries.size());
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
        m_palette.active = count ? (m_palette.active + 1) % count : 0;
        m_palette.scrollToActive = true;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
        m_palette.active = count ? (m_palette.active + count - 1) % count : 0;
        m_palette.scrollToActive = true;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Tab, false)) { // next filter (Shift: previous)
        m_palette.filter = (m_palette.filter + (io.KeyShift ? 4 : 1)) % 5;
        m_palette.active = 0;
        m_palette.focusInput = true;
    }
    m_palette.active = std::clamp(m_palette.active, 0, std::max(0, count - 1));
    std::function<void()> run;
    if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))
        if (count) run = entries[static_cast<usize>(m_palette.active)].run;

    const float rowH = 36.0f, headerH = 28.0f;
    float listH = 0.0f;
    for (int i = 0; i < count; ++i)
        listH += rowH + ((i == 0 || entries[static_cast<usize>(i)].group != entries[static_cast<usize>(i - 1)].group) ? headerH : 0.0f);
    const float maxList = std::max(160.0f, std::min(520.0f, vp->Size.y - 86.0f - 200.0f));
    ImGui::SetCursorScreenPos({o.x, y});
    ImGui::BeginChild("##paletteList", {w, count ? std::min(listH + 6.0f, maxList) : 64.0f}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    ImDrawList* ldl = ImGui::GetWindowDrawList();
    if (!count)
        ui::drawText(ldl, fonts().regular, 14.0f, {o.x + 24.0f, ImGui::GetCursorScreenPos().y + 20.0f}, c.textMuted.u32(),
                     "Nothing matches.");
    for (int i = 0; i < count; ++i) {
        const PaletteEntry& e = entries[static_cast<usize>(i)];
        if (i == 0 || e.group != entries[static_cast<usize>(i - 1)].group) {
            const ImVec2 hp = ImGui::GetCursorScreenPos();
            ui::drawText(ldl, fonts().semibold, 12.0f, {hp.x + 24.0f, hp.y + 8.0f}, c.textMuted.u32(), kGroupNames[e.group]);
            ImGui::Dummy({w, headerH});
        }
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##row", {w, rowH})) run = e.run;
        if (ImGui::IsItemHovered() && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) m_palette.active = i;
        ImGui::PopID();
        const bool active = i == m_palette.active;
        if (active) {
            ldl->AddRectFilled(p, {p.x + w, p.y + rowH}, c.bgHover.u32());
            ldl->AddRectFilled(p, {p.x + 2.0f, p.y + rowH}, c.accent.u32());
            if (m_palette.scrollToActive) ImGui::SetScrollHereY(0.5f);
        }
        // Icon tile.
        const ImVec2 ta{p.x + 22.0f, p.y + (rowH - 24.0f) * 0.5f}, tb{ta.x + 24.0f, ta.y + 24.0f};
        ldl->AddRectFilled(ta, tb, e.accentTile ? c.accent.u32() : c.bgBadge.u32(), m.radiusChip);
        if (e.tileText) {
            const ImVec2 ts = ui::textSize(fonts().monoMedium, 9.5f, e.tileText);
            ui::drawText(ldl, fonts().monoMedium, 9.5f, {IM_ROUND((ta.x + tb.x - ts.x) * 0.5f), IM_ROUND((ta.y + tb.y - ts.y) * 0.5f)},
                         e.iconColor ? e.iconColor : c.textSecondary.u32(), e.tileText);
        } else if (e.icon) {
            ui::drawIcon(ldl, e.icon, {(ta.x + tb.x) * 0.5f, (ta.y + tb.y) * 0.5f}, 13.0f,
                         e.accentTile ? c.onAccent.u32() : (e.iconColor ? e.iconColor : c.textSecondary.u32()));
        }
        // Label with the matched letters bold, then the detail.
        float x = tb.x + 14.0f;
        const float ty = p.y + (rowH - 15.0f) * 0.5f;
        usize start = 0;
        while (start < e.label.size()) {
            const bool bold = std::find(e.matched.begin(), e.matched.end(), start) != e.matched.end();
            usize end = start + 1;
            while (end < e.label.size() &&
                   (std::find(e.matched.begin(), e.matched.end(), end) != e.matched.end()) == bold)
                ++end;
            const std::string_view run2(e.label.data() + start, end - start);
            ImFont* f = bold ? fonts().semibold : fonts().regular;
            ui::drawText(ldl, f, 15.0f, {x, ty}, bold ? c.textPrimary.u32() : c.textSecondary.u32(), run2);
            x += ui::textSize(f, 15.0f, run2).x;
            start = end;
        }
        if (!e.detail.empty())
            ui::drawText(ldl, fonts().regular, 13.5f, {x + 12.0f, ty + 1.0f}, c.textMuted.u32(), e.detail);
        // Shortcut keycaps.
        if (!e.shortcut.empty()) {
            const ImVec2 ks = ui::textSize(fonts().mono, 12.5f, e.shortcut);
            const ImVec2 ka{p.x + w - 24.0f - ks.x - 14.0f, p.y + (rowH - 22.0f) * 0.5f}, kb{p.x + w - 24.0f, ka.y + 22.0f};
            if (active) ldl->AddRectFilled(ka, kb, c.bgBadge.u32(), m.radiusChip);
            ui::drawText(ldl, fonts().mono, 12.5f, {ka.x + 7.0f, IM_ROUND(ka.y + (22.0f - ks.y) * 0.5f)}, c.textSecondary.u32(),
                         e.shortcut);
        }
    }
    m_palette.scrollToActive = false;
    ImGui::EndChild();

    // --- Footer: key hints, recent commands ---
    const ImVec2 fp = ImGui::GetCursorScreenPos();
    dl->AddLine({o.x, fp.y}, {o.x + w, fp.y}, c.borderPanel.u32());
    {
        float x = o.x + 22.0f;
        const float fy = fp.y + 12.0f;
        auto hint = [&](const char* key, const char* what) {
            const ImVec2 ks = ui::textSize(fonts().mono, 12.0f, key);
            dl->AddRectFilled({x, fy}, {x + ks.x + 12.0f, fy + 22.0f}, c.bgBadge.u32(), m.radiusChip);
            ui::drawText(dl, fonts().mono, 12.0f, {x + 6.0f, IM_ROUND(fy + (22.0f - ks.y) * 0.5f)}, c.textSecondary.u32(), key);
            x += ks.x + 18.0f;
            ui::drawText(dl, fonts().regular, 13.0f, {x, fy + 3.0f}, c.textMuted.u32(), what);
            x += ui::textSize(fonts().regular, 13.0f, what).x + 18.0f;
        };
        hint("↑ ↓", "navigate");
        hint("Enter", "run");
        hint("Tab", "switch filter");
        if (!m_palette.recent.empty()) {
            std::string recent = "Recent: ";
            for (usize i = 0; i < std::min<usize>(2, m_palette.recent.size()); ++i)
                recent += (i ? ", " : "") + m_palette.recent[i];
            const ImVec2 rs = ui::textSize(fonts().regular, 13.0f, recent);
            if (o.x + w - 22.0f - rs.x > x)
                ui::drawText(dl, fonts().regular, 13.0f, {o.x + w - 22.0f - rs.x, fy + 3.0f}, c.textMuted.u32(), recent);
        }
        ImGui::Dummy({w, 46.0f});
    }
    m_palette.lastHeight = ImGui::GetWindowHeight();
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::End();

    if (ImGui::IsKeyPressed(ImGuiKey_Escape) || clickedOutside) m_palette.open = false;
    if (run) {
        m_palette.open = false;
        run();
    }
}

void EditorApp::debugPalette(u64 frame) {
    auto show = [&](const char* q) {
        std::string_view query = q;
        int filter = 0;
        if (!query.empty() && std::strchr(">@#?", query.front())) {
            filter = static_cast<int>(std::strchr(">@#?", query.front()) - ">@#?") + 1;
            query.remove_prefix(1);
        }
        std::string line;
        for (const PaletteEntry& e : paletteEntries(query, filter))
            line += std::format("{}{}:{}", line.empty() ? "" : " | ", kGroupNames[e.group][0], e.label);
        log::info("palette: '{}' -> {}", q, line.empty() ? "(nothing)" : line);
    };
    if (frame == 5) {
        openPalette();
        log::info("palette: opened {}, {} docs", m_palette.open, m_palette.docs.size());
        show("play");
        show("@coin");
        show("#player");
        show(">lay");
        show("?script");
        show("zzzq");
    } else if (frame == 7) {
        for (const PaletteEntry& e : paletteEntries("play", 1))
            if (e.label == "Play") {
                e.run();
                break;
            }
        log::info("palette: ran Play -> playing {}, recent [{}]", m_ctx.playing,
                  m_palette.recent.empty() ? std::string() : m_palette.recent.front());
    } else if (frame == 9) {
        stop();
        openPalette();
        std::snprintf(m_palette.query, sizeof(m_palette.query), "play");
    }
}

} // namespace ayana::editor

