// The external IDE: Run > Attach Debugger (M3 step 15, D-064) and Assets > Open C# Project (M3 step 16).
//
// Ayana doesn't ship a debugger: the user's IDE attaches to the editor process (C# game code runs in the
// editor's hosted .NET runtime, C++ modules are loaded into it). This writes the attach configurations to the
// project's .vscode/launch.json with this process's id, copies the id to the clipboard and opens the project in
// the script editor from Preferences > External Tools. With Run > Wait for Debugger on, Play holds OnStart
// until the debugger is attached.

#include "ParticlePresets.h"
#include "EditorApp.h"
#include "UiKinds.h"
#include "Widgets.h"

#include <imgui_internal.h>

#include <ayana/core/Debugger.h>
#include <ayana/core/Log.h>
#include <ayana/scene/ScriptList.h>
#include <ayana/scene/Ui.h>
#include "../panels/HierarchyPanel.h"
#include "../panels/InspectorUi.h"
#include "../panels/UiDesignerPanel.h"

#include <imgui.h>

#include <cstring>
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
        light.shadows = true; // D-141: the crates cast shadows
        m_scene.set(lamp, light);
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e).starts_with("Crate")) m_scene.set<scene::ShadowCaster2D>(e, {});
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
    if (frame == 85)
        log::info("lighting: redo -> lights {}, particles {}, shadow rows {}", m_world.lights2D.size(), particles(),
                  m_world.shadowMap2D.size() / render::kShadowDirections);
}

} // namespace ayana::editor

#include "../panels/AssistPanel.h"

namespace ayana::editor {

// --debug-effects (D-139; --frames 140, with --screenshot to see the card and the chip): Create > Effects makes a
// Fire, one undo step; Start From turns it into an Explosion, one more; Pause holds the preview and makes no undo
// step; Restart replays the burst; undo and redo restore it.
void EditorApp::debugEffects(u64 frame) {
    static scene::EntityId fx = scene::kNoEntity;
    static usize before = 0;
    const auto emitter = [this] { return m_scene.exists(fx) ? m_scene.get<scene::ParticleEmitter2D>(fx) : nullptr; };
    const auto count = [&] { return emitter() ? emitter()->state.particles.size() : usize{0}; };
    static usize held = 0;
    if (frame == 10) {
        before = m_commands.undoCount();
        fx = m_commands.createEffect(ParticlePreset::Fire);
        const scene::EntityId player = [this] {
            for (const scene::EntityId e : m_scene.all())
                if (m_scene.name(e) == "Player") return e;
            return scene::kNoEntity;
        }();
        const math::vec3 at = player != scene::kNoEntity ? m_scene.transform(player).position : math::vec3{};
        m_scene.transform(fx).position = {at.x + 2.0f, at.y + 0.5f, 0.0f};
        m_camera2D.position = {at.x + 2.0f, at.y + 1.0f};
        showPanel("Inspector");
    }
    if (frame == 40)
        log::info("effects: created '{}', {} undo step(s) '{}', particles {}", m_scene.name(fx),
                  m_commands.undoCount() - before, m_commands.undoName(m_commands.undoCount() - 1), count());
    if (frame == 42) m_commands.applyEffectPreset(fx, ParticlePreset::Explosion);
    if (frame == 44)
        log::info("effects: Start From -> '{}', loop {}, burst {}, particles {}",
                  m_commands.undoName(m_commands.undoCount() - 1), emitter() && emitter()->loop,
                  emitter() ? emitter()->burst : 0, count());
    if (frame == 46) {
        m_ctx.particlesPaused = true;
        held = count();
    }
    if (frame == 70)
        log::info("effects: paused -> particles {} (held {}), {} undo step(s) in all", count(), held == count(),
                  m_commands.undoCount() - before);
    if (frame == 72) m_ctx.particlesPaused = false;
    if (frame == 110) log::info("effects: playing again -> particles {} (fading)", count());
    if (frame == 112) m_scene.restartParticles(fx);
    if (frame == 113) log::info("effects: Restart -> particles {}", count());
    if (frame == 114) m_commands.undo();
    if (frame == 116) log::info("effects: undo -> loop {} (Fire again)", emitter() && emitter()->loop);
    if (frame == 118) m_commands.undo();
    if (frame == 120) log::info("effects: undo -> gone {}", !m_scene.exists(fx) || !emitter());
    if (frame == 122) m_commands.redo();
    if (frame == 124) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Fire") fx = e;
        m_ctx.selectOnly(fx); // for the screenshot: the card, the chip and the gizmo
        log::info("effects: redo -> Fire back {}", emitter() != nullptr);
    }
}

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
#if defined(_MSC_VER)
            // A Debug CRT's abort() opens a modal "Debug Error!" dialog and the scripted check hangs on it.
            _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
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


