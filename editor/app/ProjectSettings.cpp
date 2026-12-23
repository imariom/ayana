// File > Project Settings: the game, input actions (D-182), gravity (D-132), the collision layers (D-041), AI agents
// (D-167) and the rest, a page each.
// Saved to project.ayana as soon as something changes.

#include "EditorApp.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include "../panels/InspectorFields.h"

#include <ayana/core/Log.h>
#include <ayana/platform/InputActions.h>
#include <ayana/scene/Localization.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cstdio>
#include <cctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>

namespace ayana::editor {

namespace {

struct Page {
    const char* name;
    const char* about;
    const char* words; // what else a search finds it by
};
constexpr Page kPages[] = {
    {"Game", "What the game is called, and how its window opens.", "name version icon start scene window size full screen language engine"},
    {"Input", "Actions that scripts read and players can rebind.", "actions keys mouse gamepad bindings axis vector button controls"},
    {"Physics", "How strongly things fall.", "gravity 2d 3d"},
    {"Physics Materials", "Friction, bounciness and density that a Collider 2D can pick. Changes apply on the next Play.", "friction bounciness density collider"},
    {"Collision Layers", "What an object can touch. It picks its layer in the Inspector; changes apply on the next Play.", "layers matrix collide touch names"},
    {"Sorting Layers", "What's drawn in front in 2D, from back to front.", "sprites order y 2d draw"},
    {"Graphics", "How 3D scenes are drawn.", "anti-aliasing smooth edges msaa samples"},
    {"AI", "AI agents, and what Assist may send. Kept on this computer only.", "agents mcp assist claude codex openai anthropic consent"},
};

} // namespace

void EditorApp::openProjectSettings(ProjectPage page) {
    m_projectUi.open = true;
    m_projectUi.page = static_cast<int>(page);
    m_projectUi.search[0] = 0;
}

// The window (D-344), as Preferences: pages at the left, one at the right.
void EditorApp::drawProjectSettings() {
    if (!m_projectUi.open || !m_project) return;
    const ScopedMetrics compact(compactMetrics());
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ui::beginFloatingWindow("###ProjectSettings", {800.0f, 560.0f}, {620.0f, 340.0f});
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (ImGui::IsWindowAppearing()) ImGui::BringWindowToDisplayFront(window);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    const bool searching = m_projectUi.search[0] != 0;
    bool close = ui::floatingTitle("Project Settings");
    if (close && escape && searching) { // the first Escape only clears the search
        close = false;
        m_projectUi.search[0] = 0;
    }
    const ImVec2 o = window->Pos;
    const float W = window->Size.x, H = window->Size.y;
    constexpr float kHeader = 40.0f, kSide = 176.0f, kSearch = 200.0f;
    ImGui::SetCursorScreenPos({o.x + W - 44.0f - kSearch, o.y + (kHeader - m.fieldHeight) * 0.5f});
    ui::searchField("##projectSearch", m_projectUi.search, sizeof(m_projectUi.search), "Search settings", kSearch, m.fieldHeight);

    // The pages; while searching, those that have what's searched for.
    const std::string_view query = m_projectUi.search;
    dl->AddLine({o.x + kSide, o.y + kHeader}, {o.x + kSide, o.y + H - 1.0f}, c.borderPanel.u32());
    const auto has = [&](const Page& page) { // each word typed begins one of the page's
        const std::string text = std::string(page.name) + " " + page.words;
        const auto lower = [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); };
        for (usize at = 0; at < query.size();) {
            const usize end = std::min(query.find(' ', at), query.size());
            const std::string_view word = query.substr(at, end - at);
            if (std::search(text.begin(), text.end(), word.begin(), word.end(), lower) == text.end()) return false;
            at = end + 1;
        }
        return true;
    };
    int first = -1;
    bool shown = false;
    float y = o.y + kHeader + 8.0f;
    for (int i = 0; i < static_cast<int>(std::size(kPages)); ++i) {
        if (!has(kPages[i])) continue;
        if (first < 0) first = i;
        shown |= i == m_projectUi.page;
        const ImVec2 p{o.x + 8.0f, y}, q{o.x + kSide - 8.0f, y + m.rowHeight};
        ImGui::SetCursorScreenPos(p);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##page", {q.x - p.x, q.y - p.y})) m_projectUi.page = i;
        ImGui::PopID();
        ui::debugRect(std::string("project.") + kPages[i].name);
        const bool active = m_projectUi.page == i;
        ui::rowBackground(dl, p, q, active, ImGui::IsItemHovered());
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, kPages[i].name);
        ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 8.0f, IM_ROUND((p.y + q.y - ts.y) * 0.5f)}, (active ? c.textOnSelected : c.textPrimary).u32(), kPages[i].name);
        y += m.rowHeight + 1.0f;
    }
    if (!shown && first >= 0) m_projectUi.page = first;
    if (first < 0) ui::drawText(dl, fonts().regular, m.fontUi, {o.x + 16.0f, y + 4.0f}, c.textMuted.u32(), "No settings match.");

    ImGui::SetCursorScreenPos({o.x + kSide + 17.0f, o.y + kHeader + 1.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.0f, (m.inputHeight - m.fontUi) * 0.5f}); // fields as tall as their rows
    ImGui::BeginChild(std::format("##page{}", m_projectUi.page).c_str(), {W - kSide - 26.0f, H - kHeader - 2.0f});
    ImGui::BeginChild("##content", {ImGui::GetContentRegionAvail().x - 12.0f, 0.0f}, ImGuiChildFlags_AutoResizeY); // clear of the scrollbar
    ImGui::Dummy({0.0f, 4.0f});
    const Page& page = kPages[m_projectUi.page];
    ui::text(page.name, fonts().semibold, m.fontUi + 4.0f, c.textPrimary.u32());
    ui::text(page.about, fonts().regular, m.fontUi, c.textMuted.u32());
    ImGui::Dummy({0.0f, 6.0f});
    bool changed = false;
    switch (static_cast<ProjectPage>(m_projectUi.page)) {
    case ProjectPage::Game: changed = drawGamePage(); break;
    case ProjectPage::Input: changed = drawInputSettings(); break;
    case ProjectPage::Physics: changed = drawPhysicsPage(); break;
    case ProjectPage::Materials: changed = drawPhysicsMaterials(); break;
    case ProjectPage::CollisionLayers: changed = drawCollisionLayers(); break;
    case ProjectPage::SortingLayers: changed = drawSortingLayers(); break;
    case ProjectPage::Graphics:
        inspector::propertyLabel("Anti-aliasing", "Smooth edges in 3D scenes. Takes 4 samples for each pixel: more graphics memory, and more time on slower computers.");
        changed = ui::checkboxField("##antiAlias", m_project->antiAlias);
        break;
    case ProjectPage::Ai: drawAgentSettings(); break;
    }
    ImGui::Dummy({0.0f, 16.0f});
    ImGui::EndChild();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);

    ImGui::End();
    if (changed) saveProjectSettings();
    if (close) m_projectUi.open = false;
}

