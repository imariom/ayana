// The external IDE: Run > Attach Debugger (M3 step 15, D-064) and Assets > Open C# Project (M3 step 16).
//
// Ayana doesn't ship a debugger: the user's IDE attaches to the editor process (C# game code runs in the
// editor's hosted .NET runtime, C++ modules are loaded into it). This writes the attach configurations to the
// project's .vscode/launch.json with this process's id, copies the id to the clipboard and opens the project in
// the script editor from Preferences > External Tools. With Run > Wait for Debugger on, Play holds OnStart
// until the debugger is attached.

#include "EditorApp.h"
#include "Widgets.h"

#include <imgui_internal.h>

#include <ayana/core/Debugger.h>
#include <ayana/core/Log.h>

#include <imgui.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace ayana::editor {
namespace fs = std::filesystem;

namespace {

constexpr const char* kMarker = "// Written by Ayana (Run > Attach Debugger)";

// The launch.json text: attach configurations for this process, plus "pick a process" ones for ayana-player.
std::string launchJson(u32 pid, bool csharp, bool cpp) {
    std::vector<std::string> configs;
    if (csharp) {
        // The C# extension's coreclr debugger. The game code is a Debug build with portable PDBs.
        configs.push_back(std::format(R"j(    {{
      "name": "Ayana: Attach C# (editor)",
      "type": "coreclr",
      "request": "attach",
      "processId": {},
      "justMyCode": true
    }})j",
                                      pid));
        configs.push_back(R"j(    {
      "name": "Ayana: Attach C# (player)",
      "type": "coreclr",
      "request": "attach",
      "processId": "${command:pickProcess}"
    })j");
    }
    if (cpp) {
#if defined(_WIN32)
        configs.push_back(std::format(R"j(    {{
      "name": "Ayana: Attach C++ (editor)",
      "type": "cppvsdbg",
      "request": "attach",
      "processId": {}
    }})j",
                                      pid));
        configs.push_back(R"j(    {
      "name": "Ayana: Attach C++ (player)",
      "type": "cppvsdbg",
      "request": "attach",
      "processId": "${command:pickProcess}"
    })j");
#else
        // CodeLLDB.
        configs.push_back(std::format(R"j(    {{
      "name": "Ayana: Attach C++ (editor)",
      "type": "lldb",
      "request": "attach",
      "pid": {}
    }})j",
                                      pid));
        configs.push_back(R"j(    {
      "name": "Ayana: Attach C++ (player)",
      "type": "lldb",
      "request": "attach",
      "pid": "${command:pickMyProcess}"
    })j");
#endif
    }
    std::string out = std::string(kMarker) + std::format(": the editor's process id was {} when it was written.\n", pid);
    out += "{\n  \"version\": \"0.2.0\",\n  \"configurations\": [\n";
    for (usize i = 0; i < configs.size(); ++i) out += configs[i] + (i + 1 < configs.size() ? ",\n" : "\n");
    out += "  ]\n}\n";
    return out;
}

// The program of an editor command line ("code -g {file}:{line}" → code; "\"C:/x/y.exe\" {file}" → C:/x/y.exe).
std::string programOf(const std::string& command) {
    if (command.empty()) return {};
    if (command.front() == '"') {
        const usize end = command.find('"', 1);
        return end == std::string::npos ? command.substr(1) : command.substr(1, end - 1);
    }
    return command.substr(0, command.find(' '));
}

} // namespace

