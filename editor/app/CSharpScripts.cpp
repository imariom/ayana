// C# scripts in the editor (M3 steps 8-9, D-057, D-058): build the project's game code, load it (classes for the
// Inspector's C# Script picker), run it on Play. Saving a .cs file builds in the background; while playing, the new
// code is hot-reloaded with every script's state kept.

#include "EditorApp.h"

#include <ayana/scene/ScriptList.h>
#include <ayana/core/Log.h>
#include <ayana/scripting/Api.h>

#include <filesystem>
#include <cmath>
#include <format>
#include <fstream>
#include <utility>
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

#if AYANA_HAS_DOTNET
// Applies a finished build (on the main thread): located errors in the Console, the status bar event, then the
// new code: a hot reload while playing (D-058), else a load (classes for the Inspector).
bool EditorApp::applyCSharpBuild(const dotnet::BuildResult& r) {
    const std::filesystem::path root = m_csharpRoot;
    ScriptReloadEvent e;
    e.language = "C#";
    e.files = {"C# scripts"};
    for (const Diagnostic& d : r.diagnostics) {
        log::diagnostic(std::format("{}({},{}): {} {}: {}", std::filesystem::path(d.file).filename().string(), d.line,
                                    d.column, toString(d.severity), d.code, d.message),
                        d);
        if (d.severity == DiagnosticSeverity::Error) e.diagnostics.push_back(d);
    }
    if (!r.ok && e.diagnostics.empty()) { // dotnet failed without a located error (no SDK, ...)
        log::error("C# build failed:\n{}", r.output);
        e.diagnostics.push_back({"C# scripts", 0, 0, DiagnosticSeverity::Error, {}, "the build failed (see the Console)"});
    }
    m_csharpFailed = !r.ok;
    if (!r.ok) {
        m_ctx.csharpStatus = "Compile errors: see the Console";
        e.state = ScriptReloadEvent::State::Failed;
        e.milliseconds = r.milliseconds;
        m_bus.publish(e);
        if (m_ctx.playing) log::warn("C# didn't reload: the game keeps running the last good build");
        return false;
    }
    const auto start = std::chrono::steady_clock::now();
    std::string error;
    if (!m_dotnet.started() && !m_dotnet.start(dotnet::managedFolder(), error)) {
        m_ctx.csharpStatus = ".NET couldn't start: " + error;
        log::error("C#: {}", error);
        return false;
    }
    if (!m_csharp) m_csharp = std::make_unique<dotnet::CSharpScripts>(m_dotnet);
    bool ok;
    if (m_ctx.playing && m_csharp->loaded()) {
        dotnet::CSharpScripts::ReloadStats stats;
        ok = m_csharp->reloadGame(dotnet::gameAssembly(root), error, &stats);
        e.instances = static_cast<usize>(stats.kept);
    } else {
        ok = m_csharp->loadGame(dotnet::gameAssembly(root), error);
    }
    const double swapMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    e.milliseconds = r.milliseconds + swapMs;
    if (!ok) {
        m_ctx.csharpStatus = error;
        log::error("C#: {}", error);
        e.state = ScriptReloadEvent::State::Failed;
        e.diagnostics.push_back({"C# scripts", 0, 0, DiagnosticSeverity::Error, {}, error});
        m_bus.publish(e);
        return false;
    }
    m_ctx.csharpClasses.clear();
    for (const dotnet::ScriptClass& c : m_csharp->classes()) m_ctx.csharpClasses.push_back({c.name, c.properties});
    m_ctx.csharpStatus = m_ctx.csharpClasses.empty() ? "No classes deriving from Ayana.Behaviour" : "";
    writeProjectManifest();
    e.state = ScriptReloadEvent::State::Reloaded;
    m_bus.publish(e);
    if (m_ctx.playing)
        log::info("C# hot reload: {} script(s) kept their state (build {:.0f} ms in the background, swap {:.1f} ms)",
                  e.instances, r.milliseconds, swapMs);
    else log::info("C# scripts built in {:.0f} ms", r.milliseconds);
    return true;
}
#endif

// A .cs file changed: build in the background (the editor keeps running); pollCSharpBuild applies the result.
void EditorApp::startCSharpBuild() {
#if AYANA_HAS_DOTNET
    if (!m_project || !dotnet::hasCSharpScripts(m_project->root)) {
        m_ctx.csharpClasses.clear();
        if (m_csharpBuild.valid()) m_csharpBuildQueued = true; // it's about files that are gone
        else if (m_project && m_hasReloadStatus && m_reloadStatus.language == "C#" && m_reloadStatus.state == ScriptReloadEvent::State::Compiling) {
            m_csharpFailed = false;
            ScriptReloadEvent done; // that one won't be said to have ended
            done.language = "C#";
            done.state = ScriptReloadEvent::State::Reloaded;
            m_bus.publish(done);
        }
        return;
    }
    if (m_csharpBuild.valid()) { // one at a time; the latest edits get the next one
        m_csharpBuildQueued = true;
        return;
    }
    ScriptReloadEvent e;
    e.language = "C#";
    e.files = {"C# scripts"};
    m_bus.publish(e);
    m_csharpBuildOf = m_project->root;
    if (m_ctx.csharpClasses.empty()) m_ctx.csharpStatus = "Compiling the C# scripts…";
    m_csharpBuild = std::async(std::launch::async, [root = m_csharpRoot = codeRoot(flow::Language::CSharp)] {
        return dotnet::buildGame(root, dotnet::managedFolder());
    });
#endif
}

