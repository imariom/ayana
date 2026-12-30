// New C# and C++ scripts from templates (M3 step 13, D-062): Create > Script, the Assets menu and panel, and the
// Inspector's "New Script" on an empty C# / C++ Script component. Like Lua's createScriptAsset: undoable, named after
// the selected object when there is one, unique.

#include "EditorApp.h"

#include <ayana/scene/ScriptList.h>
#include <ayana/core/Log.h>

#include <cctype>
#include <filesystem>
#include <format>
#include <cstring>
#include <fstream>

#include <imgui_internal.h>

namespace ayana::editor {

namespace fs = std::filesystem;

namespace {

// "Coin (2)" -> "Coin2", "my player" -> "MyPlayer"; a valid C# / C++ identifier, PascalCase.
std::string className(std::string_view from, std::string_view fallback) {
    std::string out;
    bool upper = true;
    for (const char ch : from) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c)) {
            out += upper ? static_cast<char>(std::toupper(c)) : ch;
            upper = false;
        } else {
            upper = true;
        }
    }
    if (out.empty() || std::isdigit(static_cast<unsigned char>(out[0]))) out = std::string(fallback) + out;
    return out;
}

std::string csharpTemplate(const std::string& name) {
    return std::format(R"(using Ayana;
using System.Numerics;

/// <summary>{0}: attach it to an object with a C# Script component. See docs/SCRIPTING.md for the API.</summary>
public class {0} : Behaviour
{{
    public float Speed = 1;               // shown in the Inspector; each object can override it

    public override void OnStart()
    {{
        Engine.Print($"{{Name}} started");
    }}

    public override void OnUpdate(float dt)
    {{
    }}
}}
)",
                       name);
}

std::string cppTemplate(const std::string& name) {
    return std::format(R"(// {0}: a C++ behaviour; attach it to an object with a C++ Script component. See docs/SCRIPTING.md.
#include <ayana/module/Module.h>

using namespace ayana::module;

struct {0} : Behaviour {{
    float speed = 1.0f; // shown in the Inspector; each object can override it

    void onStart() override {{ engine::print(entity.name() + " started"); }}

    void onUpdate(float dt) override {{ (void)dt; }}
}};
AYANA_BEHAVIOUR({0}, AYANA_PROPERTY({0}, speed));
)",
                       name);
}

constexpr const char* kModuleCMake = R"(# The project's C++ gameplay module (docs/SCRIPTING.md, D-060). The editor builds it with its own CMake and
# compiler and loads it; every .cpp / .h under Source/ is part of it.
cmake_minimum_required(VERSION 3.28)
project(Game CXX)
find_package(AyanaModule REQUIRED)
ayana_add_module(Game)
)";

} // namespace

std::string EditorApp::createCSharpScript(const std::string& base, const std::string& folder) {
    if (!m_assets.isOpen()) return {};
    const std::string dirAsset = folder.empty() ? std::string("Scripts") : folder;
    const fs::path dir = m_assets.absolutePath(dirAsset);
    std::error_code ec;
    fs::create_directories(dir, ec);
    const std::string stem = className(base, "Script");
    std::string name = stem;
    for (int i = 2; fs::exists(dir / (name + ".cs"), ec); ++i) name = stem + std::to_string(i);
    {
        std::ofstream f(dir / (name + ".cs"), std::ios::binary);
        f << csharpTemplate(name);
        if (!f) return {};
    }
    m_commands.markEdit("New C# Script " + name + ".cs");
    m_commands.recordCreated(dir / (name + ".cs"));
    m_ctx.assetOps.refresh(); // the asset change starts a build
    log::info("Created {}/{}.cs (class {})", dirAsset, name, name);
    return name;
}

void EditorApp::makeCppModule(bool undoable) {
    const fs::path source = m_project->root / "Source";
    std::error_code ec;
    fs::create_directories(source, ec);
    if (fs::exists(source / "CMakeLists.txt", ec)) return;
    std::ofstream(source / "CMakeLists.txt", std::ios::binary) << kModuleCMake;
    if (undoable) m_commands.recordCreated(source / "CMakeLists.txt");
    log::info("Created Source/CMakeLists.txt: the project's C++ gameplay module");
}

std::string EditorApp::createCppBehaviour(const std::string& base) {
    if (!m_project) return {};
    const fs::path source = m_project->root / "Source";
    std::error_code ec;
    m_commands.markEdit();
    makeCppModule(true);
    const std::string stem = className(base, "Behaviour");
    std::string name = stem;
    for (int i = 2; fs::exists(source / (name + ".cpp"), ec); ++i) name = stem + std::to_string(i);
    {
        std::ofstream f(source / (name + ".cpp"), std::ios::binary);
        f << cppTemplate(name);
        if (!f) return {};
    }
    m_commands.markEdit("New C++ Behaviour " + name);
    m_commands.recordCreated(source / (name + ".cpp"));
    startCppBuild();
    log::info("Created Source/{}.cpp (class {})", name, name);
    // Source/ isn't an asset folder, so the Assets panel can't show it: the FileSystem panel comes forward with
    // the new file selected.
    m_ctx.fileSystemReveal = (source / (name + ".cpp")).string();
    m_focusPanels = {"FileSystem"};
    m_focusFrames = 2;
    return name;
}