// Writes Library/Game/Game.csproj and the project's .sln (as a build would) and opens the project (D-067):
// VS Code-style editors (a folder is the workspace) get the project folder (its own window, or the one that
// has it open), where the C#
// extension loads the .sln; other editors (Rider, Visual Studio) get the .sln. With no script editor set, `code`
// is used when it's installed, else the system opens the .sln.
void EditorApp::openCSharpProject() {
#if AYANA_HAS_DOTNET
    if (!m_project) return;
    dotnet::writeGameProject(m_project->root, AYANA_MANAGED_DIR);
    const fs::path sln = dotnet::gameSolution(m_project->root);
    std::string program = programOf(m_prefs.scriptEditor);
    if (program.empty()) {
#if defined(_WIN32)
        const bool haveCode = std::system("where code >nul 2>nul") == 0;
#else
        const bool haveCode = std::system("command -v code >/dev/null 2>&1") == 0;
#endif
        if (haveCode) program = "code";
    }
    if (program.empty()) {
        log::info("C# project: {} (set a script editor in Preferences > External Tools to choose the IDE)", sln.string());
        if (!m_platform->openUrl("file://" + sln.string())) m_platform->revealInFileManager(sln.string());
        return;
    }
    const std::string name = fs::path(program).stem().string();
    const bool folderEditor = name == "code" || name == "code-insiders" || name == "cursor" || name == "codium";
    const fs::path target = folderEditor ? m_project->root : sln;
    log::info("C# project: opening {} with {}", target.string(), program);
    std::string cmd = "\"" + program + "\" " + std::string() + "\"" + target.string() + "\"";
#if defined(_WIN32)
    cmd = "start \"\" " + cmd;
#else
    cmd += " >/dev/null 2>&1 &";
#endif
    if (std::system(cmd.c_str()) != 0) log::warn("Couldn't run {}", program);
#endif
}

void EditorApp::attachDebugger() {
    if (!m_project) return;
    const u32 pid = currentProcessId();
    const bool csharp = projectHasCSharp(), cpp = projectHasCpp();
    if (!m_options.debugDebugger) ImGui::SetClipboardText(std::to_string(pid).c_str()); // scripted runs leave it
    if (!csharp && !cpp) {
        log::info("Attach Debugger: this project has no C# or C++ scripts. The editor is process {} (copied).", pid);
        return;
    }
    const fs::path dir = m_project->root / ".vscode";
    const fs::path file = dir / "launch.json";
    std::error_code ec;
    bool ours = !fs::exists(file, ec);
    if (!ours) { // only replace a launch.json Ayana wrote; never the user's own
        std::ifstream in(file);
        std::string first;
        std::getline(in, first);
        ours = first.rfind(kMarker, 0) == 0;
    }
    const std::string text = launchJson(pid, csharp, cpp);
    if (ours) {
        fs::create_directories(dir, ec);
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << text;
        if (!out) {
            log::error("Attach Debugger: couldn't write {}", file.string());
            return;
        }
        log::info("Attach Debugger: wrote {} for process {} (copied). In the IDE: Run and Debug > \"Ayana: Attach {} "
                  "(editor)\".",
                  file.string(), pid, csharp ? "C#" : "C++");
    } else {
        log::warn("Attach Debugger: {} is your own, so it wasn't changed. Attach to process {} (copied), or add these "
                  "configurations:\n{}",
                  file.string(), pid, text);
    }
    if (csharp) log::info("C# needs VS Code's C# extension (or Rider / Visual Studio); C++ needs CodeLLDB on macOS and Linux.");
    // Open the project folder in the script editor (its program, without the file / line arguments).
    if (const std::string program = programOf(m_prefs.scriptEditor); !program.empty()) {
        std::string cmd = "\"" + program + "\" \"" + m_project->root.string() + "\"";
#if defined(_WIN32)
        cmd = "start \"\" " + cmd;
#else
        cmd += " >/dev/null 2>&1 &";
#endif
        if (std::system(cmd.c_str()) != 0) log::warn("Couldn't run {}", program);
    } else {
        log::info("Set a script editor in Preferences > External Tools to open the project from here.");
    }
}

} // namespace ayana::editor