void EditorApp::pollCSharpBuild() {
#if AYANA_HAS_DOTNET
    if (!m_csharpBuild.valid() || m_csharpBuild.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const dotnet::BuildResult r = m_csharpBuild.get();
    // Of a project that was closed meanwhile: nothing of it goes into this one.
    const bool mine = m_project && m_project->root == m_csharpBuildOf;
    // A file went while it ran, and it failed before that was noticed here (CS2001: no such source file): once more, and then it's said.
    const bool gone = !r.ok && r.output.find("CS2001") != std::string::npos && !m_csharpFileGone;
    m_csharpFileGone = gone;
    const bool again = std::exchange(m_csharpBuildQueued, false) || gone;
    // Files changed while it ran (one was renamed, or saved again): what it found wrong may not be there any more, and the next one says.
    if (mine && (r.ok || !again)) applyCSharpBuild(r);
    if (again) startCSharpBuild();
#endif
}

bool EditorApp::compileCSharp(bool force) {
    if (!m_project) return true;
#if AYANA_HAS_DOTNET
    while (m_csharpBuild.valid()) { // a background build is running: its result first, and the one after it
        m_csharpBuild.wait();
        pollCSharpBuild();
    }
    if (!dotnet::hasCSharpScripts(m_project->root)) {
        m_ctx.csharpClasses.clear();
        m_ctx.csharpStatus = "No C# scripts yet: add a .cs file under Assets";
        m_csharpFailed = false;
        return true;
    }
    const std::filesystem::path root = codeRoot(flow::Language::CSharp);
    const bool other = std::exchange(m_csharpRoot, root) != root; // a graph is watched now, or no longer
    const bool stale = dotnet::gameAssemblyStale(root, dotnet::managedFolder());
    // Nothing changed since the last attempt: the loaded code (or the last build's errors) still stands.
    if (!force && !other && m_csharpFailed) return false;
    if (!force && !other && !stale && m_csharp && m_csharp->loaded()) return true;
    if (stale || force) {
        ScriptReloadEvent e;
        e.language = "C#";
        e.files = {"C# scripts"};
        m_bus.publish(e);
        return applyCSharpBuild(dotnet::buildGame(root, dotnet::managedFolder()));
    }
    return applyCSharpBuild(dotnet::BuildResult{true, 0.0, {}, {}}); // up to date: just load it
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
        check(names == "Spinner " && m_ctx.csharpStatus.empty(),
              "csharp: opening the project builds its C# and finds Spinner [" + names + "] '" + m_ctx.csharpStatus + "'");
        const scene::EntityId coin = find("Coin (1)");
        check(coin != scene::kNoEntity, "csharp: the project has Coin (1)");
        if (coin == scene::kNoEntity) {
            endCheck();
            return;
        }
        scene::ScriptEntry cs = scene::makeScript(scene::ScriptLanguage::CSharp, "Spinner");
        scene::ScriptProperty speed;
        speed.name = "Speed";
        speed.number = 90.0; // degrees a second: a quarter turn at most in the time below, never a whole one
        cs.properties = {speed};
        scene::addScript(m_scene, coin, cs);
        m_commands.markEdit("Add C# Script");
        m_ctx.selectOnly(coin);
        play();
        check(m_ctx.playing, "csharp: it plays with a C# script on the coin");
    } else if (stage == 0 && frame > 5 &&
               ((m_ctx.playing && m_playSeconds >= 0.25 && m_scene.info(find("Coin (1)")).tag == "spun") || frame == 3000)) {
        // A quarter second of Play and the third update (when Spinner tags the coin), however many frames that is: a
        // slow build (the sanitizers) ran 30 frames in a second, and a coin spun a whole turn looked unturned.
        const scene::EntityId coin = find("Coin (1)");
        check(m_scene.info(coin).tag == "spun" && std::abs(m_scene.transform(coin).rotation.z) > 0.01f,
              std::format("csharp: the script runs: it turns the coin and tags it (z {:.3f}, '{}')",
                          m_scene.transform(coin).rotation.z, m_scene.info(coin).tag));
        stop();
        allowErrors(true); // the compiler's errors, however many
        // Break the script: the asset scan picks it up, the build fails.
        std::ofstream(m_assets.absolutePath("Scripts/Spinner.cs"), std::ios::app) << "\npublic class Oops { int x = }\n";
        stage = 1;
    } else if (stage == 1 && m_hasReloadStatus && m_reloadStatus.language == "C#" &&
               m_reloadStatus.state == ScriptReloadEvent::State::Failed) {
        const Diagnostic& d = m_reloadStatus.diagnostics.front();
        check(fs::path(d.file).filename() == "Spinner.cs" && d.code.starts_with("CS"),
              std::format("csharp: a broken save fails the build at its file and line ({}:{} {} '{}')",
                          fs::path(d.file).filename().string(), d.line, d.code, d.message));
        play();
        check(!m_ctx.playing, "csharp: Play is refused while the C# has errors");
        check(allowErrors(false) > 0, "csharp: the errors reach the Console");
        m_ctx.selectOnly(find("Coin (1)"));
        stage = 2;
    } else if (stage >= 2 && stage < 6) {
        // Scroll the Inspector to the bottom for the screenshot (the C# Script component).
        for (ImGuiWindow* w : GImGui->Windows)
            if (std::strstr(w->Name, "###Inspector") && w->ScrollMax.y > 0.0f) ImGui::SetScrollY(w, w->ScrollMax.y);
        if (++stage == 6) endCheck();
    }
}

