// The C++ gameplay module in the editor (M3 steps 11-12, D-060, D-061): build the project's Source/ (CMake, in the
// background when files change), load it (classes for the Inspector's C++ Script picker), run it on Play. A build
// made while playing is hot-reloaded: the running scripts move into it with their registered fields.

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
    refreshCppClasses();
    return true;
}

void EditorApp::refreshCppClasses() {
    m_ctx.nativeClasses.clear();
    for (const scripting::ScriptClass& c : m_cppModule.runtime().classes())
        m_ctx.nativeClasses.push_back({c.name, c.properties});
    m_ctx.nativeStatus = m_ctx.nativeClasses.empty() ? "No classes registered with AYANA_BEHAVIOUR" : "";
    writeProjectManifest();
}

bool EditorApp::applyCppBuild(const scripting::BuildResult& r, std::unique_ptr<scripting::NativeModule::Prepared> prepared,
                              const std::string& prepareError) {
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
    writeRecovery(); // loading a C++ module runs its code in the editor's process
    if (m_ctx.playing && m_cppModule.loaded() && m_cppModule.runtime().attached()) {
        // Hot reload (D-061): the running scripts move into the new build with their registered fields.
        const auto start = std::chrono::steady_clock::now();
        scripting::BehaviourRuntime::ReloadStats stats;
        std::string error = prepareError;
        const bool ok = prepared ? m_cppModule.reload(std::move(prepared), error, &stats)
                                 : m_cppModule.reload(m_project->root, error, &stats);
        const double swapMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        e.milliseconds = r.milliseconds + swapMs;
        e.instances = static_cast<usize>(stats.kept);
        if (!ok) {
            log::error("C++: {}", error);
            e.state = ScriptReloadEvent::State::Failed;
            e.diagnostics.push_back({"C++ module", 0, 0, DiagnosticSeverity::Error, {}, error});
            m_bus.publish(e);
            return false;
        }
        refreshCppClasses();
        log::info("C++ hot reload: {} script(s) kept their state (build {:.0f} ms in the background, swap {:.1f} ms)",
                  stats.kept, r.milliseconds, swapMs);
        e.state = ScriptReloadEvent::State::Reloaded;
        m_bus.publish(e);
        return true;
    }
    log::info("C++ module built in {:.0f} ms", r.milliseconds);
    bool ok;
    if (prepared) {
        std::string error;
        ok = m_cppModule.load(std::move(prepared), error);
        if (ok) refreshCppClasses();
        else log::error("C++: {}", error);
    } else {
        ok = loadCppModule();
    }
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
    m_cppBuild = std::async(std::launch::async, [root = m_project->root] {
        CppBuildJob job;
        job.result = scripting::buildNativeModule(root);
        if (job.result.ok) job.prepared = scripting::NativeModule::prepare(root, job.prepareError); // the slow part of loading
        return job;
    });
}

void EditorApp::pollCppBuild() {
    if (!m_cppBuild.valid() || m_cppBuild.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    CppBuildJob job = m_cppBuild.get();
    if (m_project) applyCppBuild(job.result, std::move(job.prepared), job.prepareError);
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

// --debug-cpp-hotreload: on a copy of the cpp_modules test's project (Source/Spinner.cpp: speed, label; the scene's
// Wheel overrides speed to 180). Play, rewrite Spinner.cpp while it runs, then break it.
void EditorApp::debugCppHotReload(u64 frame) {
    DebugHotReload& st = m_debugHot;
    const auto wheel = [this] {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Wheel") return e;
        return scene::kNoEntity;
    };
    const auto angle = [&] { return scripting::api::entity_rotation(m_scripts.context(), wheel()); };
    const std::filesystem::path file = m_project->root / "Source" / "Spinner.cpp";
    if (st.stage == 2) st.longestFrameMs = std::max(st.longestFrameMs, static_cast<double>(m_timer.deltaSeconds()) * 1000.0);
    if (frame == 5) {
        play();
        st.stage = 1;
    } else if (st.stage == 1 && frame == 40) {
        st.rotationBefore = angle();
        std::ofstream(file, std::ios::binary) << R"(#include <ayana/module/Module.h>

using namespace ayana::module;

struct Spinner : Behaviour {
    float speed = 90.0f;
    bool loud = false;
    std::string label = "spin";
    Vec3 offset{1, 2, 3};
    int ticks = 0;

    void onUpdate(float dt) override {
        entity.set_rotation(entity.rotation() + speed * dt);
        ++ticks;
        entity.set_tag("v2 speed " + std::to_string(static_cast<int>(speed)) + " ticks " + std::to_string(ticks));
    }
};
AYANA_BEHAVIOUR(Spinner, AYANA_PROPERTY(Spinner, speed), AYANA_PROPERTY(Spinner, loud), AYANA_PROPERTY(Spinner, label),
                AYANA_PROPERTY(Spinner, offset), AYANA_STATE(Spinner, ticks));
)";
        st.frameAtSave = frame;
        log::info("cpp-hotreload: saved v2 at frame {}, rotation {:.1f}", frame, st.rotationBefore);
        st.stage = 2;
    } else if (st.stage == 2 && m_hasReloadStatus && m_reloadStatus.language == "C++" &&
               m_reloadStatus.state == ScriptReloadEvent::State::Reloaded) {
        log::info("cpp-hotreload: reloaded after {} frames ({:.0f} ms, {} script(s) kept); still playing {}",
                  frame - st.frameAtSave, m_reloadStatus.milliseconds, m_reloadStatus.instances, m_ctx.playing);
        st.frameAtSave = frame;
        st.stage = 3;
    } else if (st.stage == 3 && frame == st.frameAtSave + 10) {
        log::info("cpp-hotreload: 10 frames later: tag '{}', rotation {:.1f} (was {:.1f} before the save)",
                  m_scene.info(wheel()).tag, angle(), st.rotationBefore);
        std::ofstream(file, std::ios::app) << "\nstatic int broken = ;\n";
        st.stage = 4;
    } else if (st.stage == 4 && m_hasReloadStatus && m_reloadStatus.language == "C++" &&
               m_reloadStatus.state == ScriptReloadEvent::State::Failed) {
        st.frameAtSave = frame;
        st.rotationBefore = angle();
        st.stage = 5;
    } else if (st.stage == 5 && frame == st.frameAtSave + 10) {
        log::info("cpp-hotreload: after a failed build: playing {}, rotation {:.1f} -> {:.1f}, tag '{}'", m_ctx.playing,
                  st.rotationBefore, angle(), m_scene.info(wheel()).tag);
        log::info("cpp-hotreload: longest frame while building: {:.1f} ms", st.longestFrameMs);
        stop();
        st.stage = 6;
    }
}

} // namespace ayana::editor