namespace ayana::editor {

// --debug-debugger (run it on a copy of a C# project: it writes .vscode/launch.json). Play with Wait for
// Debugger holds OnStart (no instances, the scene doesn't move); Attach Debugger writes launch.json with this
// process id; Open C# Project writes Game.csproj; turning the option off (as a debugger attaching would) starts
// the scripts.
void EditorApp::debugDebugger(u64 frame) {
    const auto instances = [this] {
#if AYANA_HAS_DOTNET
        return m_csharp ? m_csharp->instanceCount() : -1;
#else
        return -1;
#endif
    };
    if (frame == 5) {
        m_ctx.waitForDebugger = true;
        play();
        log::info("debugger: playing {} waiting {} instances {}", m_ctx.playing, m_ctx.waitingForDebugger, instances());
    } else if (frame == 20) {
        log::info("debugger: after 15 frames waiting {} instances {}", m_ctx.waitingForDebugger, instances());
        attachDebugger();
        std::ifstream in(m_project->root / ".vscode" / "launch.json");
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        log::info("debugger: launch.json has this process {} coreclr {}",
                  text.find(std::format("\"processId\": {}", currentProcessId())) != std::string::npos,
                  text.find("\"coreclr\"") != std::string::npos);
    } else if (frame == 22) {
        // Assets > Open C# Project, with a harmless "editor" (true) so the run doesn't open an IDE.
        const fs::path csproj = m_project->root / "Library" / "Game" / "Game.csproj";
        std::error_code ec;
        fs::remove(csproj, ec);
        m_prefs.scriptEditor = "true {file}";
        openCSharpProject();
        log::info("debugger: Open C# Project wrote Game.csproj {} and the solution {}", fs::exists(csproj, ec),
                  fs::exists(m_project->root / (m_project->root.filename().string() + ".sln"), ec));
        const std::string manifest = projectManifestJson();
        log::info("debugger: project manifest on disk {} has Spinner {} and the engine {}",
                  fs::exists(m_project->root / "Library" / "ayana-manifest.json", ec),
                  manifest.find("\"class\": \"Spinner\"") != std::string::npos,
                  manifest.find("\"functions\"") != std::string::npos);
    } else if (frame == 25) {
        m_ctx.waitForDebugger = false; // what an attaching debugger does for the wait
    } else if (frame == 30) {
        log::info("debugger: started waiting {} instances {}", m_ctx.waitingForDebugger, instances());
        stop();
    }
}

} // namespace ayana::editor

#include "../panels/FileSystemPanel.h"

namespace ayana::editor {

// --debug-filesystem (on a project copy: it adds Source/): New C++ Behaviour brings the FileSystem panel forward
// with Source/<Name>.cpp selected and visible; the filter finds it; project.ayana and Assets/ are listed; .meta
// sidecars are hidden. The last frame shows the revealed file (for a screenshot).
void EditorApp::debugFileSystem(u64 frame) {
    FileSystemPanel* panel = nullptr;
    for (auto& p : m_panels)
        if (auto* f = dynamic_cast<FileSystemPanel*>(p.get())) panel = f;
    if (!panel) return;
    const auto has = [panel](std::string_view rel) {
        const auto& rows = panel->visibleRows();
        return std::find(rows.begin(), rows.end(), rel) != rows.end();
    };
    const auto anyMeta = [panel] {
        for (const std::string& r : panel->visibleRows())
            if (r.size() > 5 && r.ends_with(".meta")) return true;
        return false;
    };
    if (frame == 5) {
        log::info("filesystem: open {} rows {} project.ayana {} Assets {} .meta shown {}", panel->open,
                  panel->visibleRows().size(), has("project.ayana"), has("Assets"), anyMeta());
        const std::string name = createCppBehaviour("Lantern");
        log::info("filesystem: created Source/{}.cpp", name);
    } else if (frame == 12) {
        log::info("filesystem: after New C++ Behaviour: selected '{}' visible {} Source expanded {} focused {}",
                  panel->selected(), has(panel->selected()), has("Source/CMakeLists.txt"), panel->tabSelected());
    }
}

} // namespace ayana::editor