// --debug-hotreload: on a copy of a project with Assets/Scripts/Spinner.cs (step 8's: public float Speed, public
// string Note; it turns its object and sets its tag to Note). Play, then rewrite Spinner.cs while it runs.
void EditorApp::debugHotReload(u64 frame) {
    namespace fs = std::filesystem;
    DebugHotReload& st = m_debugHot;
    const auto coin = [this] {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Coin (1)") return e;
        return scene::kNoEntity;
    };
    const auto angle = [&] { return scripting::api::entity_rotation(m_scripts.context(), coin()); };
    const fs::path file = m_assets.absolutePath("Scripts/Spinner.cs");
    if (st.stage == 2) st.longestFrameMs = std::max(st.longestFrameMs, static_cast<double>(m_timer.deltaSeconds()) * 1000.0); // while building
    if (frame == 5) {
        scene::ScriptEntry cs = scene::makeScript(scene::ScriptLanguage::CSharp, "Spinner");
        scene::ScriptProperty speed;
        speed.name = "Speed";
        speed.number = 90.0;
        cs.properties = {speed};
        scene::addScript(m_scene, coin(), cs);
        play();
        st.stage = 1;
    } else if (st.stage == 1 && frame == 40) {
        st.rotationBefore = angle();
        std::ofstream(file, std::ios::binary) << R"(using Ayana;

public class Spinner : Behaviour
{
    public float Speed = 90;
    public string Note = "spinning";
    int ticks;

    public override void OnStart() => Engine.Print($"Spinner on {Name}: {Speed} deg/s");

    public override void OnUpdate(float dt)
    {
        Entity.Rotation += Speed * dt;
        ticks++;
        Entity.Tag = $"v2 speed {Speed} ticks {ticks}";
    }
}
)";
        st.frameAtSave = frame;
        log::info("hotreload: saved v2 at frame {}, rotation {:.1f}", frame, st.rotationBefore);
        st.stage = 2;
    } else if (st.stage == 2 && m_hasReloadStatus && m_reloadStatus.language == "C#" &&
               m_reloadStatus.state == ScriptReloadEvent::State::Reloaded) {
        log::info("hotreload: reloaded after {} frames ({:.0f} ms)", frame - st.frameAtSave, m_reloadStatus.milliseconds);
        check(m_reloadStatus.instances == 1 && m_ctx.playing,
              std::format("hotreload: saving a .cs file in Play reloads it into the running object ({} kept, playing {})",
                          m_reloadStatus.instances, m_ctx.playing));
        st.frameAtSave = frame;
        st.stage = 3;
    } else if (st.stage == 3 && frame == st.frameAtSave + 10) {
        check(m_scene.info(coin()).tag.starts_with("v2 speed 90 ticks") && angle() != st.rotationBefore,
              std::format("hotreload: the new code runs and the field keeps its value ('{}', rotation {:.1f} -> {:.1f})",
                          m_scene.info(coin()).tag, st.rotationBefore, angle()));
        allowErrors(true); // the compiler's errors, however many
        std::ofstream(file, std::ios::app) << "\npublic class Broken { int x = }\n";
        st.stage = 4;
    } else if (st.stage == 4 && m_hasReloadStatus && m_reloadStatus.state == ScriptReloadEvent::State::Failed) {
        st.frameAtSave = frame;
        st.rotationBefore = angle();
        st.stage = 5;
    } else if (st.stage == 5 && frame == st.frameAtSave + 10) {
        check(m_ctx.playing && angle() != st.rotationBefore && m_scene.info(coin()).tag.starts_with("v2"),
              std::format("hotreload: after a failed build the game keeps running the last good code (rotation {:.1f} -> "
                          "{:.1f}, '{}')",
                          st.rotationBefore, angle(), m_scene.info(coin()).tag));
        check(allowErrors(false) > 0, "hotreload: the failed build's errors reach the Console");
        // The build runs in the background: frames keep coming (a generous bound for slow CI machines).
        check(st.longestFrameMs < 500.0,
              std::format("hotreload: the editor keeps drawing while it builds (longest frame {:.1f} ms)", st.longestFrameMs));
        stop();
        st.stage = 6;
        endCheck();
    }
}

} // namespace ayana::editor