bool EditorApp::drawGamePage() {
    assets::Project& p = *m_project;
    bool changed = drawGameSettings();
    // The default language (D-191): strings fall back to it, and the game starts in it.
    const std::vector<std::string> langs = scene::strings().languages();
    inspector::propertyLabel("Language", "The game starts in it, and texts without a translation use it");
    if (langs.empty()) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(colors().textMuted.vec4(), "None yet: a language is a file in Localization, such as en.strings.");
    } else {
        const std::string now = p.language.empty() ? scene::strings().defaultLanguage() + " (the first found)" : p.language;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        if (ui::beginCombo("##language", now.c_str())) {
            for (const std::string& code : langs)
                if (ui::comboItem(code.c_str(), code == p.language) && code != p.language) {
                    p.language = code;
                    scene::loadStrings(m_assets, p.language);
                    changed = true;
                }
            ui::endCombo();
        }
    }
    inspector::readonlyRow("Made with", nullptr, ("Ayana " + p.engineVersion).c_str());
    return changed;
}

bool EditorApp::drawPhysicsPage() {
    assets::Project& p = *m_project;
    constexpr const char* kTip = "World units per second squared. Scripts can change it during Play with physics.set_gravity.";
    const math::vec2 was = p.gravity;
    const math::vec3 was3 = p.gravity3D;
    bool edited = inspector::vectorRow("Gravity 2D", &p.gravity.x, 2, 0.1f, "%.2f", kTip);
    edited |= inspector::vectorRow("Gravity 3D", &p.gravity3D.x, 3, 0.1f, "%.2f", kTip);
    for (float* v : {&p.gravity.x, &p.gravity.y, &p.gravity3D.x, &p.gravity3D.y, &p.gravity3D.z}) *v = std::clamp(*v, -1000.0f, 1000.0f);
    const assets::Project usual;
    bool reset = false;
    inspector::propertyLabel("");
    if (ui::secondaryButton("##gravityReset", nullptr, "Use Defaults", {110.0f, metrics().inputHeight}, p.gravity == usual.gravity && p.gravity3D == usual.gravity3D)) {
        p.gravity = usual.gravity;
        p.gravity3D = usual.gravity3D;
        reset = true;
    }
    if (m_ctx.playing) { // felt right away
        if (p.gravity != was) m_physics.setGravity(p.gravity);
        if (p.gravity3D != was3 && m_physics3D) m_physics3D->setGravity(p.gravity3D);
    }
    if (edited) m_projectUi.edited = true;
    const bool done = m_projectUi.edited && !ImGui::IsAnyItemActive(); // the drag or the typing is one step
    if (done) m_projectUi.edited = false;
    return done || reset;
}