namespace ayana::editor {

// --debug-menus: right-clicks the Hierarchy's first object (Level) and hovers its "Create Child" submenu, so a screenshot
// shows a context menu (shortcuts, separators, disabled rows, a submenu row) and an open submenu (STYLE.md 7).
void EditorApp::debugMenus(u64 frame) {
    ImGuiIO& io = ImGui::GetIO();
    static ImVec2 click;
    if (frame == 30) {
        ImGuiWindow* w = ImGui::FindWindowByName("###Hierarchy");
        if (!w) return;
        const ImRect r = w->ContentRegionRect;
        // The second row: the first object (the first row is the scene itself, which has no context menu).
        click = {r.Min.x + 90.0f, r.Min.y + metrics().fieldHeight + 16.0f + metrics().rowHeight};
        io.AddMousePosEvent(click.x, click.y);
    } else if (frame >= 31 && frame <= 35) {
        // The platform backend may move the mouse to the real cursor: keep it on the row while clicking.
        io.AddMousePosEvent(click.x, click.y);
        if (frame == 32) io.AddMouseButtonEvent(ImGuiMouseButton_Right, true);
        if (frame == 34) io.AddMouseButtonEvent(ImGuiMouseButton_Right, false);
    } else if (frame >= 38 && frame <= 60) {
        // The first row of the menu (Create Child), which opens at the click.
        io.AddMousePosEvent(click.x + 60.0f, click.y + metrics().menuPadding + metrics().menuRow * 0.5f);
        if (frame == 40) log::info("menus: popups open {}", GImGui->OpenPopupStack.Size);
    } else if (frame == 99999) {
        log::info("menus: popup open {}", ui::anyPopupOpen());
    }
}

} // namespace ayana::editor

#include "TabLayout.h"

namespace ayana::editor {

// --debug-tabs: clicks the × drawn on the inactive FileSystem tab (where DockChrome draws it, D-072) and checks
// that ImGui's close button is really there: the panel closes. Then the first tab's left edge vs its panel's.
void EditorApp::debugTabs(u64 frame) {
    ImGuiIO& io = ImGui::GetIO();
    static ImVec2 at;
    const auto fileSystemOpen = [this] {
        for (auto& p : m_panels)
            if (std::string_view(p->id()) == "FileSystem") return p->open;
        return false;
    };
    if (frame == 30) {
        ImGuiWindow* w = ImGui::FindWindowByName("###FileSystem");
        if (!w || !w->DockNode || !w->DockNode->TabBar) {
            log::error("tabs: no docked FileSystem tab");
            return;
        }
        ImGuiTabBar* bar = w->DockNode->TabBar;
        for (const ImGuiTabItem& t : bar->Tabs)
            if (t.Window == w) {
                const float x1 = bar->BarRect.Min.x + t.Offset + t.Width;
                at = {x1 - tabs::closeCenterFromRight(), (bar->BarRect.Min.y + bar->BarRect.Max.y) * 0.5f};
            }
        const float firstTab = bar->BarRect.Min.x + bar->Tabs[0].Offset;
        log::info("tabs: FileSystem open {}, first tab {:.1f} pt from the panel's left edge", fileSystemOpen(),
                  firstTab - w->DockNode->Pos.x);
    } else if (frame >= 31 && frame <= 36) {
        io.AddMousePosEvent(at.x, at.y);
        if (frame == 33) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == 34) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    } else if (frame == 40) {
        log::info("tabs: after clicking its x, FileSystem open {}", fileSystemOpen());
        // Then the splitter between the Hierarchy and its neighbour (D-073): hover it, then hold it.
        ImGuiWindow* h = ImGui::FindWindowByName("###Hierarchy");
        ImGuiDockNode* split = h && h->DockNode ? h->DockNode->ParentNode : nullptr;
        if (!split) return;
        const ImGuiDockNode* a = split->ChildNodes[0];
        at = {a->Pos.x + a->Size.x + 3.0f, a->Pos.y + a->Size.y * 0.5f};
    } else if (frame > 40 && frame <= 70) {
        io.AddMousePosEvent(at.x, at.y);
        ImGuiWindow* h = ImGui::FindWindowByName("###Hierarchy");
        ImGuiDockNode* split = h && h->DockNode ? h->DockNode->ParentNode : nullptr;
        if (frame == 55 && split && split->HostWindow) {
            const int nodeId = static_cast<int>(split->ID);
            const ImGuiID id = ImHashStr("##Splitter", 0, ImHashData(&nodeId, sizeof(nodeId), split->HostWindow->ID));
            log::info("tabs: splitter hovered by ImGui {}, our id matches {}", GImGui->HoveredId != 0,
                      GImGui->HoveredId == id);
        }
        if (frame == 60) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    }
}

} // namespace ayana::editor

