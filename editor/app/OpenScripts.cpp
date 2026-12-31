// Scripts compile in the background when a project is opened, and Play waits for them (D-435). Lua needs no compiling.
#include "EditorApp.h"

#include <ayana/core/Log.h>
#include <ayana/scripting/NativeModule.h>

#include <utility>

namespace ayana::editor {

bool EditorApp::scriptsCompile() const {
#if AYANA_HAS_DOTNET
    if (m_csharpBuild.valid()) return true;
#endif
    return m_cppBuild.valid();
}

std::string EditorApp::compilingText() const {
    bool csharp = false;
#if AYANA_HAS_DOTNET
    csharp = m_csharpBuild.valid();
#endif
    const bool cpp = m_cppBuild.valid();
    if (!csharp && !cpp) return {};
    return std::string("Compiling ") + (csharp && cpp ? "C# scripts and C++ module" : csharp ? "C# scripts" : "C++ module") +
           (m_waitingPlay == WaitingPlay::No ? "…" : "… then Play");
}

// What an attempt has already found wrong isn't tried again until it changes.
bool EditorApp::compileStaleScripts() {
#if AYANA_HAS_DOTNET
    if (projectHasCSharp() && !m_csharpBuild.valid() && !m_csharpFailed && dotnet::gameAssemblyStale(codeRoot(flow::Language::CSharp), dotnet::managedFolder())) startCSharpBuild();
#endif
    if (projectHasCpp() && !m_cppBuild.valid() && !(m_cppFailed && scripting::nativeModuleSourceTime(m_project->root) <= m_cppAttempt) &&
        scripting::nativeModuleStale(codeRoot(flow::Language::Cpp)))
        startCppBuild();
    return scriptsCompile();
}

void EditorApp::openScripts() {
    const bool scripted = !m_options.checkName.empty() || m_options.maxFrames > 0;
    if (!scripted || m_options.backgroundScripts) {
        // What the project before this one had wrong says nothing about it.
        m_csharpFailed = m_cppFailed = false;
        compileStaleScripts();
    }
    // What's up to date only has to be loaded, which is quick; and a scripted run has everything there before it goes on.
#if AYANA_HAS_DOTNET
    if (!m_csharpBuild.valid() || m_csharpBuildOf != m_project->root || (scripted && !m_options.backgroundScripts))
#endif
        compileCSharp();
    if (!m_cppBuild.valid() || m_cppBuildOf != m_project->root || (scripted && !m_options.backgroundScripts)) compileCpp();
}

void EditorApp::askPlay(bool fromCamera) {
    if (m_ctx.playing) return;
    if (std::exchange(m_waitingPlay, WaitingPlay::No) != WaitingPlay::No) {
        log::info("Play won't start by itself any more");
        return;
    }
    if (compileStaleScripts()) {
        m_waitingPlay = fromCamera ? WaitingPlay::FromCamera : WaitingPlay::Play;
        log::info("Play starts when the scripts are compiled");
    } else if (fromCamera) {
        playFromCamera();
    } else {
        play();
    }
}

void EditorApp::updateWaitingPlay() {
    if (m_waitingPlay == WaitingPlay::No || scriptsCompile()) return;
    if (std::exchange(m_waitingPlay, WaitingPlay::No) == WaitingPlay::FromCamera) playFromCamera();
    else play();
}

} // namespace ayana::editor