namespace ayana::editor {

// --debug-script-cards (D-096; the Sandbox; use --frames 330, with --screenshot to see the cards): the Player
// and a coin both get hud.lua and coin.lua, and are selected together. By mouse: a card is dragged to the top,
// one is moved down from its menu, one switched off, one removed (then undone), and one added from Add
// Component. Every step reaches both objects and logs their lists.
void EditorApp::debugScriptCards(u64 frame) {
    static std::vector<ui::DebugRect> rects;
    static std::vector<ui::DebugRect> shown; // the last frame's
    static scene::EntityId player = scene::kNoEntity, coin = scene::kNoEntity;
    static usize undoStart = 0;
    ImGuiIO& io = ImGui::GetIO();
    shown = rects;
    rects.clear();
    const auto find = [this](std::string_view name) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == name) return e;
        return scene::kNoEntity;
    };
    const auto list = [this](scene::EntityId e) { // "player coin(off)"
        std::string out;
        if (const scene::Scripts* scripts = m_scene.get<scene::Scripts>(e))
            for (const scene::ScriptEntry& s : scripts->entries) {
                const std::string& source = scene::scriptSource(s);
                const std::string name = source.substr(source.find_last_of('/') + 1);
                out += (out.empty() ? "" : " ") + name.substr(0, name.find('.')) + (s.enabled ? "" : "(off)");
            }
        return out;
    };
    const auto report = [&](const char* what) {
        log::info("script-cards: {}: Player [{}], Coin (1) [{}], undo step '{}'", what, list(find("Player")),
                  list(find("Coin (1)")),
                  m_commands.undoCount() > undoStart ? m_commands.undoName(m_commands.undoCount() - 1) : "-");
    };
    // The middle of the `nth` item called `name` last frame.
    const auto at = [&](std::string_view name, usize nth = 0) -> std::optional<ImVec2> {
        for (const ui::DebugRect& r : shown)
            if (r.name == name && nth-- == 0) return ImVec2{(r.min.x + r.max.x) * 0.5f, (r.min.y + r.max.y) * 0.5f};
        return std::nullopt;
    };
    // The checkbox of card `index`: the last "header.check" drawn before the card's title.
    const auto checkbox = [&](usize index) -> std::optional<ImVec2> {
        std::optional<ImVec2> last;
        for (const ui::DebugRect& r : shown) {
            if (r.name == "header.check") last = ImVec2{(r.min.x + r.max.x) * 0.5f, (r.min.y + r.max.y) * 0.5f};
            if (r.name == std::format("card.{}", index)) return last;
        }
        return std::nullopt;
    };
    const auto more = [&](usize index) -> std::optional<ImVec2> { // the first "header.more" after the title
        bool found = false;
        for (const ui::DebugRect& r : shown) {
            if (found && r.name == "header.more") return ImVec2{(r.min.x + r.max.x) * 0.5f, (r.min.y + r.max.y) * 0.5f};
            found |= r.name == std::format("card.{}", index);
        }
        return std::nullopt;
    };
    static std::optional<ImVec2> target;
    const auto aim = [&](std::optional<ImVec2> p, const char* what) {
        target = p;
        if (!p) log::error("script-cards: no {} on screen", what);
    };
    const auto move = [&] {
        if (target) io.AddMousePosEvent(target->x, target->y);
    };
    const auto press = [&](bool down) {
        move();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
    };
    // A click that starts at `frame == start`: aim, wait a frame, press, release.
    const auto click = [&](u64 start, const auto& where, const char* what) {
        if (frame == start) aim(where(), what);
        if (frame == start || frame == start + 1) move();
        if (frame == start + 2) press(true);
        if (frame == start + 4) press(false);
    };

    ui::collectDebugRects(&rects);
    // The cards are at the bottom of the Inspector.
    if (frame > 8 && frame < 30)
        for (ImGuiWindow* w : GImGui->Windows)
            if (std::strstr(w->Name, "###Inspector") && w->ScrollMax.y > 0.0f) ImGui::SetScrollY(w, w->ScrollMax.y);

    if (frame == 8) {
        player = find("Player");
        coin = find("Coin (1)");
        if (player == scene::kNoEntity || coin == scene::kNoEntity) return;
        m_scene.remove<scene::Scripts>(coin);
        scene::addScript(m_scene, coin, scene::ScriptLanguage::Lua, "Scripts/player.lua");
        // The same two scripts on both, with ids of their own on each: they are matched by script.
        for (const scene::EntityId e : {player, coin})
            for (const char* path : {"Scripts/hud.lua", "Scripts/coin.lua"})
                scene::addScript(m_scene, e, scene::ScriptLanguage::Lua, path);
        m_commands.markEdit("Set up scripts");
        m_ctx.setSelection({coin, player}, player);
    }
    if (frame == 30) {
        undoStart = m_commands.undoCount();
        report("start");
    }
    // Drag the third card's title onto the first.
    if (frame == 32) aim(at("card.2"), "third card");
    if (frame == 32 || frame == 33) move();
    if (frame == 34) press(true);
    if (frame >= 36 && frame <= 44) {
        const auto from = at("card.2"), to = at("card.0");
        if (from && to) {
            const float t = std::min(1.0f, static_cast<float>(frame - 36) / 6.0f);
            target = ImVec2{from->x + 6.0f, from->y + (to->y - from->y) * t};
        }
        move();
    }
    if (frame == 46) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (frame == 56) report("dragged the third card to the top");
    // The first card's menu: Move Down.
    click(60, [&] { return more(0); }, "first card's menu button");
    click(74, [&] { return at("menu.Move Down"); }, "Move Down");
    if (frame == 90) report("Move Down on the first card");
    // The second card's checkbox.
    click(94, [&] { return checkbox(1); }, "second card's checkbox");
    if (frame == 110) report("clicked the second card's checkbox");
    // The third card's menu: Remove Script; then undo.
    click(114, [&] { return more(2); }, "third card's menu button");
    click(128, [&] { return at("menu.Remove Script"); }, "Remove Script");
    if (frame == 144) report("removed the third card");
    if (frame == 148) m_commands.undo();
    if (frame == 156) {
        report("one undo");
        m_ctx.setSelection({find("Coin (1)"), find("Player")}, find("Player"));
    }
    // Add Component > Lua Script > goal.lua. The button moves as the Inspector scrolls: go there first.
    if (frame > 158 && frame < 176)
        for (ImGuiWindow* w : GImGui->Windows)
            if (std::strstr(w->Name, "###Inspector") && w->ScrollMax.y > 0.0f) ImGui::SetScrollY(w, w->ScrollMax.y);
    click(178, [&] { return at("add"); }, "Add Component");
    if (frame == 192) aim(at("add.Lua Script"), "Lua Script submenu");
    if (frame >= 192 && frame <= 196) move();
    click(210, [&] { return at("add.Scripts/goal.lua"); }, "goal.lua");
    if (frame == 228) report("added goal.lua from Add Component");
    // A component's header checkbox is a step of its own too: switch the Player's first component off and undo.
    const auto sprite = [&] {
        const scene::SpriteRenderer* s = m_scene.get<scene::SpriteRenderer>(find("Player"));
        return s && s->enabled;
    };
    if (frame > 232 && frame < 250)
        for (ImGuiWindow* w : GImGui->Windows)
            if (std::strstr(w->Name, "###Inspector")) ImGui::SetScrollY(w, 0.0f);
    click(254, [&] { return at("header.check", 0); }, "the Sprite Renderer's checkbox"); // Transform has none
    if (frame == 270) log::info("script-cards: Sprite Renderer enabled {}, undo step '{}'", sprite(),
                  m_commands.undoName(m_commands.undoCount() - 1));
    if (frame == 272) m_commands.undo();
    if (frame == 280) log::info("script-cards: Sprite Renderer enabled {}, undo step '{}'", sprite(),
                  m_commands.undoName(m_commands.undoCount() - 1));
    // Scrolled down again, for the screenshot.
    if (frame > 282 && frame < 320)
        for (ImGuiWindow* w : GImGui->Windows)
            if (std::strstr(w->Name, "###Inspector") && w->ScrollMax.y > 0.0f) ImGui::SetScrollY(w, w->ScrollMax.y);
}

} // namespace ayana::editor

