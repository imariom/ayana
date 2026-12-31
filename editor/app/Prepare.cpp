// What a project will need, made ready before there is one (D-437). A project's own code never runs before it's opened.
#include "EditorApp.h"

#include <imgui.h>

namespace ayana::editor {

// The system takes some 50 ms to give a sound device, which is time the window takes to open too.
void EditorApp::prepareSound() {
    if (m_options.upgradeProject || m_options.writeSampleScenes) return;
    m_soundStart = std::async(std::launch::async, [this] { m_audio.init(); });
}

void EditorApp::finishSound() {
    if (m_soundStart.valid()) m_soundStart.get();
}

// If the project that's about to open, or the last one, has C#. Only the runtime: nothing of the project is loaded. Looking for its scripts
// also has the system read its folders, so that listing them is quick later.
void EditorApp::prepareDotnet() {
#if AYANA_HAS_DOTNET
    if (m_options.upgradeProject || m_options.writeSampleScenes) return;
    std::filesystem::path dir = m_options.projectPath;
    if (dir.empty() && !m_recent.entries().empty()) dir = m_recent.entries().front().path;
    if (dir.empty()) return;
    m_dotnetStart = std::async(std::launch::async, [dir] {
        std::string error; // the build of its scripts will say it again
        if (dotnet::hasCSharpScripts(dir)) dotnet::Host().start(dotnet::managedFolder(), error);
    });
#endif
}

// The renderers of the thumbnails and the Game view, one at a time, once the Hub has come up and is still.
void EditorApp::prepareRenderers(rhi::CommandList& cmd) {
    const double now = ImGui::GetTime();
    const ImGuiIO& io = ImGui::GetIO();
    if (now - m_hub.shownAt < 0.5 || now - m_preparedAt < 0.1 || io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || io.MouseWheel != 0.0f || ImGui::IsAnyItemActive()) return;
    m_preparedAt = now;
    if (!m_thumbnailsRendered) renderThumbnails(cmd);
    else if (!m_gameRendererReady) m_gameRendererReady = m_gameRenderer.init(*m_device, rhi::Format::BGRA8Unorm);
    else if (!m_modelThumbRendererReady) m_modelThumbRendererReady = m_modelThumbRenderer.init(*m_device, rhi::Format::BGRA8Unorm);
}

} // namespace ayana::editor
