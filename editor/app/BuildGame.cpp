// File > Build Game (D-207): the project as a standalone game for this system, made in the background.

#include "EditorApp.h"

#include <ayana/core/Log.h>

#include <chrono>
#include <format>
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
    if (m_ctx.sceneDirty) log::warn("Build Game: the open scene has unsaved changes; the game gets the saved scene");
    packaging::Options options;
    options.project = m_project->root;
    options.progress = [](const std::string& step) { log::info("Build Game: {}...", step); };
    m_gameBuild = std::async(std::launch::async, [options = std::move(options)] { return packaging::packageGame(options); });
}

void EditorApp::pollGameBuild() {
    if (!m_gameBuild.valid() || m_gameBuild.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const packaging::Result r = m_gameBuild.get();
    if (!r.ok) {
        log::error("Build Game: {}", r.error);
        return;
    }
    log::info("Build Game: {} is ready ({:.1f} MB, {:.1f} s)", r.game.string(), static_cast<double>(r.bytes) / 1e6, r.seconds);
    if (!m_options.debugBuild) m_platform->revealInFileManager(r.game.string());
}

// --debug-build (a Sandbox copy): the menu command makes a game while the editor goes on.
void EditorApp::debugBuild(u64 frame) {
    static bool started = false;
    static std::chrono::steady_clock::time_point since;
    if (frame == 5) {
        check(canBuildGame(), "build: Build Game is available");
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
    endCheck();
}

} // namespace ayana::editor