namespace ayana::editor {

// --debug-inspector: the Player's Position fields behave like an editor's (D-084): a click types into X (digits
// don't trigger shortcuts), Enter commits as one undo step, Tab moves to the next field, and dragging Y scrubs it.
void EditorApp::debugInspector(u64 frame) {
    static std::vector<std::pair<ImVec2, ImVec2>> rects;
    static std::vector<std::pair<ImVec2, ImVec2>> fields;
    static float startX = 0.0f, startY = 0.0f;
    static scene::EntityId player = scene::kNoEntity;
    ImGuiIO& io = ImGui::GetIO();
    const auto position = [this] { return m_scene.transform(player).position; };
    const auto center = [](const std::pair<ImVec2, ImVec2>& r) {
        return ImVec2{(r.first.x + r.second.x) * 0.5f, (r.first.y + r.second.y) * 0.5f};
    };
    const auto click = [&](int field, int phase) {
        const ImVec2 c = center(fields[static_cast<usize>(field)]);
        io.AddMousePosEvent(c.x, c.y);
        if (phase == 1) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (phase == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    const auto key = [&](ImGuiKey k, int phase) { io.AddKeyEvent(k, phase == 1); };
    if (frame == 8) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") player = e;
        if (player == scene::kNoEntity) return;
        m_ctx.selectOnly(player);
        ui::collectDragFieldRects(&rects);
    }
    if (player == scene::kNoEntity) return;
    if (frame == 20) rects.clear(); // the next frame's fields only
    if (frame == 22) {
        fields = rects;
        ui::collectDragFieldRects(nullptr);
        startX = position().x;
        startY = position().y;
        log::info("inspector: {} number fields, Position X {:.2f} Y {:.2f}", fields.size(), startX, startY);
    }
    if (fields.size() < 3) return;
    // One click on X: it types, no double click needed.
    if (frame == 24) click(0, 0);
    if (frame == 25) click(0, 1);
    if (frame == 27) click(0, 2);
    if (frame == 30) log::info("inspector: after one click, typing {}", io.WantTextInput);
    if (frame == 31)
        for (const char ch : std::string("12.5")) io.AddInputCharacter(static_cast<unsigned>(ch));
    if (frame == 34) key(ImGuiKey_Tab, 1);
    if (frame == 35) key(ImGuiKey_Tab, 0);
    if (frame == 39) log::info("inspector: X typed {:.2f}, after Tab typing {}, 2D view {}", position().x, io.WantTextInput, m_ctx.is2D());
    if (frame == 40)
        for (const char ch : std::string("3.25")) io.AddInputCharacter(static_cast<unsigned>(ch));
    if (frame == 43) key(ImGuiKey_Enter, 1);
    if (frame == 44) key(ImGuiKey_Enter, 0);
    if (frame == 50) log::info("inspector: Y typed {:.2f} (Enter), typing {}", position().y, io.WantTextInput);
    // Undo restores one edit at a time.
    if (frame == 52) m_commands.undo();
    if (frame == 54) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") player = e;
        log::info("inspector: one undo -> X {:.2f} Y {:.2f} (Y back, X kept), selection kept {}", position().x,
                  position().y, m_ctx.selected == player);
    }
    // Dragging Y changes it without entering text.
    if (frame == 56) click(1, 0);
    if (frame == 57) click(1, 1);
    if (frame >= 58 && frame <= 66) {
        const ImVec2 c = center(fields[1]);
        io.AddMousePosEvent(c.x + static_cast<float>(frame - 57) * 8.0f, c.y);
    }
    if (frame == 68) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (frame == 72) log::info("inspector: dragged Y {:.2f} (was {:.2f}), typing {}", position().y, startY, io.WantTextInput);
}

} // namespace ayana::editor