namespace ayana::editor {

// --debug-fonts (D-103; a Sandbox copy; --frames 200, with --screenshot to see the picker): a new UI Text, then the
// font picker on it. The "installed" fonts are the editor's own font files, so the run is the same everywhere.
// Project tab, System tab, the confirmation it asks for, the copy into Assets/Fonts, the text's font, and undo.
void EditorApp::debugFonts(u64 frame) {
    namespace fs = std::filesystem;
    static Guid text;
    const auto font = [this] {
        const scene::UiText* t = m_scene.get<scene::UiText>(m_scene.find(text));
        return t ? t->font : std::string("(no text)");
    };
    const auto openPicker = [this] {
        m_ctx.openFontPicker("", "Title", false, [this](const std::string& asset, bool crisp) {
            if (scene::UiText* t = m_scene.get<scene::UiText>(m_scene.find(text))) {
                t->font = asset;
                t->smooth = !crisp;
            }
            m_commands.markEdit("Set Font");
        });
    };
    const fs::path copied = m_assets.absolutePath("Fonts/JetBrainsMono-Regular.ttf");
    if (frame == 8) {
        m_fontPicker.systemFolders = {fs::path(AYANA_SOURCE_DIR) / "editor" / "assets" / "fonts"};
        text = m_scene.guid(m_commands.create(EditorCommands::Create::UiText));
        openPicker();
    }
    if (frame == 14) {
        log::info("fonts: project tab: {} famil{}", m_fontPicker.familyCount(), m_fontPicker.familyCount() == 1 ? "y" : "ies");
        m_fontPicker.tab = FontPicker::kSystem;
    }
    static u64 scanned = 0;
    if (frame > 14 && !scanned && m_fontPicker.systemScanned()) {
        scanned = frame;
        log::info("fonts: system tab: {} families; JetBrains Mono found {}", m_fontPicker.familyCount(),
                  m_fontPicker.select("JetBrains Mono", "Regular"));
        log::info("fonts: without confirming: '{}'", m_fontPicker.commit(m_ctx));
        m_fontPicker.confirmed = true;
        const std::string error = m_fontPicker.commit(m_ctx);
        log::info("fonts: confirmed: '{}' -> copied {}, text font '{}', picker open {}", error, fs::exists(copied), font(),
                  m_fontPicker.isOpen());
    }
    if (scanned && frame == scanned + 6) {
        m_commands.undo();
        log::info("fonts: undo '{}' -> copied {}, text font '{}'", m_commands.redoName(0), fs::exists(copied), font());
        // Left open on the System tab for the screenshot.
        openPicker();
        m_fontPicker.tab = FontPicker::kSystem;
    }
    if (scanned && frame == scanned + 8) m_fontPicker.select("Space Grotesk");
}

} // namespace ayana::editor

