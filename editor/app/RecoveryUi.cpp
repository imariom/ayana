// The recovery copy in the editor (polish phase 2.2, D-093): when it's written, and offering to restore one after
// a crash. The storage is Recovery.h.

#include "EditorApp.h"
#include "../panels/CodePanel.h"
#include "Widgets.h"

#include <ayana/core/Log.h>
#include <ayana/scene/SceneFile.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>

namespace ayana::editor {

namespace fs = std::filesystem;

namespace {

i64 unixTime(std::chrono::system_clock::time_point t) {
    return std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
}

// When a file was last written, in Unix seconds (0: unknown). file_clock's epoch differs per platform, so it is
// converted through "now" on both clocks.
i64 modifiedAt(const fs::path& path) {
    std::error_code ec;
    const auto written = fs::last_write_time(path, ec);
    if (ec) return 0;
    const auto age = fs::file_time_type::clock::now() - written;
    return unixTime(std::chrono::system_clock::now()) - std::chrono::duration_cast<std::chrono::seconds>(age).count();
}

std::string howLongAgo(i64 when) {
    const i64 seconds = std::max<i64>(0, unixTime(std::chrono::system_clock::now()) - when);
    const auto plural = [](i64 n, const char* unit) { return std::format("{} {}{} ago", n, unit, n == 1 ? "" : "s"); };
    if (seconds < 90) return "a moment ago";
    if (seconds < 3600) return plural(seconds / 60, "minute");
    if (seconds < 86400) return plural(seconds / 3600, "hour");
    return plural(seconds / 86400, "day");
}

} // namespace

// Scripted runs leave projects alone, except the check of this feature.
bool EditorApp::recoveryEnabled() const {
    return m_prefs.recoveryCopy && (!m_options.defaultLayout || !m_options.debugRecovery.empty());
}

// The Code panel's files with changes.
std::vector<Recovery::Copy::Code> EditorApp::unsavedCode() const {
    std::vector<Recovery::Copy::Code> code;
    if (!m_project || !m_codePanel) return code;
    for (auto& [path, text] : m_codePanel->changes())
        if (const std::string at = path.lexically_relative(m_project->root).generic_string(); !at.empty() && !at.starts_with("..")) code.push_back({at, std::move(text)});
    return code;
}

void EditorApp::writeRecovery() {
    if (!recoveryEnabled() || !m_recovery.isOpen()) return;
    // During Play the scene is the running game's: the copy made as Play started is the one that matters. Code can be written meanwhile.
    Recovery::Copy copy = m_ctx.playing ? m_recoveryCopy : Recovery::Copy{};
    if (!m_ctx.playing && m_commands.dirty())
        copy = {sceneAssetPath(), m_scene.name(), 0, scene::writeScene(m_scene, m_assets.isOpen() ? &m_assets : nullptr, &m_prefabs), {}};
    copy.code = unsavedCode();
    if (copy.scene.empty() && copy.code.empty()) {
        m_recovery.clear();
        m_recoveryCopy = {};
        return;
    }
    if (m_recovery.hasCopy() && copy.scene == m_recoveryCopy.scene && copy.scenePath == m_recoveryCopy.scenePath && copy.code == m_recoveryCopy.code) return;
    copy.savedAt = unixTime(std::chrono::system_clock::now());
    std::string error;
    if (m_recovery.write(copy, &error)) {
        m_recoveryCopy = std::move(copy);
        m_recoveryFailed = false;
    } else if (!m_recoveryFailed) { // once, not every minute
        m_recoveryFailed = true;
        log::warn("Couldn't keep a recovery copy of your unsaved work: {}", error);
    }
}

void EditorApp::updateRecovery(float dt) {
    if (!recoveryEnabled()) {
        if (m_recovery.hasCopy()) m_recovery.clear(); // turned off in Preferences
        return;
    }
    const usize files = m_codePanel ? m_codePanel->unsaved().size() : 0;
    const bool code = files > 0;
    // What was saved goes from the copy at once, though there's other work in it. The scene kept as Play started stays.
    if (m_recovery.hasCopy() && (m_recoveryCopy.code.size() > files || (!m_ctx.playing && !m_commands.dirty() && !m_recoveryCopy.scene.empty()))) writeRecovery();
    switch (m_recovery.update(dt, m_commands.dirty() || code, m_ctx.playing && !code)) {
    case Recovery::Action::Write: writeRecovery(); break;
    case Recovery::Action::Clear:
        m_recovery.clear();
        m_recoveryCopy = {};
        break;
    case Recovery::Action::Nothing: break;
    }
}

bool EditorApp::restoreRecovery() {
    if (m_foundCopies.empty()) return false;
    const Recovery::Found found = m_foundCopies.front();
    m_foundCopies.erase(m_foundCopies.begin());
    if (!found.copy.scene.empty()) {
        std::string error;
        std::optional<scene::Scene> restored =
            scene::readScene(found.copy.scene, &error, m_assets.isOpen() ? &m_assets : nullptr, nullptr, &m_prefabs);
        if (!restored) {
            log::error("Can't restore the unsaved work: {}. The copy is still at {}", error, found.file.string());
            return false;
        }
        const bool hadFile = !found.copy.scenePath.empty() && m_assets.isOpen();
        setScene(std::move(*restored), hadFile ? m_assets.absolutePath(found.copy.scenePath).string() : std::string());
        m_commands.setDirty(); // unsaved until the user saves: the file on disk isn't touched
        updateWindowTitle();
        log::info("Restored unsaved work in {}. Save to keep it.",
                  hadFile ? found.copy.scenePath : std::string("an unsaved scene"));
    }
    for (const Recovery::Copy::Code& c : found.copy.code) {
        const fs::path file = (m_project->root / c.path).lexically_normal();
        if (file.lexically_relative(m_project->root).generic_string().starts_with("..")) continue; // not the project's
        m_codePanel->restore(file, c.text);
        showPanel("Code");
        log::info("Restored unsaved work in {}. Save to keep it.", c.path);
    }
    // Keep it as this session's copy before letting go of the old one.
    m_recoveryCopy = {};
    writeRecovery();
    if (m_recovery.hasCopy()) m_recovery.discard(found);
    return true;
}

void EditorApp::drawRecoveryDialog() {
    if (m_foundCopies.empty() || m_showHub || m_ctx.playing || m_openDiscardDialog) return;
    constexpr const char* kTitle = "Restore Unsaved Work";
    if (!ImGui::IsPopupOpen(kTitle)) ImGui::OpenPopup(kTitle);
    const ThemeMetrics& m = metrics();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 14.0f});
    ImGui::SetNextWindowSize({440.0f, 0.0f});
    if (ui::beginDialog(kTitle, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings, false)) {
        const Recovery::Copy& copy = m_foundCopies.front().copy;
        std::vector<std::string> names;
        if (!copy.scene.empty()) names.push_back(copy.scenePath.empty() ? "a scene that was never saved" : copy.scenePath);
        for (const Recovery::Copy::Code& c : copy.code) names.push_back(fs::path(c.path).filename().string());
        std::string what;
        for (usize i = 0; i < names.size() && i < 4; ++i) what += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
        if (names.size() > 4) what += std::format(" and {} more", names.size() - 4);
        ImGui::TextWrapped("%s", std::format("Ayana didn't close properly. It kept your unsaved work in {}, from {}.",
                                             what, howLongAgo(copy.savedAt))
                                     .c_str());
        bool newer = !copy.scene.empty() && !copy.scenePath.empty() && m_assets.isOpen() && modifiedAt(m_assets.absolutePath(copy.scenePath)) > copy.savedAt + 2;
        for (const Recovery::Copy::Code& c : copy.code) newer = newer || (m_project && modifiedAt(m_project->root / c.path) > copy.savedAt + 2);
        if (newer) {
            ImGui::Dummy({0, 4.0f});
            ImGui::PushStyleColor(ImGuiCol_Text, colors().statusWarning.u32());
            ImGui::TextWrapped("The files were changed after this copy was made. Saving after restoring "
                               "would replace those changes.");
            ImGui::PopStyleColor();
        }
        ImGui::Dummy({0, 4.0f});
        ImGui::TextWrapped("Restoring doesn't change any file until you save.");
        ImGui::Dummy({0, 8.0f});
        if (ui::secondaryButton("##discard", nullptr, "Discard", {90.0f, m.inputHeight})) {
            m_recovery.discard(m_foundCopies.front());
            m_foundCopies.erase(m_foundCopies.begin());
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        // Keeps the copy: asked again the next time the project opens.
        if (ui::secondaryButton("##later", nullptr, "Not Now", {90.0f, m.inputHeight}) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            m_foundCopies.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ui::primaryButton("##restore", nullptr, "Restore", {90.0f, m.inputHeight})) {
            ImGui::CloseCurrentPopup();
            restoreRecovery();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

} // namespace ayana::editor