// Their names, and which of them touch (D-041).
bool EditorApp::drawCollisionLayers() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    assets::Project& p = *m_project;
    bool changed = false;
    // Names: four columns of four.
    if (ImGui::BeginTable("##layerNames", 4, ImGuiTableFlags_SizingStretchSame)) {
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                ImGui::TableNextColumn();
                const int l = row + col * 4;
                const std::string number = std::to_string(l);
                const ImVec2 at = ImGui::GetCursorScreenPos(), ts = ui::textSize(fonts().regular, m.fontUi, number);
                ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi, {at.x + 16.0f - ts.x, IM_ROUND(at.y + (m.inputHeight - ts.y) * 0.5f)}, c.textMuted.u32(), number);
                ImGui::SetCursorScreenPos({at.x + 22.0f, at.y});
                ImGui::SetNextItemWidth(-12.0f);
                char buf[64];
                std::snprintf(buf, sizeof(buf), "%s", p.layerNames[static_cast<usize>(l)].c_str());
                ImGui::BeginDisabled(l == 0);
                if (ImGui::InputTextWithHint(std::format("##layer{}", l).c_str(), "unused", buf, sizeof(buf)))
                    p.layerNames[static_cast<usize>(l)] = buf;
                if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
                ImGui::EndDisabled();
            }
        }
        ImGui::EndTable();
    }

    // The matrix: named layers only, one triangle (it is symmetric).
    std::vector<int> used;
    for (int l = 0; l < 16; ++l)
        if (!p.layerNames[static_cast<usize>(l)].empty()) used.push_back(l);
    ImGui::Dummy({0.0f, 8.0f});
    ui::text("Which layers collide", fonts().semibold, m.fontUi + 0.5f, c.textPrimary.u32());
    ImGui::Dummy({0.0f, 2.0f});
    {
        const float nameW = 150.0f, cell = 26.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 o = ImGui::GetCursorScreenPos();
        // Column headers: the layer numbers (names on hover).
        for (usize j = 0; j < used.size(); ++j) {
            const std::string n = std::to_string(used[j]);
            const ImVec2 ts = ui::textSize(fonts().medium, m.fontCaption, n);
            const ImVec2 at{o.x + nameW + cell * static_cast<float>(j) + (cell - ts.x) * 0.5f, o.y};
            ui::drawText(dl, fonts().medium, m.fontCaption, at, c.textMuted.u32(), n);
        }
        float y = o.y + 20.0f;
        for (usize i = 0; i < used.size(); ++i) {
            const int a = used[i];
            const std::string rowLabel = std::format("{}  {}", a, p.layerNames[static_cast<usize>(a)]);
            ui::drawText(dl, fonts().regular, m.fontUi + 0.5f, {o.x, y + 4.0f}, c.textSecondary.u32(), rowLabel);
            for (usize j = i; j < used.size(); ++j) {
                const int b = used[j];
                ImGui::SetCursorScreenPos({o.x + nameW + cell * static_cast<float>(j) + (cell - m.checkboxSize) * 0.5f, y + 4.0f});
                bool on = p.layersCollide(a, b);
                if (ui::checkbox(std::format("##c{}_{}", a, b).c_str(), on)) {
                    p.setLayersCollide(a, b, on);
                    changed = true;
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s and %s %s", p.layerNames[static_cast<usize>(a)].c_str(),
                                      p.layerNames[static_cast<usize>(b)].c_str(), on ? "collide" : "pass through each other");
            }
            y += cell;
        }
        ImGui::SetCursorScreenPos({o.x, y + 4.0f});
        ImGui::Dummy({nameW + cell * static_cast<float>(used.size()), 4.0f});
    }

    return changed;
}