namespace ayana::editor {

// --debug-ui-designer (D-105; a Sandbox copy with tests/ui/ui_overlay.scene.part appended; --frames 140): the
// "Panel" element (620 x 220 at 40, 40 from the top-left) dragged 103 canvas units right and 58 down with the
// mouse (snapping to 144, 96), resized from its bottom-right corner, both undone, then nudged with an arrow key.
void EditorApp::debugUiDesigner(u64 frame) {
    static scene::EntityId panel = scene::kNoEntity;
    static ImVec2 from, to;
    ImGuiIO& io = ImGui::GetIO();
    const auto rect = [this] {
        const scene::UiRect* r = m_scene.get<scene::UiRect>(panel);
        return r ? std::format("position ({:.0f}, {:.0f}) size ({:.0f}, {:.0f})", r->position.x, r->position.y, r->size.x, r->size.y)
                 : std::string("(gone)");
    };
    const auto at = [&](math::vec2 canvasPoint) { return m_uiDesigner->toScreen(canvasPoint); };
    const auto drag = [&](u64 start, ImVec2 a, ImVec2 b) {
        if (frame == start) io.AddMousePosEvent(a.x, a.y);
        if (frame == start + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame > start + 3 && frame <= start + 13) {
            const float t = static_cast<float>(frame - start - 3) / 10.0f;
            io.AddMousePosEvent(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
        }
        if (frame == start + 16) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    if (frame == 6) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Panel") panel = e;
        if (panel == scene::kNoEntity) {
            log::error("ui-designer: no 'Panel' in the scene");
            return;
        }
        m_ctx.selectOnly(panel);
        m_focusPanels = {"UiDesigner"};
        m_focusFrames = 2;
    }
    if (panel == scene::kNoEntity) return;
    if (frame == 20) {
        log::info("ui-designer: start: {}", rect());
        const scene::UiRect& r = *m_scene.get<scene::UiRect>(panel);
        // In the band along its top, a quarter across: the Title text covers the middle (a click picks the
        // topmost element), and the corners and edge midpoints are resize handles.
        from = at({r.rect.x + r.rect.z * 0.25f, r.rect.y + 12.0f});
        to = at({r.rect.x + r.rect.z * 0.25f + 103.0f, r.rect.y + 12.0f + 58.0f});
    }
    drag(22, from, to);
    if (frame == 42) {
        log::info("ui-designer: dragged (snap 8): {}, undo step '{}'", rect(), m_commands.undoName(m_commands.undoCount() - 1));
        const scene::UiRect& r = *m_scene.get<scene::UiRect>(panel);
        from = at({r.rect.x + r.rect.z, r.rect.y + r.rect.w});
        to = at({r.rect.x + r.rect.z + 50.0f, r.rect.y + r.rect.w + 30.0f});
    }
    drag(44, from, to);
    if (frame == 64) log::info("ui-designer: resized from the corner: {}, undo step '{}'", rect(), m_commands.undoName(m_commands.undoCount() - 1));
    if (frame == 66) m_commands.undo();
    if (frame == 68) m_commands.undo();
    if (frame == 72) log::info("ui-designer: two undos: {}", rect());
    if (frame == 74) io.AddMousePosEvent(at({1200, 900}).x, at({1200, 900}).y); // over the canvas, off the panel
    if (frame == 80) io.AddKeyEvent(ImGuiKey_RightArrow, true);
    if (frame == 81) io.AddKeyEvent(ImGuiKey_RightArrow, false);
    if (frame == 86) log::info("ui-designer: the right arrow: {}, selected '{}'", rect(), m_scene.name(m_ctx.selected));
    // 3.9 (D-109): a toggle, a slider and a progress bar from Create, placed below the panel.
    if (frame == 90) {
        const scene::EntityId canvas = scene::canvasOf(m_scene, panel);
        using C = EditorCommands::Create;
        const C kinds[] = {C::UiToggle, C::UiSlider, C::UiProgressBar};
        for (int i = 0; i < 3; ++i) {
            const scene::EntityId e = m_commands.create(kinds[i], canvas);
            if (scene::UiRect* r = m_scene.get<scene::UiRect>(e)) r->position = {-500.0f + 480.0f * static_cast<float>(i), 300.0f};
            if (scene::UiSlider* sl = m_scene.get<scene::UiSlider>(e)) sl->value = 0.3f;
            if (scene::UiProgressBar* b = m_scene.get<scene::UiProgressBar>(e)) b->value = 0.7f;
            log::info("ui-designer: created '{}'", m_scene.name(e));
        }
        // A scroll view, scrolled partway: its items are clipped at its edges (D-110).
        const scene::EntityId sv = m_commands.create(C::UiScrollView, canvas);
        if (scene::UiRect* r = m_scene.get<scene::UiRect>(sv)) r->position = {560.0f, -60.0f};
        if (scene::UiScrollView* v = m_scene.get<scene::UiScrollView>(sv)) v->scroll.y = 100.0f;
        log::info("ui-designer: created '{}'", m_scene.name(sv));
        // Two text inputs (D-111): one showing its placeholder, one with text, a selection and the caret.
        for (int i = 0; i < 2; ++i) {
            const scene::EntityId field = m_commands.create(C::UiTextInput, canvas);
            if (scene::UiRect* r = m_scene.get<scene::UiRect>(field)) r->position = {-500.0f + 480.0f * static_cast<float>(i), 180.0f};
            if (scene::UiTextInput* ti = m_scene.get<scene::UiTextInput>(field); ti && i == 1) {
                // Multi-line (3.24): two lines, the selection across them.
                ti->multiline = true;
                ti->text = "Ada Lovelace\nCharles Babbage";
                ti->editing = true;
                ti->anchor = 4;
                ti->caret = 20;
                if (scene::UiRect* r = m_scene.get<scene::UiRect>(field)) r->size.y = 96.0f;
                for (const scene::EntityId k : m_scene.children(field))
                    if (scene::UiText* t = m_scene.get<scene::UiText>(k)) t->verticalAlign = render::TextVAlign::Top;
            }
            log::info("ui-designer: created '{}'", m_scene.name(field));
        }
    }
    if (frame == 100)
        for (const scene::EntityId e : m_scene.all())
            if (const scene::UiScrollView* v = m_scene.get<scene::UiScrollView>(e))
                log::info("ui-designer: '{}' scrolls up to {:.0f}", m_scene.name(e), v->maxScroll.y);
    // 3.13: an element dropped at a point (what the Add Element panel's drag does), then Preview.
    static scene::EntityId toggle = scene::kNoEntity, play = scene::kNoEntity;
    const auto centre = [&](scene::EntityId e) {
        const math::vec4 r = m_scene.get<scene::UiRect>(e)->rect;
        return at({r.x + r.z * 0.5f, r.y + r.w * 0.5f});
    };
    if (frame == 102) {
        const scene::EntityId canvas = scene::canvasOf(m_scene, panel);
        createUiElement(m_ctx, EditorCommands::Create::UiButton, canvas, math::vec2{960, 160});
        for (const scene::EntityId e : m_scene.all()) {
            if (m_scene.name(e) == "Toggle") toggle = e;
            if (m_scene.name(e) == "Play Button") play = e;
        }
    }
    if (frame == 103) m_uiDesigner->stateShown = 3; // 3.16: every button as Focused, for the screenshot at 104
    if (frame == 105) m_uiDesigner->stateShown = -1;
    if (frame == 104 && m_scene.exists(m_ctx.selected)) { // laid out since
        const math::vec4 r = m_scene.get<scene::UiRect>(m_ctx.selected)->rect;
        log::info("ui-designer: dropped '{}' centred at ({:.0f}, {:.0f})", m_scene.name(m_ctx.selected), r.x + r.z * 0.5f,
                  r.y + r.w * 0.5f);
    }
    if (frame == 106) m_uiDesigner->setPreview(m_ctx, true);
    const auto click = [&](u64 start, scene::EntityId e) {
        if (e == scene::kNoEntity) return;
        if (frame == start) io.AddMousePosEvent(centre(e).x, centre(e).y);
        if (frame == start + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == start + 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    click(110, play);
    if (frame == 118) log::info("ui-designer: preview: {}", m_uiDesigner->previewMessage());
    click(120, toggle);
    if (frame == 128 && toggle != scene::kNoEntity)
        log::info("ui-designer: preview: {}; the toggle is {}", m_uiDesigner->previewMessage(),
                  m_scene.get<scene::UiToggle>(toggle)->isOn ? "on" : "off");
    if (frame == 130) m_uiDesigner->setPreview(m_ctx, false);
    if (frame == 132 && toggle != scene::kNoEntity)
        log::info("ui-designer: preview stopped: the toggle is {} again, undo step '{}'",
                  m_scene.get<scene::UiToggle>(toggle)->isOn ? "on" : "off", m_commands.undoName(m_commands.undoCount() - 1));
}

// --debug-ui-inspector anchors|borders (polish 3.14; the Sandbox copy of --debug-ui-designer, --frames 60): the
// "Play Button" given anchor presets as the popover does (plain, Alt: also move, Shift: also the pivot), then the
// popover opened ("anchors") or "Coins" made a sliced image and the border editor opened ("borders"), for a
// screenshot.
void EditorApp::debugUiInspector(u64 frame) {
    static scene::EntityId play = scene::kNoEntity, coins = scene::kNoEntity;
    const auto rect = [this] {
        const scene::UiRect* r = m_scene.get<scene::UiRect>(play);
        return r ? std::format("anchors ({:.1f}, {:.1f})-({:.1f}, {:.1f}) pivot ({:.1f}, {:.1f}) position ({:.0f}, {:.0f}) size ({:.0f}, {:.0f}) "
                               "rect ({:.0f}, {:.0f}, {:.0f}, {:.0f})",
                               r->anchorMin.x, r->anchorMin.y, r->anchorMax.x, r->anchorMax.y, r->pivot.x, r->pivot.y,
                               r->position.x, r->position.y, r->size.x, r->size.y, r->rect.x, r->rect.y, r->rect.z, r->rect.w)
                 : std::string("(gone)");
    };
    const auto preset = [](const char* name) -> const scene::AnchorPreset& {
        for (const scene::AnchorPreset& p : scene::anchorPresets())
            if (std::string_view(p.name) == name) return p;
        return scene::anchorPresets()[4];
    };
    // "eye" (an Emberwood copy; D-128): the UI Elements tree collapsed, the Pause Menu shown with the eye (the game
    // still starts with it hidden), the HUD's panel locked, then Resume selected as a click on the canvas does: the
    // tree opens down to it.
    if (m_options.debugUiInspector == "eye") {
        const auto named = [this](std::string_view name) {
            for (const scene::EntityId e : m_scene.all())
                if (m_scene.name(e) == name) return e;
            return scene::kNoEntity;
        };
        if (frame == 4) {
            m_ctx.selected = scene::kNoEntity;
            for (const auto& p : m_panels)
                if (auto* h = dynamic_cast<HierarchyPanel*>(p.get()); h && h->uiElements()) h->collapseAll(m_scene);
        }
        if (frame == 8) // out of the way
            if (const scene::EntityId title = named("Title Screen"); m_scene.exists(title) && m_scene.info(title).active)
                toggleUiShownInDesigner(m_ctx, title);
        if (frame == 9) toggleUiShownInDesigner(m_ctx, named("Pause Menu")); // one undo step each
        if (frame == 10) toggleUiLocked(m_ctx, named("Hud Panel"));
        if (frame == 12) {
            m_ctx.selectOnly(named("Resume"));
            m_focusPanels = {"UiDesigner"};
            m_focusFrames = 2;
        }
        if (frame == 30) {
            const scene::EntityId menu = named("Pause Menu"), resume = named("Resume"), hud = named("Hud Panel");
            log::info("ui-inspector: Pause Menu active in the game: {}, shown in the designer: {}; Resume shown: {}",
                      m_scene.info(menu).active, uiShownInDesigner(m_scene, menu), uiShownInDesigner(m_scene, resume));
            log::info("ui-inspector: Hud Panel locked: {}, its first child locked: {}", uiLockedSelf(m_scene, hud),
                      !m_scene.children(hud).empty() && uiLocked(m_scene, m_scene.children(hud).front()));
            log::info("ui-inspector: undo steps: '{}', '{}'", m_commands.undoName(m_commands.undoCount() - 2),
                      m_commands.undoName(m_commands.undoCount() - 1));
        }
        return;
    }
    // "menu" (an Emberwood copy): the pause menu shown, Resume selected, every button as Focused (mockup 11).
    if (m_options.debugUiInspector == "menu") {
        if (frame == 6)
            for (const scene::EntityId e : m_scene.all()) {
                if (m_scene.name(e) == "Pause Menu") m_scene.info(e).active = true;
                if (m_scene.name(e) == "Title Screen") m_scene.info(e).active = false;
            }
        if (frame == 8)
            for (const scene::EntityId e : m_scene.all())
                if (m_scene.name(e) == "Resume") {
                    m_ctx.selectOnly(e);
                    m_focusPanels = {"UiDesigner"};
                    m_focusFrames = 2;
                }
        if (frame >= 40 && m_options.debugUiInspector == "menu") // the Inspector's end: Navigation, Events (mockup 11)
            if (ImGuiWindow* w = ImGui::FindWindowByName("###Inspector")) ImGui::SetScrollY(w, w->ScrollMax.y);
        if (frame == 30) {
            m_uiDesigner->stateShown = 3;
            for (const scene::EntityId e : m_scene.all())
                if (m_scene.name(e) == "Resume" && scene::uiNavigateFrom(m_scene, e, 1) != scene::kNoEntity)
                    log::info("ui-inspector: Down from Resume goes to '{}'", m_scene.name(scene::uiNavigateFrom(m_scene, e, 1)));
        }
        return;
    }
    if (frame == 6) {
        for (const scene::EntityId e : m_scene.all()) {
            if (m_scene.name(e) == "Play Button") play = e;
            if (m_scene.name(e) == "Coins") coins = e;
        }
        if (play == scene::kNoEntity || coins == scene::kNoEntity) {
            log::error("ui-inspector: the scene needs 'Play Button' and 'Coins'");
            return;
        }
        m_ctx.selectOnly(play);
        m_focusPanels = {"UiDesigner"};
        m_focusFrames = 2;
    }
    if (play == scene::kNoEntity) return;
    if (frame == 20) log::info("ui-inspector: start: {}", rect());
    if (frame == 22) inspector::applyAnchorPreset(m_ctx, preset("Bottom Left"), {play}, false, false);
    if (frame == 24) log::info("ui-inspector: Bottom Left (stays put, pivot kept): {}", rect());
    if (frame == 26) inspector::applyAnchorPreset(m_ctx, preset("Bottom Left"), {play}, true, true);
    if (frame == 28) log::info("ui-inspector: Bottom Left with Alt and Shift (moved there): {}", rect());
    if (frame == 30) inspector::applyAnchorPreset(m_ctx, preset("Stretch Top"), {play}, true, false);
    if (frame == 32) log::info("ui-inspector: Stretch Top with Alt (fills the width): {}", rect());
    if (frame == 34) {
        m_commands.undo();
        m_commands.undo();
        m_commands.undo();
    }
    if (frame == 36) log::info("ui-inspector: three undos: {}", rect());
    // "keyboard" (3.26): the ready-made on-screen keyboard, shown with a key focused.
    if (m_options.debugUiInspector == "keyboard") {
        if (frame == 40) {
            const scene::EntityId kb = m_commands.create(EditorCommands::Create::UiKeyboard, scene::canvasOf(m_scene, play));
            m_scene.info(kb).active = true;
            for (const scene::EntityId e : m_scene.all())
                if (m_scene.name(e) == "Key g")
                    if (scene::UiButton* b = m_scene.get<scene::UiButton>(e)) b->focused = true;
            log::info("ui-inspector: keyboard '{}' with {} keys", m_scene.name(kb), [&] {
                int n = 0;
                for (const scene::EntityId e : m_scene.all()) n += m_scene.has<scene::UiKeyboardKey>(e) ? 1 : 0;
                return n;
            }());
        }
        return;
    }
    // "component" (3.18): the Play Button saved as a UI component (it stays where it was, in a wrapper), then a
    // second copy placed from the asset; the Assets panel shows the UI view.
    if (m_options.debugUiInspector == "component") {
        static math::vec4 before{};
        if (frame == 40) {
            before = m_scene.get<scene::UiRect>(play)->rect;
            const std::string error = saveUiComponent(m_ctx, play);
            log::info("ui-inspector: saved as a component{}; undo step '{}'", error.empty() ? "" : " FAILED: " + error,
                      m_commands.undoName(m_commands.undoCount() - 1));
        }
        if (frame == 43) {
            const math::vec4 r = m_scene.get<scene::UiRect>(play)->rect;
            log::info("ui-inspector: the button is still at ({:.0f}, {:.0f}, {:.0f}, {:.0f}) (was ({:.0f}, {:.0f}, {:.0f}, {:.0f})), "
                      "inside '{}' ({})",
                      r.x, r.y, r.z, r.w, before.x, before.y, before.z, before.w, m_scene.name(m_scene.parent(play)),
                      uiTypeName(m_scene, m_scene.parent(play)));
            const scene::EntityId canvas = scene::canvasOf(m_scene, play);
            const scene::EntityId copy = m_commands.instantiatePrefab("UI/Play Button.ui", canvas);
            if (m_scene.exists(copy)) {
                placeUiElementAt(m_ctx, copy, {960, 600});
                m_ctx.selectOnly(copy);
            }
        }
        if (frame == 46 && m_scene.exists(m_ctx.selected)) {
            const math::vec4 r = m_scene.get<scene::UiRect>(m_ctx.selected)->rect;
            log::info("ui-inspector: placed a copy: '{}' centred at ({:.0f}, {:.0f}), size ({:.0f}, {:.0f})", m_scene.name(m_ctx.selected),
                      r.x + r.z * 0.5f, r.y + r.w * 0.5f, r.z, r.w);
        }
        return;
    }
    if (frame == 40 && m_options.debugUiInspector == "text") { // the Text section, its Outline and Script access
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Label" && m_scene.has<scene::UiText>(e)) {
                m_ctx.selectOnly(e);
                scene::UiText& t = *m_scene.get<scene::UiText>(e);
                t.outline = true;
                t.letterSpacing = 1.5f;
                m_commands.markEdit("Outline");
                log::info("ui-inspector: text '{}' outlined", m_scene.name(e));
            }
    }
    if (frame == 40) {
        if (m_options.debugUiInspector == "borders") {
            m_ctx.selectOnly(coins);
            if (scene::UiImage* img = m_scene.get<scene::UiImage>(coins)) {
                img->mode = scene::UiImageMode::Sliced;
                img->border = {4, 4, 4, 4};
                img->columns = 1;
            }
            m_commands.markEdit("Slice");
        }
    }
    if (frame == 44) {
        if (m_options.debugUiInspector == "borders") inspector::g_openBorderEditor = true;
        else if (m_options.debugUiInspector == "anchors") inspector::g_openAnchorPresets = true;
    }
}

} // namespace ayana::editor


namespace ayana::editor {

// --debug-colliders [game] (D-135; the Sandbox; --frames 120, with --screenshot to see the handles, or with `game`
// the Game view's outlines): a 2 x 1 box collider,
// then the Edit Collider tool drags its right edge out by one unit with the mouse. The left edge stays put, the drag
// is one undo step named "Edit Collider", undo puts the box back, and redo applies the drag again.
void EditorApp::debugColliders(u64 frame) {
    static scene::EntityId crate = scene::kNoEntity;
    static usize before = 0;
    static math::vec2 from{}, to{};
    const auto box = [this]() -> const scene::Collider2D* { return m_scene.get<scene::Collider2D>(crate); };
    const auto screen = [this](math::vec2 w) {
        const math::vec2 s = m_camera2D.worldToScreen(w, m_ctx.viewportSize, m_ctx.framebufferScale);
        return math::vec2{m_ctx.viewportPos.x + s.x, m_ctx.viewportPos.y + s.y};
    };
    ImGuiIO& io = ImGui::GetIO();
    if (frame == 10) {
        m_commands.beginStep("Add Crate");
        crate = m_commands.create(EditorCommands::Create::Empty, scene::kNoEntity, math::vec3{40.0f, 40.0f, 0.0f});
        m_commands.rename(crate, "Crate");
        scene::Collider2D c;
        c.size = {2.0f, 1.0f};
        m_scene.set(crate, c);
        m_commands.markEdit("Add Crate");
        m_commands.endStep();
        m_ctx.selectOnly(crate);
        m_ctx.tileTool = kEditCollider;
        m_ctx.showGameColliders = true; // for `--debug-colliders game` (scripted runs don't save preferences)
        m_camera2D.position = {40.0f, 40.0f};
    }
    if (frame == 20) {
        before = m_commands.undoCount();
        from = screen({41.0f, 40.0f}); // the right edge's handle
        to = screen({42.0f, 40.3f});
    }
    if (frame >= 21 && frame <= 40) {
        const float t = std::clamp((static_cast<float>(frame) - 24.0f) / 12.0f, 0.0f, 1.0f);
        io.AddMousePosEvent(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t);
        if (frame == 23) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == 39) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    if (frame == 45 && box()) {
        log::info("colliders: drag -> size {:.2f} x {:.2f}, offset {:.2f} {:.2f}, {} step(s) \"{}\"", box()->size.x,
                  box()->size.y, box()->offset.x, box()->offset.y, m_commands.undoCount() - before,
                  m_commands.undoCount() ? m_commands.undoName(m_commands.undoCount() - 1) : "");
    }
    if (frame == 50) m_commands.undo();
    if (frame == 53 && box()) log::info("colliders: undo -> size {:.2f} x {:.2f}, offset {:.2f}", box()->size.x, box()->size.y, box()->offset.x);
    if (frame == 55) m_commands.redo();
    if (frame == 58 && box()) log::info("colliders: redo -> size {:.2f} x {:.2f}, offset {:.2f}", box()->size.x, box()->size.y, box()->offset.x);
    if (frame == 60) io.AddMousePosEvent(screen({42.0f, 40.0f}).x, screen({42.0f, 40.0f}).y); // hover it for the screenshot
    if (frame == 62 && m_options.debugCollidersGame) { // the Game view's outlines instead
        m_focusPanels = {"Game"};
        m_focusFrames = 2;
    }
}

// --debug-shadows (D-142; the Sandbox; --frames 110, with --screenshot to see the outline and the shadow): a lamp
// with Shadows and a triangle Shadow Caster 2D beside it. The Edit Shape tool drags the top point up with the mouse
// (one step "Edit Shadow Shape"), a double-click on the bottom edge adds a point ("Add Shadow Point"), the Delete key
// removes it again ("Delete Shadow Point") and leaves the object, and three undos give back the triangle.
void EditorApp::debugShadows(u64 frame) {
    static scene::EntityId wall = scene::kNoEntity;
    static usize before = 0;
    static math::vec2 o{}; // the wall's place: beside the player, over the ground
    const auto caster = [this]() -> const scene::ShadowCaster2D* { return m_scene.get<scene::ShadowCaster2D>(wall); };
    const auto screen = [this](math::vec2 w) {
        const math::vec2 s = m_camera2D.worldToScreen(w, m_ctx.viewportSize, m_ctx.framebufferScale);
        return math::vec2{m_ctx.viewportPos.x + s.x, m_ctx.viewportPos.y + s.y};
    };
    const auto points = [&] {
        std::string out;
        if (const scene::ShadowCaster2D* c = caster())
            for (const math::vec2 p : c->points) out += std::format("({:.2f}, {:.2f}) ", p.x, p.y);
        return out;
    };
    const auto lastStep = [this] { return m_commands.undoCount() ? m_commands.undoName(m_commands.undoCount() - 1) : ""; };
    ImGuiIO& io = ImGui::GetIO();
    if (frame == 10) {
        m_commands.beginStep("Add Shadow Test");
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") o = {m_scene.transform(e).position.x + 3.0f, m_scene.transform(e).position.y + 0.5f};
        const scene::EntityId lamp =
            m_commands.create(EditorCommands::Create::Light2D, scene::kNoEntity, math::vec3{o.x - 3.0f, o.y + 1.0f, 0.0f});
        m_scene.get<scene::Light2D>(lamp)->shadows = true;
        m_scene.get<scene::Light2D>(lamp)->radius = 7.0f;
        wall = m_commands.create(EditorCommands::Create::Empty, scene::kNoEntity, math::vec3{o.x, o.y, 0.0f});
        m_commands.rename(wall, "Wall");
        scene::ShadowCaster2D c;
        c.useCollider = false;
        c.shape = scene::ShadowShape2D::Polygon;
        c.points = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {0.0f, 1.0f}};
        m_scene.set(wall, c);
        for (const scene::EntityId e : m_scene.all())
            if (auto* cam = m_scene.get<scene::CameraComponent>(e)) cam->ambientColor = {0.25f, 0.25f, 0.4f};
        m_commands.markEdit("Add Shadow Test");
        m_commands.endStep();
        m_ctx.selectOnly(wall);
        m_ctx.tileTool = kEditCollider;
        m_ctx.snapEnabled = false;
        m_camera2D.position = {o.x - 1.0f, o.y};
    }
    static math::vec2 from{}, to{};
    if (frame == 20) {
        before = m_commands.undoCount();
        from = screen({o.x, o.y + 1.0f}); // the top point
        to = screen({o.x + 0.5f, o.y + 2.0f});
    }
    if (frame >= 21 && frame <= 40) {
        const float t = std::clamp((static_cast<float>(frame) - 24.0f) / 12.0f, 0.0f, 1.0f);
        io.AddMousePosEvent(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t);
        if (frame == 23) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == 39) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    if (frame == 45) log::info("shadows: drag -> {}, {} step(s) \"{}\"", points(), m_commands.undoCount() - before, lastStep());
    if (frame >= 48 && frame <= 53) { // a double-click on the bottom edge's middle
        const math::vec2 at = screen({o.x, o.y - 1.0f});
        io.AddMousePosEvent(at.x, at.y);
        if (frame == 50 || frame == 52) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == 51 || frame == 53) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    if (frame == 58) log::info("shadows: double-click -> {} point(s), \"{}\"", caster() ? caster()->points.size() : 0, lastStep());
    if (frame == 60) deleteCommand(); // Edit > Delete (the Del key), as the menu runs it
    if (frame == 66)
        log::info("shadows: Delete -> {} point(s), object kept {}, \"{}\"", caster() ? caster()->points.size() : 0,
                  m_scene.exists(wall), lastStep());
    if (frame == 70) m_commands.undo();
    if (frame == 72) m_commands.undo();
    if (frame == 74) m_commands.undo();
    if (frame == 77) log::info("shadows: three undos -> {}", points());
    if (frame == 80) {
        m_commands.redo(); // the dragged triangle again, for the screenshot
        m_ctx.showShadowCasters = true;
        log::info("shadows: shadow rows {}", m_world.shadowMap2D.size() / render::kShadowDirections);
    }
    if (frame == 82) io.AddMousePosEvent(screen({o.x + 0.5f, o.y + 2.0f}).x, screen({o.x + 0.5f, o.y + 2.0f}).y);
}

// --debug-water (D-143; the Sandbox; --frames 100, with --screenshot to see it): a pond along the ground beside the
// player, as one undo step. The render world carries it, its band is cut short by Fade, the selection shows its
// gizmo, and undo and redo take it away and back.
void EditorApp::debugWater(u64 frame) {
    static scene::EntityId pond = scene::kNoEntity;
    static usize before = 0;
    const auto findPond = [this] { // by name: undo and redo bring it back under a new id
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Pond") return e;
        return scene::kNoEntity;
    };
    const auto lastStep = [this] { return m_commands.undoCount() ? m_commands.undoName(m_commands.undoCount() - 1) : ""; };
    if (frame == 10) {
        math::vec3 at{};
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") at = m_scene.transform(e).position;
        before = m_commands.undoCount();
        m_commands.beginStep("Add Pond");
        pond = m_commands.create(EditorCommands::Create::Empty, scene::kNoEntity, math::vec3{at.x + 1.0f, at.y - 2.0f, 0.0f});
        m_commands.rename(pond, "Pond");
        scene::Water2D water;
        water.size = {9.0f, 3.0f}; // the waterline is the ground's top, half a unit under the player's middle
        water.tint = {0.45f, 0.7f, 1.0f, 1.0f};
        water.strength = 0.75f;
        water.fade = 0.3f;
        water.order = 1000;
        m_scene.set(pond, water);
        m_commands.markEdit("Add Pond");
        m_commands.endStep();
        m_ctx.selectOnly(pond);
        m_camera2D.position = {at.x + 1.0f, at.y - 0.5f};
    }
    if (frame == 30) {
        const auto& w = m_world.water2D;
        log::info("water: {} step(s) \"{}\", {} surface(s), band {:.2f}, waterline {:.2f}", m_commands.undoCount() - before,
                  lastStep(), w.size(), w.empty() ? 0.0f : w[0].band, w.empty() ? 0.0f : w[0].rect.w);
    }
    if (frame == 40) m_commands.undo();
    if (frame == 43) log::info("water: undo -> pond {}, {} surface(s)", findPond() != scene::kNoEntity, m_world.water2D.size());
    if (frame == 46) m_commands.redo();
    if (frame == 50) {
        pond = findPond();
        m_ctx.selectOnly(pond);
        log::info("water: redo -> pond {}, {} surface(s)", pond != scene::kNoEntity, m_world.water2D.size());
    }
}

} // namespace ayana::editor