// Create > Script > C# Script / C++ Behaviour: the file, and the script added to the selected object.
void EditorApp::createScriptForSelection(bool csharp) {
    const bool onObject = m_scene.exists(m_ctx.selected);
    const std::string base = onObject ? m_scene.name(m_ctx.selected) : (csharp ? "NewScript" : "NewBehaviour");
    const std::string cls = csharp ? createCSharpScript(base, {}) : createCppBehaviour(base);
    if (cls.empty() || !onObject) return;
    m_commands.markEdit();
    scene::addScript(m_scene, m_ctx.selected, csharp ? scene::ScriptLanguage::CSharp : scene::ScriptLanguage::Cpp, cls);
}

// --debug-scripts-ui: on a copy of a project without C# / C++ (the Sandbox): Create > Script > C# Script and C++
// Behaviour on Coin (1), the background builds, one undo of the C++ step, Play.
void EditorApp::debugScriptsUi(u64 frame) {
    const auto coin = [this] {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Coin (1)") return e;
        return scene::kNoEntity;
    };
    const auto names = [](const std::vector<EditorContext::ScriptClassInfo>& list) {
        std::string out;
        for (const auto& c : list) out += c.name + " ";
        return out;
    };
    const auto scriptNames = [this](scene::EntityId e) { // "coin.lua Coin1"
        std::string out;
        if (const scene::Scripts* list = m_scene.get<scene::Scripts>(e))
            for (const scene::ScriptEntry& entry : list->entries) {
                const std::string& source = scene::scriptSource(entry);
                out += (out.empty() ? "" : " ") + source.substr(source.find_last_of('/') + 1);
            }
        return out;
    };
    int& stage = m_debugUiStage;
    const auto reloaded = [this](const char* language) {
        return m_hasReloadStatus && m_reloadStatus.language == language &&
               m_reloadStatus.state != ScriptReloadEvent::State::Compiling;
    };
    if (frame == 5) {
        m_ctx.selectOnly(coin());
        createScriptForSelection(true);
        check(scriptNames(coin()) == "coin.lua Coin1" && fs::exists(m_assets.absolutePath("Scripts/Coin1.cs")),
              "scripts-ui: Create > Script > C# Script writes Scripts/Coin1.cs and adds it to the coin (" +
                  scriptNames(coin()) + ")");
        stage = 1;
    } else if (stage == 1 && reloaded("C#")) {
        check(m_reloadStatus.state == ScriptReloadEvent::State::Reloaded && names(m_ctx.csharpClasses) == "Coin1 ",
              "scripts-ui: the C# build in the background finds the class [" + names(m_ctx.csharpClasses) + "]");
        createScriptForSelection(false);
        check(scriptNames(coin()) == "coin.lua Coin1 Coin1" && fs::exists(m_project->root / "Source" / "CMakeLists.txt") &&
                  fs::exists(m_project->root / "Source" / "Coin1.cpp"),
              "scripts-ui: C++ Behaviour writes Source/Coin1.cpp and Source/CMakeLists.txt and adds it (" +
                  scriptNames(coin()) + ")");
        stage = 2;
    } else if (stage == 2 && reloaded("C++")) {
        check(m_reloadStatus.state == ScriptReloadEvent::State::Reloaded && names(m_ctx.nativeClasses) == "Coin1 ",
              "scripts-ui: the C++ build in the background finds the class [" + names(m_ctx.nativeClasses) + "]");
        stage = 3;
    } else if (stage == 3) {
        m_commands.undo();
        check(m_commands.redoName(0) == "New C++ Behaviour Coin1" && scriptNames(coin()) == "coin.lua Coin1" &&
                  !fs::exists(m_project->root / "Source" / "Coin1.cpp") &&
                  !fs::exists(m_project->root / "Source" / "CMakeLists.txt"),
              "scripts-ui: undo '" + m_commands.redoName(0) + "' removes the C++ files and script (" +
                  scriptNames(coin()) + ")");
        play();
        stage = 4;
    } else if (stage == 4) {
        check(m_ctx.playing, "scripts-ui: the project plays with its C# script");
        stop();
        m_ctx.selectOnly(coin());
        stage = 5;
    } else if (stage >= 5 && stage < 9) {
        for (ImGuiWindow* w : GImGui->Windows)
            if (std::strstr(w->Name, "###Inspector") && w->ScrollMax.y > 0.0f) ImGui::SetScrollY(w, w->ScrollMax.y);
        if (++stage == 9) endCheck();
    }
}

} // namespace ayana::editor

