// C# scripts in the editor (M3 step 8, D-057): build the project's game code, load it (classes for the
// Inspector's C# Script picker), run it on Play. Hot reload while playing arrives in step 9; until then, .cs
// changes made during Play are built on Stop.

#include "EditorApp.h"

#include <ayana/core/Log.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <cstring>

#include <imgui_internal.h>

namespace ayana::editor {

bool EditorApp::projectHasCSharp() const {
#if AYANA_HAS_DOTNET
    return m_project && dotnet::hasCSharpScripts(m_project->root);
#else
    return false;
#endif
}

bool EditorApp::compileCSharp(bool force) {
    m_csharpPending = false;
    if (!m_project) return true;
#if AYANA_HAS_DOTNET
    const std::filesystem::path root = m_project->root;
    if (!dotnet::hasCSharpScripts(root)) {
        m_ctx.csharpClasses.clear();
        m_ctx.csharpStatus = "No C# scripts yet: add a .cs file under Assets";
        m_csharpFailed = false;
        return true;
    }
    const bool stale = dotnet::gameAssemblyStale(root, AYANA_MANAGED_DIR);
    // Nothing changed since the last attempt: the loaded code (or the last build's errors) still stands.
    if (!force && m_csharpFailed) return false;
    if (!force && !stale && m_csharp && m_csharp->loaded()) return true;
    if (stale || force) {
        ScriptReloadEvent e;
        e.language = "C#";
        e.files = {"C# scripts"};
        m_bus.publish(e);
        const dotnet::BuildResult r = dotnet::buildGame(root, AYANA_MANAGED_DIR);
        for (const Diagnostic& d : r.diagnostics) {
            const std::filesystem::path file(d.file);
            log::diagnostic(std::format("{}({},{}): {} {}: {}", file.filename().string(), d.line, d.column,
                                        toString(d.severity), d.code, d.message),
                            d);
        }
        e.milliseconds = r.milliseconds;
        for (const Diagnostic& d : r.diagnostics)
            if (d.severity == DiagnosticSeverity::Error) e.diagnostics.push_back(d);
        if (!r.ok && e.diagnostics.empty()) // dotnet failed without a located error (no SDK, ...)
            log::error("C# build failed:\n{}", r.output);
        e.state = r.ok ? ScriptReloadEvent::State::Reloaded : ScriptReloadEvent::State::Failed;
        m_bus.publish(e);
        m_csharpFailed = !r.ok;
        if (!r.ok) {
            m_ctx.csharpStatus = "Compile errors: see the Console";
            return false;
        }
        log::info("C# scripts built in {:.0f} ms", r.milliseconds);
    }
    std::string error;
    if (!m_dotnet.started() && !m_dotnet.start(AYANA_MANAGED_DIR, error)) {
        m_ctx.csharpStatus = ".NET couldn't start: " + error;
        log::error("C#: {}", error);
        return false;
    }
    if (!m_csharp) m_csharp = std::make_unique<dotnet::CSharpScripts>(m_dotnet);
    if (!m_csharp->loadGame(dotnet::gameAssembly(root), error)) {
        m_ctx.csharpStatus = error;
        log::error("C#: {}", error);
        return false;
    }
    m_ctx.csharpClasses.clear();
    for (const dotnet::ScriptClass& c : m_csharp->classes()) m_ctx.csharpClasses.push_back({c.name, c.properties});
    m_ctx.csharpStatus = m_ctx.csharpClasses.empty() ? "No classes deriving from Ayana.Behaviour" : "";
    return true;
#else
    m_ctx.csharpClasses.clear();
    m_ctx.csharpStatus = "This editor was built without .NET (C# scripts need the .NET SDK, D-049)";
    (void)force;
    return true;
#endif
}

// --debug-csharp: run on a copy of a project that has Assets/Scripts/Spinner.cs (a Behaviour with a public
// float Speed that turns its object). Logs what the editor saw at each stage.
void EditorApp::debugCSharp(u64 frame) {
    namespace fs = std::filesystem;
    const auto find = [this](const char* name) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == name) return e;
        return scene::kNoEntity;
    };
    int& stage = m_debugCSharpStage;
    if (frame == 5) {
        std::string names;
        for (const auto& c : m_ctx.csharpClasses) names += c.name + " ";
        log::info("csharp: classes after opening the project: [{}] status '{}'", names, m_ctx.csharpStatus);
        const scene::EntityId coin = find("Coin (1)");
        if (coin == scene::kNoEntity) return;
        scene::CSharpScript cs{"Spinner", true, {}};
        scene::ScriptProperty speed;
        speed.name = "Speed";
        speed.number = 360.0;
        cs.properties = {speed};
        m_scene.set(coin, cs);
        m_commands.markEdit("Add C# Script");
        m_ctx.selectOnly(coin);
        play();
        log::info("csharp: playing {}", m_ctx.playing);
    } else if (frame == 35) {
        const scene::EntityId coin = find("Coin (1)");
        log::info("csharp: after 30 frames, Coin (1) rotation z {:.3f}, tag '{}'", m_scene.transform(coin).rotation.z,
                  m_scene.info(coin).tag);
        stop();
        // Break the script: the asset scan picks it up, the build fails.
        std::ofstream(m_assets.absolutePath("Scripts/Spinner.cs"), std::ios::app) << "\npublic class Oops { int x = }\n";
        stage = 1;
    } else if (stage == 1 && m_hasReloadStatus && m_reloadStatus.language == "C#" &&
               m_reloadStatus.state == ScriptReloadEvent::State::Failed) {
        const Diagnostic& d = m_reloadStatus.diagnostics.front();
        log::info("csharp: build failed as expected: {}:{} {} '{}'", fs::path(d.file).filename().string(), d.line, d.code,
                  d.message);
        play();
        log::info("csharp: Play with errors refused: playing {}", m_ctx.playing);
        m_ctx.selectOnly(find("Coin (1)"));
        stage = 2;
    } else if (stage >= 2 && stage < 6) {
        // Scroll the Inspector to the bottom for the screenshot (the C# Script component).
        for (ImGuiWindow* w : GImGui->Windows)
            if (std::strstr(w->Name, "###Inspector") && w->ScrollMax.y > 0.0f) ImGui::SetScrollY(w, w->ScrollMax.y);
        ++stage;
    }
}

} // namespace ayana::editor