// Input actions (M3-G step 10, D-182): a row per action (name, kind, bindings separated by commas), each checked as
// the player will read it. Applies on the next Play.
bool EditorApp::drawInputSettings() {
    using platform::InputActions;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    std::vector<assets::InputActionSetting>& actions = m_project->inputActions;
    bool changed = false;
    ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
    ImGui::TextColored(c.textMuted.vec4(),
                       "Scripts read actions with input.action_down(\"jump\"), action_axis and action_vector, and players can "
                       "rebind them. Bindings: a key (\"space\"), \"mouse_left\", \"pad_a\", \"pad_left_x\", \"-pad_left_y\", "
                       "\"pad_left_stick\"; \"a/d\" for an axis, \"a/d/s/w\" for a vector. horizontal, vertical and move "
                       "are built in; an action with that name replaces one.");
    ImGui::PopTextWrapPos();
    ImGui::Dummy({0.0f, 4.0f});
    static constexpr const char* kKinds[] = {"button", "axis", "vector"};
    std::optional<usize> remove;
    for (usize i = 0; i < actions.size(); ++i) {
        assets::InputActionSetting& a = actions[i];
        ImGui::PushID(static_cast<int>(i));
        char name[72];
        std::snprintf(name, sizeof(name), "%s", a.name.c_str());
        ImGui::SetNextItemWidth(150.0f);
        if (ImGui::InputTextWithHint("##name", "action name", name, sizeof(name))) a.name = name;
        if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetNextItemWidth(90.0f);
        if (ui::beginCombo("##kind", a.kind.c_str())) {
            for (const char* k : kKinds)
                if (ui::comboItem(k, a.kind == k)) {
                    a.kind = k;
                    changed = true;
                }
            ui::endCombo();
        }
        ImGui::SameLine(0.0f, 6.0f);
        std::string joined;
        for (const std::string& b : a.bindings) joined += (joined.empty() ? "" : ", ") + b;
        char bindings[512];
        std::snprintf(bindings, sizeof(bindings), "%s", joined.c_str());
        ImGui::SetNextItemWidth(-(m.inputHeight + 6.0f));
        if (ImGui::InputTextWithHint("##bindings", "space, pad_a", bindings, sizeof(bindings))) {
            a.bindings.clear();
            std::string_view rest = bindings;
            while (!rest.empty()) {
                const usize comma = rest.find(',');
                std::string_view b = rest.substr(0, comma);
                while (!b.empty() && b.front() == ' ') b.remove_prefix(1);
                while (!b.empty() && b.back() == ' ') b.remove_suffix(1);
                if (!b.empty()) a.bindings.emplace_back(b);
                rest = comma == std::string_view::npos ? std::string_view() : rest.substr(comma + 1);
            }
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove this action")) remove = i;
        // What the player will say about it, under the row.
        std::string problem;
        const auto kind = InputActions::kindFromName(a.kind);
        if (!InputActions::validName(a.name)) problem = "Names are lower-case letters, digits and _, starting with a letter.";
        else if (std::count_if(actions.begin(), actions.end(), [&](const auto& o) { return o.name == a.name; }) > 1)
            problem = std::format("'{}' is defined twice; the first is used.", a.name);
        else if (!kind) problem = "The kind is button, axis or vector.";
        else
            for (const std::string& b : a.bindings)
                if (std::string e = InputActions::check(*kind, b); !e.empty()) {
                    problem = e + ".";
                    problem[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(problem[0])));
                    break;
                }
        if (!problem.empty()) ImGui::TextColored(c.statusError.vec4(), "%s", problem.c_str());
        ImGui::PopID();
    }
    if (remove) {
        actions.erase(actions.begin() + static_cast<std::ptrdiff_t>(*remove));
        changed = true;
    }
    if (ui::dashedButton("##addAction", icons::kPlus, "Add Action", m.inputHeight)) {
        std::string name = "action";
        for (int n = 2; std::any_of(actions.begin(), actions.end(), [&](const auto& o) { return o.name == name; }); ++n)
            name = std::format("action{}", n);
        actions.push_back({name, "button", {}});
        changed = true;
    }
    return changed;
}

