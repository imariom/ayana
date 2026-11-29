// The C++ gameplay module in the editor (M3 step 11, D-060): build the project's Source/ (CMake, in the background
// when files change), load it (classes for the Inspector's C++ Script picker), run it on Play. Builds made while
// playing are loaded on Stop until hot reload (M3 step 12).

#include "EditorApp.h"

#include <ayana/core/Log.h>
#include <ayana/scripting/Api.h>

#include <imgui_internal.h>

#include <chrono>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <format>
#include <utility>

namespace ayana::editor {

bool EditorApp::projectHasCpp() const { return m_project && scripting::hasNativeModule(m_project->root); }

bool EditorApp::loadCppModule() {
    std::string error;
    if (!m_cppModule.load(m_project->root, error)) {
        m_ctx.nativeClasses.clear();
        m_ctx.nativeStatus = error;
        log::error("C++: {}", error);
        return false;
    }
    m_ctx.nativeClasses.clear();
    for (const scripting::ScriptClass& c : m_cppModule.runtime().classes())
        m_ctx.nativeClasses.push_back({c.name, c.properties});
    m_ctx.nativeStatus = m_ctx.nativeClasses.empty() ? "No classes registered with AYANA_BEHAVIOUR" : "";
    return true;
}

bool EditorApp::applyCppBuild(const scripting::BuildResult& r) {
    ScriptReloadEvent e;
    e.language = "C++";
    e.files = {"C++ module"};
    e.milliseconds = r.milliseconds;
    for (const Diagnostic& d : r.diagnostics) {
        log::diagnostic(std::format("{}:{}:{}: {}: {}", std::filesystem::path(d.file).filename().string(), d.line, d.column,
                                    toString(d.severity), d.message),
                        d);
        if (d.severity == DiagnosticSeverity::Error) e.diagnostics.push_back(d);
    }
    if (!r.ok && e.diagnostics.empty()) {
        log::error("C++ module build failed:\n{}", r.output);
        e.diagnostics.push_back({"C++ module", 0, 0, DiagnosticSeverity::Error, {}, "the build failed (see the Console)"});
    }
    m_cppFailed = !r.ok;
    if (!r.ok) {
        m_ctx.nativeStatus = "Compile errors: see the Console";
        e.state = ScriptReloadEvent::State::Failed;
        m_bus.publish(e);
        return false;
    }
    log::info("C++ module built in {:.0f} ms", r.milliseconds);
    if (m_ctx.playing) { // the running game keeps the loaded build until Stop (hot reload: step 12)
        m_cppPendingLoad = true;
        log::info("C++: the new build loads when you stop");
        e.state = ScriptReloadEvent::State::Reloaded;
        m_bus.publish(e);
        return true;
    }
    const bool ok = loadCppModule();
    e.state = ok ? ScriptReloadEvent::State::Reloaded : ScriptReloadEvent::State::Failed;
    m_bus.publish(e);
    return ok;
}

void EditorApp::startCppBuild() {
    if (!projectHasCpp()) return;
    if (m_cppBuild.valid()) {
        m_cppBuildQueued = true;
        return;
    }
    m_cppAttempt = scripting::nativeModuleSourceTime(m_project->root);
    ScriptReloadEvent e;
    e.language = "C++";
    e.files = {"C++ module"};
    m_bus.publish(e);
    m_cppBuild = std::async(std::launch::async, [root = m_project->root] { return scripting::buildNativeModule(root); });
}

void EditorApp::pollCppBuild() {
    if (!m_cppBuild.valid() || m_cppBuild.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const scripting::BuildResult r = m_cppBuild.get();
    if (m_project) applyCppBuild(r);
    if (std::exchange(m_cppBuildQueued, false)) startCppBuild();
}

bool EditorApp::compileCpp(bool force) {
    if (!m_project) return true;
    if (m_cppBuild.valid()) { // a background build first
        m_cppBuild.wait();
        pollCppBuild();
    }
    if (!projectHasCpp()) {
        m_ctx.nativeClasses.clear();
        m_ctx.nativeStatus = "No C++ module: add Source/CMakeLists.txt (see docs/SCRIPTING.md)";
        return true;
    }
    const bool stale = scripting::nativeModuleStale(m_project->root);
    if (!force && m_cppFailed && scripting::nativeModuleSourceTime(m_project->root) <= m_cppAttempt) return false;
    if (!force && !stale && m_cppModule.loaded()) return true;
    if (stale || force) {
        m_cppAttempt = scripting::nativeModuleSourceTime(m_project->root);
        ScriptReloadEvent e;
        e.language = "C++";
        e.files = {"C++ module"};
        m_bus.publish(e);
        return applyCppBuild(scripting::buildNativeModule(m_project->root));
    }
    return loadCppModule();
}

// --debug-cpp: on a copy of a project whose Source/ registers a Spinner (speed, label; turns its object) and whose
// scene has a Wheel with it (the cpp_modules test leaves one in build/test-projects/CppBasics).
void EditorApp::debugCpp(u64 frame) {
    const auto find = [this](const char* name) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == name) return e;
        return scene::kNoEntity;
    };
    int& stage = m_debugCppStage;
    if (frame == 5) {
        std::string names;
        for (const auto& c : m_ctx.nativeClasses) names += c.name + " ";
        log::info("cpp: classes after opening the project: [{}]", names);
        m_ctx.selectOnly(find("Wheel"));
        play();
        log::info("cpp: playing {}", m_ctx.playing);
    } else if (frame == 35) {
        const scene::EntityId wheel = find("Wheel");
        log::info("cpp: after 30 frames: tag '{}', rotation {:.1f}", m_scene.info(wheel).tag,
                  scripting::api::entity_rotation(m_scripts.context(), wheel));
        stop();
        std::ofstream(m_project->root / "Source" / "Spinner.cpp", std::ios::app) << "\nstatic int broken = ;\n";
        stage = 1;
    } else if (stage == 1 && m_hasReloadStatus && m_reloadStatus.language == "C++" &&
               m_reloadStatus.state == ScriptReloadEvent::State::Failed) {
        const Diagnostic& d = m_reloadStatus.diagnostics.front();
        log::info("cpp: background build failed as expected: {}:{} '{}'", std::filesystem::path(d.file).filename().string(),
                  d.line, d.message);
        play();
        log::info("cpp: Play with errors refused: playing {}", m_ctx.playing);
        m_ctx.selectOnly(find("Wheel"));
        stage = 2;
    } else if (stage >= 2 && stage < 6) {
        for (ImGuiWindow* w : GImGui->Windows)
            if (std::strstr(w->Name, "###Inspector") && w->ScrollMax.y > 0.0f) ImGui::SetScrollY(w, w->ScrollMax.y);
        ++stage;
    }
}

} // namespace ayana::editor

