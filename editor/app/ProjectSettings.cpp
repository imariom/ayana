// File > Project Settings: name, start scene, gravity (D-132), input actions (D-182), the collision layers (D-041)
// and AI agents (D-167).
// Saved to project.ayana as soon as something changes.

#include "EditorApp.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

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

void EditorApp::drawProjectSettings() {
    if (m_openProjectSettings) {
        ImGui::OpenPopup("Project Settings");
        m_openProjectSettings = false;
    }
    if (!m_project) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize({std::min(760.0f, vp->Size.x - 40.0f), std::min(640.0f, vp->Size.y - 80.0f)}, ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {20.0f, 16.0f});
    const bool open = ui::beginDialog("Project Settings", nullptr, ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    if (!open) return;
    assets::Project& p = *m_project;
    bool changed = false;
    auto heading = [&](const char* text) {
        ImGui::Dummy({0.0f, 4.0f});
        ui::text(text, fonts().semibold, m.fontUi + 2.0f, c.textPrimary.u32());
        ImGui::Dummy({0.0f, 2.0f});
    };
    auto label = [&](const char* text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(c.textSecondary.vec4(), "%s", text);
        ImGui::SameLine(140.0f);
    };

    heading("General");
    {
        char name[128];
        std::snprintf(name, sizeof(name), "%s", p.name.c_str());
        label("Name");
        ImGui::SetNextItemWidth(320.0f);
        if (ImGui::InputText("##projName", name, sizeof(name)) && name[0]) {
            p.name = name;
            m_ctx.projectName = p.name;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
        label("Start scene");
        ImGui::SetNextItemWidth(320.0f);
        {
            ui::PathFont pathFont; // scene paths (D-310)
            if (ImGui::BeginCombo("##startScene", p.startScene.empty() ? "(none)" : p.startScene.c_str())) {
                for (const assets::AssetInfo* a : m_assets.all())
                    if (a->type == assets::AssetType::Scene && ImGui::Selectable(a->path.c_str(), a->path == p.startScene)) {
                        p.startScene = a->path;
                        changed = true;
                    }
                ImGui::EndCombo();
            }
        }
        // The default language (D-191): strings fall back to it, and the game starts in it.
        label("Language");
        ImGui::SetNextItemWidth(320.0f);
        const std::vector<std::string> langs = scene::strings().languages();
        const std::string shown = !p.language.empty() ? p.language
                                  : !scene::strings().defaultLanguage().empty() ? scene::strings().defaultLanguage() + " (first found)"
                                                                                 : "(no Localization/*.strings)";
        if (ImGui::BeginCombo("##language", shown.c_str())) {
            for (const std::string& code : langs)
                if (ImGui::Selectable(code.c_str(), code == p.language) && code != p.language) {
                    p.language = code;
                    scene::loadStrings(m_assets, p.language);
                    changed = true;
                }
            ImGui::EndCombo();
        }
        label("Engine version");
        ImGui::TextColored(c.textMuted.vec4(), "%s", p.engineVersion.c_str());
    }

    ImGui::Dummy({0.0f, 6.0f});
    heading("Physics");
    {
        label("Gravity");
        bool edited = false;
        ImGui::SetNextItemWidth(100.0f);
        edited |= ui::dragFloat("##gravityX", &p.gravity.x, 0.1f, -1000.0f, 1000.0f, "X  %.2f");
        if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetNextItemWidth(100.0f);
        edited |= ui::dragFloat("##gravityY", &p.gravity.y, 0.1f, -1000.0f, 1000.0f, "Y  %.2f");
        if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::BeginDisabled(p.gravity.x == 0.0f && p.gravity.y == -20.0f);
        if (ui::secondaryButton("##gravityReset", nullptr, "Default", {72.0f, m.inputHeight})) {
            p.gravity = {0.0f, -20.0f};
            edited = changed = true;
        }
        ImGui::EndDisabled();
        if (edited && m_ctx.playing) m_physics.setGravity(p.gravity); // felt right away
        ImGui::TextColored(c.textMuted.vec4(), "World units per second squared. Scripts can change it during Play with physics.set_gravity.");
        label("Gravity 3D");
        edited = false;
        for (const auto& [id, axis, value] : {std::tuple{"##gravity3X", "X  %.2f", &p.gravity3D.x}, {"##gravity3Y", "Y  %.2f", &p.gravity3D.y}, {"##gravity3Z", "Z  %.2f", &p.gravity3D.z}}) {
            ImGui::SetNextItemWidth(100.0f);
            edited |= ui::dragFloat(id, value, 0.1f, -1000.0f, 1000.0f, axis);
            if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
            ImGui::SameLine(0.0f, 6.0f);
        }
        ImGui::NewLine();
        if (edited && m_ctx.playing && m_physics3D) m_physics3D->setGravity(p.gravity3D);
        ImGui::Dummy({0.0f, 6.0f});
        ui::text("Materials", fonts().semibold, m.fontUi + 0.5f, c.textPrimary.u32());
        changed |= drawPhysicsMaterials();
    }

    ImGui::Dummy({0.0f, 6.0f});
    heading("Sorting Layers");
    changed |= drawSortingLayers();

    ImGui::Dummy({0.0f, 6.0f});
    heading("Graphics");
    {
        label("Anti-aliasing");
        changed |= ui::checkbox("##antiAlias", p.antiAlias);
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(c.textPrimary.vec4(), "Smooth edges in 3D scenes");
        ImGui::TextColored(c.textMuted.vec4(), "Takes 4 samples for each pixel. It needs more graphics memory, and more time on slower computers.");
    }

    ImGui::Dummy({0.0f, 6.0f});
    heading("Input");
    changed |= drawInputSettings();

    ImGui::Dummy({0.0f, 6.0f});
    heading("AI");
    drawAgentSettings();

    ImGui::Dummy({0.0f, 6.0f});
    heading("Collision Layers");
    ImGui::TextColored(c.textMuted.vec4(), "Objects pick a layer in the Inspector. Name a layer to use it; changes apply on the next Play.");
    ImGui::Dummy({0.0f, 4.0f});
    // Names: four columns of four.
    if (ImGui::BeginTable("##layerNames", 4, ImGuiTableFlags_SizingStretchSame)) {
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                ImGui::TableNextColumn();
                const int l = row + col * 4;
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(c.textFaint.vec4(), "%2d", l);
                ImGui::SameLine(0.0f, 6.0f);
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

    ImGui::Dummy({0.0f, 8.0f});
    if (ui::secondaryButton("##psClose", nullptr, "Close", {90.0f, m.inputHeight}) ||
        (ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::IsAnyItemActive()))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();

    if (changed) saveProjectSettings();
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
        if (ImGui::BeginCombo("##kind", a.kind.c_str())) {
            for (const char* k : kKinds)
                if (ImGui::Selectable(k, a.kind == k)) {
                    a.kind = k;
                    changed = true;
                }
            ImGui::EndCombo();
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
                       "Sprites, tile layers, particles, water and world canvases pick a layer; the first one listed is drawn at the "
                       "back. Sort by Y draws what's lower on the screen in front, for top-down games. Renaming a layer doesn't "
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
    ImGui::TextColored(c.textMuted.vec4(), "A Collider 2D that picks a material takes its values. Changes apply on the next Play.");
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