// Sorting layers (D-214): named, from back to front, each sorting what's in it by order alone or by Y too.
bool EditorApp::drawSortingLayers() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    std::vector<assets::SortingLayer>& layers = m_project->sortingLayers;
    bool changed = false;
    ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
    ImGui::TextColored(c.textMuted.vec4(),
                       "The first one listed is drawn at the back. Sort by Y draws what's lower on the screen in front, for top-down games. Renaming a layer doesn't "
                       "change the objects that name it.");
    ImGui::PopTextWrapPos();
    ImGui::Dummy({0.0f, 4.0f});
    std::optional<usize> remove, up; // `up` swaps with the one before
    for (usize i = 0; i < layers.size(); ++i) {
        assets::SortingLayer& l = layers[i];
        const bool isDefault = l.name == "Default" && std::ranges::find(layers, l.name, &assets::SortingLayer::name) == layers.begin() + static_cast<std::ptrdiff_t>(i);
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginDisabled(i == 0);
        if (ui::iconButton("##up", icons::kChevronUp, m.inputHeight, "Further back")) up = i;
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 2.0f);
        ImGui::BeginDisabled(i + 1 == layers.size());
        if (ui::iconButton("##down", icons::kChevronDown, m.inputHeight, "Further to the front")) up = i + 1;
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 6.0f);
        char name[64];
        std::snprintf(name, sizeof(name), "%s", l.name.c_str());
        ImGui::SetNextItemWidth(220.0f);
        ImGui::BeginDisabled(isDefault);
        if (ImGui::InputTextWithHint("##name", "layer name", name, sizeof(name))) {
            l.name = name;
            std::erase(l.name, '='); // project.ayana's separator
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 12.0f);
        const float y = ImGui::GetCursorPosY();
        ImGui::SetCursorPosY(y + (m.inputHeight - m.checkboxSize) * 0.5f);
        if (ui::checkbox("##byY", l.byY)) changed = true;
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetCursorPosY(y);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(c.textSecondary.vec4(), "Sort by Y");
        if (!isDefault) {
            ImGui::SameLine(0.0f, 12.0f);
            ImGui::SetCursorPosY(y);
            if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove this layer; objects in it go to Default")) remove = i;
        }
        ImGui::PopID();
    }
    std::string problem;
    for (usize i = 0; i < layers.size() && problem.empty(); ++i) {
        if (layers[i].name.empty()) problem = "Every layer needs a name; one without isn't saved.";
        for (usize k = 0; k < i && problem.empty(); ++k)
            if (layers[k].name == layers[i].name) problem = std::format("'{}' is named twice; only the first is saved.", layers[i].name);
    }
    if (!problem.empty()) ImGui::TextColored(c.statusError.vec4(), "%s", problem.c_str());
    if (up) std::swap(layers[*up - 1], layers[*up]);
    if (remove) layers.erase(layers.begin() + static_cast<std::ptrdiff_t>(*remove));
    changed |= up || remove;
    if (ui::dashedButton("##addLayer", icons::kPlus, "Add Layer", m.inputHeight)) {
        std::string name = "Layer";
        for (int n = 2; std::ranges::any_of(layers, [&](const auto& o) { return o.name == name; }); ++n) name = std::format("Layer {}", n);
        layers.push_back({name});
        changed = true;
    }
    ui::debugRect("sorting/add");
    return changed;
}