namespace ayana::editor {

// --debug-lighting (D-088; use --frames 90, with --screenshot to see the view): a lamp with a Light 2D and a
// particle emitter, at night. The emitter previews outside Play without making undo steps, the Lit toggle
// switches the view's lighting, and undo removes what was added.
void EditorApp::debugLighting(u64 frame) {
    static scene::EntityId lamp = scene::kNoEntity;
    static usize before = 0;
    const auto find = [this](std::string_view name) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == name) return e;
        return scene::kNoEntity;
    };
    const auto particles = [this, &find] {
        const scene::ParticleEmitter2D* e = m_scene.get<scene::ParticleEmitter2D>(find("Lamp"));
        return e ? e->state.particles.size() : usize{0};
    };
    if (frame == 10) {
        before = m_commands.undoCount();
        m_commands.beginStep("Add Lamp");
        lamp = m_commands.create(EditorCommands::Create::Empty);
        m_commands.rename(lamp, "Lamp");
        const scene::EntityId player = find("Player");
        const math::vec3 at = player != scene::kNoEntity ? m_scene.transform(player).position : math::vec3{};
        m_scene.transform(lamp).position = {at.x + 2.0f, at.y + 1.0f, 0.0f};
        scene::Light2D light;
        light.radius = 5.0f;
        light.intensity = 1.6f;
        m_scene.set(lamp, light);
        scene::ParticleEmitter2D flame;
        flame.rate = 40.0f;
        flame.spawnArea = {0.3f, 0.1f};
        flame.speed = {0.6f, 1.4f};
        flame.startColor = {1.0f, 0.8f, 0.3f, 1.0f};
        flame.endColor = {1.0f, 0.2f, 0.05f, 0.0f};
        flame.startSize = 0.25f;
        flame.blend = render::SpriteBlend::Additive;
        flame.brightness = 2.0f;
        flame.order = 5000;
        m_scene.set(lamp, flame);
        for (const scene::EntityId e : m_scene.all())
            if (auto* cam = m_scene.get<scene::CameraComponent>(e)) {
                cam->ambientColor = {0.42f, 0.42f, 0.62f};
                cam->bloomStrength = 0.8f;
            }
        m_commands.markEdit("Add Lamp");
        m_commands.endStep();
        m_ctx.selectOnly(lamp);
        m_camera2D.position = {at.x + 2.0f, at.y + 1.0f};
    }
    if (frame == 20) log::info("lighting: {} undo step(s) added, particles {}", m_commands.undoCount() - before, particles());
    if (frame == 60)
        log::info("lighting: after 40 more frames of preview, {} step(s) added, particles {}, lights {}, lit {}",
                  m_commands.undoCount() - before, particles(), m_world.lights2D.size(), m_world.lit2D());
    if (frame == 62) m_ctx.sceneLighting2D = false;
    if (frame == 64) log::info("lighting: Unlit -> lit {}", m_world.lit2D());
    if (frame == 65) m_ctx.sceneLighting2D = true;
    if (frame == 67) log::info("lighting: Lit -> lit {}", m_world.lit2D());
    if (frame == 70) m_commands.undo();
    if (frame == 73)
        log::info("lighting: undo -> lamp gone {}, lights {}, lit {}", find("Lamp") == scene::kNoEntity,
                  m_world.lights2D.size(), m_world.lit2D());
    if (frame == 75) m_commands.redo();
    if (frame == 80) m_ctx.selectOnly(find("Lamp")); // selected for the screenshot
    if (frame == 85) log::info("lighting: redo -> lights {}, particles {}", m_world.lights2D.size(), particles());
}

} // namespace ayana::editor

#include "../panels/AssistPanel.h"

