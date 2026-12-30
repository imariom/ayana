// File > Build Game (D-207): the project as a standalone game for this system, made in the background.

#include "EditorApp.h"

#include "Fonts.h"
#include "Icons.h"
#include "Theme.h"
#include "Widgets.h"

#include "../panels/InspectorFields.h"

#include <ayana/core/Files.h>
#include <ayana/core/Log.h>
#include <ayana/scripting/Analytics.h>

#include <chrono>
#include <format>
#include <mutex>
#include <utility>

namespace ayana::editor {

bool EditorApp::canBuildGame() const {
    return m_project && !m_ctx.playing && !m_gameBuild.valid() && !m_cppBuild.valid()
#if AYANA_HAS_DOTNET
           && !m_csharpBuild.valid()
#endif
        ;
}

void EditorApp::buildGame() {
    if (!canBuildGame()) return;
    packaging::Options options;
    options.project = m_project->root;
    // From the build's thread: the window reads them each frame.
    m_buildUi.steps = std::make_shared<BuildSteps>();
    options.progress = [steps = m_buildUi.steps](const std::string& step) {
        log::info("Build Game: {}...", step);
        const std::scoped_lock lock(steps->mutex);
        steps->names.push_back(step);
    };
    m_buildUi.started = ImGui::GetTime();
    m_buildUi.result.reset();
    m_gameBuild = std::async(std::launch::async, [options = std::move(options)] { return packaging::packageGame(options); });
}

void EditorApp::pollGameBuild() {
    if (!m_gameBuild.valid() || m_gameBuild.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    m_buildUi.result = m_gameBuild.get();
    const packaging::Result& r = *m_buildUi.result;
    if (r.ok) log::info("Build Game: {} is ready ({:.1f} MB, {:.1f} s)", r.game.string(), static_cast<double>(r.bytes) / 1e6, r.seconds);
    else log::error("Build Game: {}", r.error);
}

// The Build Game window (D-333): what the game is called, its icon and its window, then how the build goes.
void EditorApp::drawBuildGame() {
    if (!m_buildUi.open || !m_project) return;
    const ScopedMetrics compact(compactMetrics());
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ui::beginFloatingWindow("###BuildGame", {480.0f, 600.0f}, {440.0f, 420.0f});
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (ImGui::IsWindowAppearing()) ImGui::BringWindowToDisplayFront(window);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool close = ui::floatingTitle("Build Game");
    const ImVec2 o = window->Pos;
    const float W = window->Size.x, H = window->Size.y;
    constexpr float kPad = 20.0f, kButtons = 48.0f, kHeader = 40.0f;
    const bool building = m_gameBuild.valid();

    ImGui::SetCursorScreenPos({o.x + kPad, o.y + kHeader + 14.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::BeginChild("##build", {W - kPad * 2.0f, H - kHeader - kButtons - 20.0f});
    ImGui::PopStyleVar();
    ImGui::BeginDisabled(building);
    if (drawGameSettings()) saveProjectSettings();
    ImGui::EndDisabled();
    inspector::readonlyRow("System", nullptr, packaging::hostSystem());
    inspector::readonlyRow("Goes to", nullptr, (std::filesystem::path("Builds") / packaging::hostSystem()).generic_string().c_str());

    // --- How it goes ---
    ImGui::Dummy({0.0f, 8.0f});
    std::vector<std::string> steps;
    if (m_buildUi.steps) {
        const std::scoped_lock lock(m_buildUi.steps->mutex);
        steps = m_buildUi.steps->names;
    }
    const std::optional<packaging::Result>& done = m_buildUi.result;
    if (m_ctx.sceneDirty && !building && !done) {
        ImGui::PushTextWrapPos(0.0f);
        ui::text("The open scene has changes that aren't saved. The game gets the saved scene.", fonts().regular, m.fontUi, c.statusWarning.u32());
        ImGui::PopTextWrapPos();
    }
    for (usize i = 0; i < steps.size(); ++i) {
        const bool last = i + 1 == steps.size(), failed = last && done && !done->ok, running = last && building;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 mark{p.x + 7.0f, p.y + 10.0f};
        if (running) { // turning
            const float a = static_cast<float>(ImGui::GetTime()) * 5.0f;
            dl->PathArcTo(mark, 5.0f, a, a + 4.2f, 16);
            dl->PathStroke(c.accent.u32(), 2.0f);
        } else {
            ui::drawIcon(ImGui::GetWindowDrawList(), failed ? icons::kX : icons::kCheck, mark, 13.0f, (failed ? c.statusError : c.statusOk).u32());
        }
        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi, {p.x + 22.0f, p.y + 3.0f}, (running ? c.textPrimary : c.textSecondary).u32(), steps[i]);
        ImGui::Dummy({0.0f, 20.0f});
    }
    if (building) ui::text(std::format("{:.0f} s", ImGui::GetTime() - m_buildUi.started), fonts().regular, m.fontCaption, c.textMuted.u32());
    if (done) {
        ImGui::Dummy({0.0f, 2.0f});
        ImGui::PushTextWrapPos(0.0f);
        if (done->ok) ui::text(std::format("{} is ready: {:.1f} MB, made in {:.1f} s.", done->game.filename().string(), static_cast<double>(done->bytes) / 1e6, done->seconds), fonts().semibold, m.fontUi, c.textPrimary.u32());
        else ui::text(done->error, fonts().regular, m.fontUi, c.statusError.u32());
        ImGui::PopTextWrapPos();
    }
    if (building || done) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();

    dl->AddLine({o.x + 1.0f, o.y + H - kButtons}, {o.x + W - 1.0f, o.y + H - kButtons}, c.borderPanel.u32());
    const float by = o.y + H - kButtons + (kButtons - m.fieldHeight) * 0.5f;
    if (done && done->ok) {
        ImGui::SetCursorScreenPos({o.x + kPad, by});
        if (ui::secondaryButton("##show", icons::kFolder, ui::revealLabel(), {150.0f, m.fieldHeight})) m_platform->revealInFileManager(done->game.string());
        ImGui::SetCursorScreenPos({o.x + kPad + 158.0f, by});
        const std::filesystem::path game = packaging::programOf(done->game);
        if (ui::secondaryButton("##play", icons::kPlay, "Run", {72.0f, m.fieldHeight})) m_platform->openUrl("file://" + game.string());
    }
    ImGui::SetCursorScreenPos({o.x + W - kPad - 96.0f, by});
    if (ui::primaryButton("##build", building ? nullptr : icons::kHammer, building ? "Building" : "Build", {96.0f, m.fieldHeight}) && !building) {
        if (canBuildGame()) buildGame();
        else log::warn("Build Game: stop Play and wait for the scripts to compile first");
    }
    ui::debugRect("build.build");
    ImGui::End();
    if (close) m_buildUi.open = false; // a build goes on, and says in the Console when it's done
}

// Version, icon, start scene and window: here and in Project Settings. True when something changed.
bool EditorApp::drawGameSettings() {
    using inspector::propertyLabel;
    assets::Project& p = *m_project;
    bool changed = false;
    const auto textRow = [&](const char* label, std::string& value, const char* tip, const char* hint = nullptr) { // with a hint, it may be empty
        char text[256];
        std::snprintf(text, sizeof(text), "%s", value.c_str());
        ImGui::PushID(label);
        propertyLabel(label, tip);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        const inspector::FieldStyle style;
        if (hint ? ImGui::InputTextWithHint("##text", hint, text, sizeof(text)) : ImGui::InputText("##text", text, sizeof(text)) && text[0]) value = text;
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::PopID();
    };
    const auto assetRow = [&](const char* label, std::string& value, assets::AssetType type, bool none, const char* tip) {
        ImGui::PushID(label);
        propertyLabel(label, tip);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        ui::PathFont pathFont;
        if (ui::beginCombo("##asset", value.empty() ? "None" : value.c_str(), ImGuiComboFlags_HeightLarge)) {
            if (none && ui::comboItem("None", value.empty()) && !value.empty()) value.clear(), changed = true;
            for (const assets::AssetInfo* a : m_assets.all())
                if (a->type == type && ui::comboItem(a->path.c_str(), a->path == value) && a->path != value) value = a->path, changed = true;
            ui::endCombo();
        }
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* drop = ImGui::AcceptDragDropPayload(kPayloadAsset)) {
                const std::string path(static_cast<const char*>(drop->Data), static_cast<usize>(drop->DataSize));
                if (const assets::AssetInfo* a = m_assets.find(path); a && a->type == type) value = path, changed = true;
            }
            ImGui::EndDragDropTarget();
        }
        ImGui::PopID();
    };
    textRow("Name", p.name, "The game's name, in its window and its file");
    m_ctx.projectName = p.name;
    textRow("Version", p.gameVersion, "What the system shows as the game's version: 1.0, 1.2.3, ...");
    assetRow("Icon", p.icon, assets::AssetType::Texture, true, "A picture of the project. A large square one looks best: 1024 x 1024");
    if (const render::CachedTexture* t = p.icon.empty() ? nullptr : m_textures.get(p.icon); t && !t->failed) {
        propertyLabel("");
        constexpr float kSize = 64.0f;
        const float k = kSize / static_cast<float>(std::max(t->width, t->height));
        const ImVec2 at = ImGui::GetCursorScreenPos(), size{static_cast<float>(t->width) * k, static_cast<float>(t->height) * k};
        const ImVec2 from{at.x + (kSize - size.x) * 0.5f, at.y + (kSize - size.y) * 0.5f};
        ImGui::GetWindowDrawList()->AddRectFilled(at, {at.x + kSize, at.y + kSize}, colors().bgInput.u32(), metrics().radiusButton);
        ImGui::GetWindowDrawList()->AddImage(ui::texture(t->preview), from, {from.x + size.x, from.y + size.y});
        ImGui::Dummy({kSize, kSize + 4.0f});
    }
    assetRow("Start scene", p.startScene, assets::AssetType::Scene, false, "The scene the game starts with");
    propertyLabel("Window size", "The window's width and height when the game starts");
    {
        const inspector::FieldStyle style;
        const float cross = 22.0f, each = (ImGui::GetContentRegionAvail().x - cross) * 0.5f;
        float w = static_cast<float>(p.windowWidth), h = static_cast<float>(p.windowHeight);
        ImGui::SetNextItemWidth(each);
        bool edited = ui::dragFloat("##width", &w, 1.0f, 64.0f, 16384.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SameLine(0.0f, 0.0f);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ui::drawIcon(ImGui::GetWindowDrawList(), icons::kX, {at.x + cross * 0.5f, at.y + metrics().inputHeight * 0.5f}, 10.0f, colors().textMuted.u32());
        ImGui::SameLine(0.0f, cross);
        ImGui::SetNextItemWidth(each);
        edited |= ui::dragFloat("##height", &h, 1.0f, 64.0f, 16384.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
        if (edited) {
            p.windowWidth = static_cast<u32>(w);
            p.windowHeight = static_cast<u32>(h);
            m_buildUi.sizeEdited = true;
        }
    }
    if (m_buildUi.sizeEdited && !ImGui::IsAnyItemActive()) { // once the drag or the typing is done
        m_buildUi.sizeEdited = false;
        changed = true;
    }
    propertyLabel("Full screen", "Whether the game starts in full screen");
    changed |= ui::checkboxField("##fullscreen", p.startFullscreen);
    propertyLabel("Allow mods", "Whether players can add to the finished game: folders with Lua, scenes, pictures, sounds and models, in the Mods folder beside their save data");
    changed |= ui::checkboxField("##mods", p.mods);
    ui::debugRect("build.mods");
    textRow("Analytics address", p.analyticsUrl, "Where analytics.event sends what happens in the finished game, once a player agrees: your own server's https:// address. Empty: nothing is sent", "None");
    if (!p.analyticsUrl.empty() && !scripting::Analytics::allowedAddress(p.analyticsUrl)) {
        propertyLabel("");
        ImGui::TextColored(colors().statusWarning.vec4(), "It has to start with https://");
    }
    return changed;
}

// --debug-build (a Sandbox copy): the menu command makes a game while the editor goes on.
void EditorApp::debugBuild(u64 frame) {
    static bool started = false;
    static std::chrono::steady_clock::time_point since;
    if (frame == 5) {
        check(canBuildGame(), "build: Build Game is available");
        m_buildUi.open = true;
        m_project->icon = "Textures/player.png";
        m_project->gameVersion = "1.4";
        check(assets::saveProject(*m_project), "build: the project keeps the game's icon and version");
        buildGame();
        since = std::chrono::steady_clock::now();
        started = m_gameBuild.valid();
        check(started && !canBuildGame(), "build: it runs in the background, once at a time");
    }
    if (!started) return;
    if (m_gameBuild.valid()) {
        if (std::chrono::steady_clock::now() - since < std::chrono::minutes(5)) return;
        check(false, "build: it ends within five minutes");
        return endCheck();
    }
    started = false;
    usize games = 0;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(m_project->root / "Builds" / packaging::hostSystem(), ec))
        games += !e.path().filename().string().starts_with(".");
    check(games == 1, std::format("build: the game is in Builds/{} ({} there)", packaging::hostSystem(), games));
    check(canBuildGame(), "build: and can be built again");
    check(m_buildUi.result && m_buildUi.result->ok && m_buildUi.steps && m_buildUi.steps->names.size() >= 3, "build: the window has its steps and result");
#if defined(__APPLE__)
    if (m_buildUi.result) {
        const std::filesystem::path contents = m_buildUi.result->game / "Contents";
        check(std::filesystem::file_size(contents / "Resources" / "icon.icns", ec) > 1000, "build: it has the icon");
        check(readTextFile(contents / "Info.plist").value_or("").find("<string>1.4</string>") != std::string::npos, "build: and the version");
    }
#endif
    endCheck();
}

} // namespace ayana::editor