// Physics materials (M3-G step 15, D-187): named friction, bounciness and density that a Collider 2D can pick.
bool EditorApp::drawPhysicsMaterials() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    std::vector<assets::PhysicsMaterialSetting>& mats = m_project->physicsMaterials;
    bool changed = false;
    if (!mats.empty() && ImGui::BeginTable("##physMats", 5, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn("Friction", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Bounciness", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Density", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("##remove", ImGuiTableColumnFlags_WidthFixed, m.inputHeight);
        for (const char* h : {"Name", "Friction", "Bounciness", "Density", ""}) {
            ImGui::TableNextColumn();
            ImGui::TextColored(c.textSecondary.vec4(), "%s", h);
        }
        std::optional<usize> remove;
        for (usize i = 0; i < mats.size(); ++i) {
            assets::PhysicsMaterialSetting& mat = mats[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextColumn();
            char name[64];
            std::snprintf(name, sizeof(name), "%s", mat.name.c_str());
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputTextWithHint("##name", "material name", name, sizeof(name))) mat.name = name;
            if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
            const auto number = [&](const char* id, float& v, float hi) {
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-1.0f);
                ui::dragFloat(id, &v, 0.01f, 0.0f, hi, "%.2f");
                if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
            };
            number("##friction", mat.friction, 10.0f);
            number("##bounciness", mat.bounciness, 1.0f);
            number("##density", mat.density, 1000.0f);
            ImGui::TableNextColumn();
            if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove this material")) remove = i;
            ImGui::PopID();
        }
        ImGui::EndTable();
        if (remove) {
            mats.erase(mats.begin() + static_cast<std::ptrdiff_t>(*remove));
            changed = true;
        }
    }
    std::string problem;
    for (usize i = 0; i < mats.size() && problem.empty(); ++i) {
        if (mats[i].name.empty()) problem = "Every material needs a name.";
        for (usize k = 0; k < i && problem.empty(); ++k)
            if (mats[k].name == mats[i].name) problem = std::format("'{}' is named twice; colliders use the first.", mats[i].name);
    }
    if (!problem.empty()) ImGui::TextColored(c.statusError.vec4(), "%s", problem.c_str());
    if (ui::dashedButton("##addMaterial", icons::kPlus, "Add Material", m.inputHeight)) {
        std::string name = "Material";
        for (int n = 2; std::any_of(mats.begin(), mats.end(), [&](const auto& o) { return o.name == name; }); ++n)
            name = std::format("Material {}", n);
        mats.push_back({name, 0.6f, 0.0f, 1.0f});
        changed = true;
    }
    return changed;
}

// Writes project.ayana undoably (D-052): the file's text before and after; typing in a field stays one step.
void EditorApp::saveProjectSettings() {
    if (!m_project) return;
    updateWindowTitle();
    const std::filesystem::path file = m_project->root / "project.ayana";
    const auto read = [&file]() -> std::optional<std::string> {
        std::ifstream in(file, std::ios::binary);
        if (!in) return std::nullopt;
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    std::optional<std::string> before = read();
    if (!assets::saveProject(*m_project)) {
        log::error("Couldn't write {}", file.string());
        return;
    }
    log::info("Saved project settings");
    m_commands.markEdit("Change Project Settings");
    m_commands.recordWrite(file, std::move(before), read());
}

} // namespace ayana::editor