namespace ayana::editor {

// --debug-assist (D-091; --frames 200, with --screenshot to see the panel): the mock Assist panel answers two
// requests, a proposal is accepted and another rejected, and the project is exactly as it was. Also creates a
// Light 2D and a Particle Emitter 2D from the Create menu's commands, each one undo step.
void EditorApp::debugAssist(u64 frame) {
    static usize entities = 0, steps = 0;
    const auto unchanged = [this] {
        return m_scene.size() == entities && m_commands.undoCount() == steps && !m_commands.dirty();
    };
    if (frame == 10) {
        entities = m_scene.size();
        steps = m_commands.undoCount();
        showPanel("Assist");
    }
    if (frame == 20) m_assistPanel->submit(assist::kExamplePrompts[0]);
    if (frame == 100) {
        log::info("assist: {} message(s), proposal {}", m_assistPanel->messageCount(), m_assistPanel->hasProposal(1));
        m_assistPanel->decide(1, true);
    }
    if (frame == 105) log::info("assist: after Accept the project is unchanged {}", unchanged());
    if (frame == 110) m_assistPanel->submit(assist::kExamplePrompts[1]);
    if (frame == 190) {
        m_assistPanel->decide(3, false);
        log::info("assist: {} message(s), after Reject the project is unchanged {}", m_assistPanel->messageCount(),
                  unchanged());
    }
    if (frame == 192) {
        const scene::EntityId light = m_commands.create(EditorCommands::Create::Light2D);
        log::info("create: '{}' has Light 2D {}", m_scene.name(light), m_scene.has<scene::Light2D>(light));
    }
    if (frame == 194) {
        const scene::EntityId particles = m_commands.create(EditorCommands::Create::ParticleEmitter);
        log::info("create: '{}' has Particle Emitter 2D {}", m_scene.name(particles),
                  m_scene.has<scene::ParticleEmitter2D>(particles));
    }
    if (frame == 195) log::info("create: {} undo step(s) for the two", m_commands.undoCount() - steps);
    if (frame == 196) m_commands.undo();
    if (frame == 197) m_commands.undo();
    if (frame == 199) log::info("create: after two undos, objects as before {}", m_scene.size() == entities);
}

} // namespace ayana::editor

namespace ayana::editor {

// --debug-recovery <stage> (D-093; on a project copy; tests/editor/test_recovery.py runs the stages):
//   crash-edit   an unsaved object, kept by the timer, then the process dies
//   crash-play   an unsaved object, kept as Play starts, then the process dies mid-game
//   show         what an earlier crash left: the dialog stays up (for --screenshot)
//   restore      restores it, checks the file on disk is untouched, saves, and the copy goes
void EditorApp::debugRecovery(u64 frame) {
    const std::string& stage = m_options.debugRecovery;
    const auto has = [this] {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Recovered Cube") return true;
        return false;
    };
    const auto onDisk = [this] {
        std::ifstream f(m_scenePath, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {}).find("Recovered Cube") != std::string::npos;
    };
    if (stage.starts_with("crash")) {
        if (frame == 10) {
            const scene::EntityId cube = m_commands.create(EditorCommands::Create::Cube);
            m_commands.rename(cube, "Recovered Cube");
        }
        if (frame == 14) {
            if (stage == "crash-edit") updateRecovery(Recovery::kIntervalSeconds + 1.0f);
            else play();
        }
        if (frame == 20) {
            log::info("recovery: copy kept {}, playing {}, in the file {}; now the process dies", m_recovery.hasCopy(),
                      m_ctx.playing, onDisk());
            std::fflush(nullptr);
            std::abort();
        }
        return;
    }
    if (frame == 10)
        log::info("recovery: found {} cop{}, object in the opened scene {}, dirty {}", m_foundCopies.size(),
                  m_foundCopies.size() == 1 ? "y" : "ies", has(), m_commands.dirty());
    if (stage != "restore") return;
    if (frame == 12) {
        const bool ok = restoreRecovery();
        log::info("recovery: restored {}, object {}, dirty {}, in the file {}", ok, has(), m_commands.dirty(), onDisk());
    }
    if (frame == 20)
        log::info("recovery: this session keeps a copy {}, older copies left {}", m_recovery.hasCopy(),
                  m_recovery.orphans().size());
    if (frame == 22) saveScene();
    if (frame == 28)
        log::info("recovery: after Save: in the file {}, dirty {}, copy {}", onDisk(), m_commands.dirty(),
                  m_recovery.hasCopy());
}

} // namespace ayana::editor

