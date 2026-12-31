// The external IDE: Run > Attach Debugger (M3 step 15, D-064) and Assets > Open C# Project (M3 step 16).
//
// Ayana doesn't ship a debugger: the user's IDE attaches to the editor process (C# game code runs in the
// editor's hosted .NET runtime, C++ modules are loaded into it). This writes the attach configurations to the
// project's .vscode/launch.json with this process's id, copies the id to the clipboard and opens the project in
// the script editor from Preferences > External Tools. With Run > Wait for Debugger on, Play holds OnStart
// until the debugger is attached.

#include "ParticlePresets.h"
#include "EditorApp.h"
#include "../panels/CodePanel.h"

#include <ayana/core/Files.h>
#include "UiKinds.h"
#include "Widgets.h"

#include <imgui_internal.h>

#include <ayana/core/Paths.h>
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
    dotnet::writeGameProject(m_project->root, dotnet::managedFolder());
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
        check(m_ctx.playing && m_ctx.waitingForDebugger && instances() == 0,
              std::format("debugger: Play with Wait for Debugger holds the scripts (playing {}, waiting {}, {} running)",
                          m_ctx.playing, m_ctx.waitingForDebugger, instances()));
    } else if (frame == 20) {
        check(m_ctx.waitingForDebugger && instances() == 0,
              std::format("debugger: still held 15 frames later ({} running)", instances()));
        attachDebugger();
        std::ifstream in(m_project->root / ".vscode" / "launch.json");
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        check(text.find(std::format("\"processId\": {}", currentProcessId())) != std::string::npos &&
                  text.find("\"coreclr\"") != std::string::npos,
              "debugger: Attach Debugger writes .vscode/launch.json for this process (coreclr)");
    } else if (frame == 22) {
        // Assets > Open C# Project, with a harmless "editor" so the run doesn't open an IDE. Windows has no `true`:
        // `start` would show a "Windows cannot find 'true'" box and wait for it; attrib only prints the attributes.
        const fs::path csproj = m_project->root / "Library" / "Game" / "Game.csproj";
        std::error_code ec;
        fs::remove(csproj, ec);
#if defined(_WIN32)
        m_prefs.scriptEditor = "attrib {file}";
#else
        m_prefs.scriptEditor = "true {file}";
#endif
        openCSharpProject();
        check(fs::exists(csproj, ec) && fs::exists(m_project->root / (m_project->root.filename().string() + ".sln"), ec),
              "debugger: Open C# Project writes Game.csproj and the solution");
        const std::string manifest = projectManifestJson();
        check(fs::exists(m_project->root / "Library" / "ayana-manifest.json", ec) &&
                  manifest.find("\"class\": \"Spinner\"") != std::string::npos &&
                  manifest.find("\"functions\"") != std::string::npos,
              "debugger: the project manifest is on disk with the project's Spinner and the engine's functions");
    } else if (frame == 25) {
        m_ctx.waitForDebugger = false; // what an attaching debugger does for the wait
    } else if (frame == 30) {
        check(!m_ctx.waitingForDebugger && instances() == 1,
              std::format("debugger: once a debugger attaches, the scripts start ({} running)", instances()));
        stop();
        endCheck();
    }
}

} // namespace ayana::editor

#include "../panels/FileSystemPanel.h"

#include "TabLayout.h"

#include "../panels/AssistPanel.h"
#include "assist/MockProvider.h"

namespace ayana::editor {

// --debug-assist (M3-B1's "done when"; --frames 400, with --screenshot to see the panel): with the mock provider,
// "Create a cube called Crate at (2, 0, 0)" reads the scene and shows a card; Accept applies it as one undo step
// named "Assist: Create Crate"; the model hears it; one undo takes it back. Then a second request is rejected and
// changes nothing, and Stop ends a third. Each wait gives up after 600 frames.
void EditorApp::debugAssist(u64 frame) {
    static usize entities = 0, steps = 0;
    static int stage = 0;
    static u64 at = 0;
    if (stage < 0) return;
    const auto fail = [&](const std::string& what) {
        check(false, "assist: " + what);
        endCheck();
        stage = -1;
    };
    const auto crate = [this] {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Crate") return e;
        return scene::kNoEntity;
    };
    const auto lastText = [this](assist::Entry::Kind kind) {
        const auto& entries = m_assist->entries();
        for (auto it = entries.rbegin(); it != entries.rend(); ++it)
            if (it->kind == kind) return it->text;
        return std::string();
    };
    if (frame == 10) {
        if (!m_assist) return fail("no session (is a project open?)");
        entities = m_scene.size();
        steps = m_commands.undoCount();
        showPanel("Assist");
    }
    if (frame == 20) {
        check(m_assistPanel->submit(assist::kMockExamplePrompts[0]), "assist: the Crate request is sent");
        stage = 1;
        at = frame;
    }
    if (stage == 0 || frame < 20) return;
    if (frame > at + 600) return fail(std::format("stage {} waited 600 frames", stage));
    switch (stage) {
    case 1: // the card
        if (!m_assist->waitingForCards()) return;
        check(m_assist->cards().size() == 1 && m_assist->cards().front().proposal.title == "Create Crate",
              "assist: the request shows a card \"Create Crate\"");
        check(std::ranges::any_of(m_assist->entries(),
                                  [](const assist::Entry& e) { return e.kind == assist::Entry::Kind::ToolLine && e.text == "Scene hierarchy"; }),
              "assist: it read the scene first (a tool line)");
        check(m_scene.size() == entities && m_commands.undoCount() == steps, "assist: nothing changed before Accept");
        stage = 2;
        at = frame;
        return;
    case 2: // Accept (after a few frames, for --screenshot)
        if (frame < at + 30) return;
        check(m_assist->accept(m_assist->cards().front().id), "assist: Accept");
        check(crate() != scene::kNoEntity && m_scene.transform(crate()).position.x == 2.0f, "assist: Crate is at (2, 0, 0)");
        check(m_commands.undoCount() == steps + 1 && m_commands.undoName(m_commands.undoCount() - 1) == "Assist: Create Crate",
              std::format("assist: one undo step, \"Assist: Create Crate\" ({} steps, \"{}\")", m_commands.undoCount() - steps,
                          m_commands.undoCount() > 0 ? m_commands.undoName(m_commands.undoCount() - 1) : ""));
        stage = 3;
        at = frame;
        return;
    case 3: // the model hears it, then one undo
        if (m_assist->busy()) return;
        check(lastText(assist::Entry::Kind::Reply).find("Edit > Undo") != std::string::npos,
              "assist: the answer says it was applied");
        m_commands.undo();
        check(crate() == scene::kNoEntity && m_scene.size() == entities && m_commands.undoCount() == steps,
              "assist: one undo takes it back");
        check(m_assistPanel->submit(assist::kMockExamplePrompts[0]), "assist: a second request");
        stage = 4;
        at = frame;
        return;
    case 4: // Reject
        if (!m_assist->waitingForCards()) return;
        m_assist->reject(m_assist->cards().front().id);
        stage = 5;
        at = frame;
        return;
    case 5:
        if (m_assist->busy()) return;
        check(crate() == scene::kNoEntity && m_commands.undoCount() == steps, "assist: Reject changes nothing");
        check(lastText(assist::Entry::Kind::Reply).find("left the scene as it was") != std::string::npos,
              "assist: the answer says nothing changed");
        m_assistPanel->submit(assist::kMockExamplePrompts[2]);
        m_assist->stop(); // before the reply streams in
        check(!m_assist->busy() && lastText(assist::Entry::Kind::Notice) == "Stopped.", "assist: Stop ends a request");
        endCheck();
        stage = -1;
        return;
    default: return;
    }
}

} // namespace ayana::editor

namespace ayana::editor {

// --debug-recovery <stage> (D-093; on a project copy; tests/editor/test_recovery.py runs the stages):
//   crash-edit   an unsaved object, kept by the timer, then the process dies
//   crash-play   an unsaved object, kept as Play starts, then the process dies mid-game
//   crash-code, restore-code   the same with a script in the Code panel, written while the game plays (D-418)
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
    // The same for code: in a clean scene, written while the game plays.
    if (stage.ends_with("-code")) {
        const std::filesystem::path script = m_project->root / "Assets/Scripts/coin.lua";
        const auto saved = [&] { return readTextFile(script).value_or(std::string()).starts_with("-- kept"); };
        const auto shown = [&] { return m_codePanel->buffer() && m_codePanel->buffer()->dirty() && m_codePanel->buffer()->file().starts_with("-- kept"); };
        if (stage == "crash-code") {
            if (frame == 10) play();
            if (frame == 14) m_codePanel->restore(script, "-- kept\n" + readTextFile(script).value_or(std::string()));
            if (frame == 16) updateRecovery(Recovery::kIntervalSeconds + 1.0f);
            if (frame == 20) {
                log::info("recovery: code kept {}, playing {}, in the file {}; now the process dies", m_recovery.hasCopy(), m_ctx.playing, saved());
                std::fflush(nullptr);
#if defined(_MSC_VER)
                _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
                std::abort();
            }
            return;
        }
        if (frame == 12) {
            const usize found = m_foundCopies.size();
            const bool ok = restoreRecovery();
            log::info("recovery: found {}, code restored {}, in the file {}, scene dirty {}", found, ok && shown(), saved(), m_commands.dirty());
        }
        if (frame == 22) m_codePanel->saveAll(m_ctx);
        if (frame == 28) log::info("recovery: code after Save: in the file {}, copy {}", saved(), m_recovery.hasCopy());
        return;
    }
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
    // Both objects' script lists after a step, and the step's name in the history.
    const auto report = [&](const char* what, std::string_view scripts, std::string_view step) {
        const std::string p = list(find("Player")), c = list(find("Coin (1)"));
        const std::string last = m_commands.undoCount() > undoStart ? m_commands.undoName(m_commands.undoCount() - 1) : "-";
        check(p == scripts && c == scripts && last == step,
              std::format("script-cards: {} -> [{}] on both, step '{}' (Player [{}], Coin (1) [{}], '{}')", what, scripts,
                          step, p, c, last));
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
    // A click from `frame == start`: aim as soon as the target is on screen (a menu can take a frame or two more to open
    // on a loaded machine), wait a frame, press, release. Up to 8 frames late, so it ends before the next step.
    static u64 aimedAt = 0;
    const auto click = [&](u64 start, const auto& where, const char* what) {
        if (frame >= start && frame <= start + 8 && aimedAt < start) {
            if (const std::optional<ImVec2> p = where()) {
                target = p;
                aimedAt = frame;
            } else if (frame == start + 8) {
                aim(std::nullopt, what);
            }
        }
        if (aimedAt < start) return;
        if (frame == aimedAt || frame == aimedAt + 1) move();
        if (frame == aimedAt + 2) press(true);
        if (frame == aimedAt + 4) press(false);
    };

    ui::collectDebugRects(&rects);
    // The cards are at the bottom of the Inspector.
    if (frame > 8 && frame < 30)
        for (ImGuiWindow* w : GImGui->Windows)
            if (std::strstr(w->Name, "###Inspector") && w->ScrollMax.y > 0.0f) ImGui::SetScrollY(w, w->ScrollMax.y);

    if (frame == 8) {
        player = find("Player");
        coin = find("Coin (1)");
        check(player != scene::kNoEntity && coin != scene::kNoEntity, "script-cards: the Sandbox has a Player and Coin (1)");
        if (player == scene::kNoEntity || coin == scene::kNoEntity) {
            endCheck();
            return;
        }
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
        report("start", "player hud coin", "-");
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
    if (frame == 56) report("dragging the third card to the top", "coin player hud", "Move Script coin.lua");
    // The first card's menu: Move Down.
    click(60, [&] { return more(0); }, "first card's menu button");
    click(74, [&] { return at("menu.Move Down"); }, "Move Down");
    if (frame == 90) report("Move Down on the first card", "player coin hud", "Move Script coin.lua");
    // The second card's checkbox.
    click(94, [&] { return checkbox(1); }, "second card's checkbox");
    if (frame == 110) report("the second card's checkbox", "player coin(off) hud", "Disable Script coin.lua");
    // The third card's menu: Remove Script; then undo.
    click(114, [&] { return more(2); }, "third card's menu button");
    click(128, [&] { return at("menu.Remove Script"); }, "Remove Script");
    if (frame == 144) report("Remove Script on the third card", "player coin(off)", "Remove Script hud.lua");
    if (frame == 148) m_commands.undo();
    if (frame == 156) {
        report("one undo", "player coin(off) hud", "Disable Script coin.lua");
        m_ctx.setSelection({find("Coin (1)"), find("Player")}, find("Player"));
    }
    // Add Component, "goal" typed, goal.lua. The button moves as the Inspector scrolls: go there first.
    if (frame > 158 && frame < 176)
        for (ImGuiWindow* w : GImGui->Windows)
            if (std::strstr(w->Name, "###Inspector") && w->ScrollMax.y > 0.0f) ImGui::SetScrollY(w, w->ScrollMax.y);
    click(178, [&] { return at("add"); }, "Add Component");
    if (frame == 194) io.AddInputCharactersUTF8("goal"); // the search field has the keyboard
    click(210, [&] { return at("add.Scripts/goal.lua"); }, "goal.lua");
    if (frame == 228) report("Add Component > goal.lua", "player coin(off) hud goal", "Add Script goal.lua");
    // A component's header checkbox is a step of its own too: switch the Player's first component off and undo.
    const auto sprite = [&] {
        const scene::SpriteRenderer* s = m_scene.get<scene::SpriteRenderer>(find("Player"));
        return s && s->enabled;
    };
    if (frame > 232 && frame < 250)
        for (ImGuiWindow* w : GImGui->Windows)
            if (std::strstr(w->Name, "###Inspector")) ImGui::SetScrollY(w, 0.0f);
    click(254, [&] { return at("header.check", 0); }, "the Sprite Renderer's checkbox"); // Transform has none
    if (frame == 270)
        check(!sprite() && m_commands.undoName(m_commands.undoCount() - 1) == "Edit 2 objects",
              "script-cards: a component's checkbox switches it off on both, one step ('" +
                  m_commands.undoName(m_commands.undoCount() - 1) + "')");
    if (frame == 272) m_commands.undo();
    if (frame == 280) check(sprite(), "script-cards: undo switches it back on");
    if (frame == 281) endCheck();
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
        m_fontPicker.systemFolders = {resourceRoot(AYANA_SOURCE_DIR) / "editor" / "assets" / "fonts"};
        text = m_scene.guid(m_commands.create(EditorCommands::Create::UiText));
        openPicker();
    }
    if (frame == 14) {
        check(m_fontPicker.familyCount() == 1,
              std::format("fonts: the Project tab lists the project's one font family ({})", m_fontPicker.familyCount()));
        m_fontPicker.tab = FontPicker::kSystem;
    }
    static u64 scanned = 0;
    if (frame > 14 && !scanned && m_fontPicker.systemScanned()) {
        scanned = frame;
        check(m_fontPicker.familyCount() >= 2 && m_fontPicker.select("JetBrains Mono", "Regular"),
              std::format("fonts: the System tab lists the installed families, JetBrains Mono among them ({})",
                          m_fontPicker.familyCount()));
        const std::string unconfirmed = m_fontPicker.commit(m_ctx);
        check(unconfirmed.find("right to include") != std::string::npos && !fs::exists(copied),
              "fonts: a system font needs the licence confirmation first ('" + unconfirmed + "')");
        m_fontPicker.confirmed = true;
        const std::string error = m_fontPicker.commit(m_ctx);
        check(error.empty() && fs::exists(copied) && font() == "Fonts/JetBrainsMono-Regular.ttf" && !m_fontPicker.isOpen(),
              std::format("fonts: confirmed, it is copied into Assets/Fonts and set on the text ('{}', '{}')", error, font()));
    }
    if (scanned && frame == scanned + 6) {
        m_commands.undo();
        check(m_commands.redoName(0) == "Add Font JetBrains Mono" && !fs::exists(copied) && font().empty(),
              std::format("fonts: undo '{}' removes the copy and the text's font ('{}')", m_commands.redoName(0), font()));
        // Left open on the System tab for the screenshot.
        openPicker();
        m_fontPicker.tab = FontPicker::kSystem;
    }
    if (scanned && frame == scanned + 8) m_fontPicker.select("Space Grotesk");
    if (scanned && frame == scanned + 9) endCheck();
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
    const auto is = [this](float x, float y, float w, float h) {
        const scene::UiRect* r = m_scene.get<scene::UiRect>(panel);
        return r && r->position.x == x && r->position.y == y && r->size.x == w && r->size.y == h;
    };
    const auto lastStep = [this] { return m_commands.undoCount() ? m_commands.undoName(m_commands.undoCount() - 1) : ""; };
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
        check(panel != scene::kNoEntity, "ui-designer: the scene has the UI overlay's 'Panel'");
        if (panel == scene::kNoEntity) {
            endCheck();
            return;
        }
        m_ctx.selectOnly(panel);
        m_focusPanels = {"UiDesigner"};
        m_focusFrames = 2;
    }
    if (panel == scene::kNoEntity) return;
    if (frame == 20) {
        check(is(40, 40, 620, 220), "ui-designer: the Panel starts at (40, 40), 620 x 220 (" + rect() + ")");
        const scene::UiRect& r = *m_scene.get<scene::UiRect>(panel);
        // In the band along its top, a quarter across: the Title text covers the middle (a click picks the
        // topmost element), and the corners and edge midpoints are resize handles.
        from = at({r.rect.x + r.rect.z * 0.25f, r.rect.y + 12.0f});
        to = at({r.rect.x + r.rect.z * 0.25f + 103.0f, r.rect.y + 12.0f + 58.0f});
    }
    drag(22, from, to);
    if (frame == 42) {
        check(is(144, 96, 620, 220) && lastStep() == "Move UI Element",
              "ui-designer: dragging it by (103, 58) moves it, snapped to 8, as one step (" + rect() + ", '" + lastStep() +
                  "')");
        const scene::UiRect& r = *m_scene.get<scene::UiRect>(panel);
        from = at({r.rect.x + r.rect.z, r.rect.y + r.rect.w});
        to = at({r.rect.x + r.rect.z + 50.0f, r.rect.y + r.rect.w + 30.0f});
    }
    drag(44, from, to);
    if (frame == 64)
        check(is(144, 96, 672, 248) && lastStep() == "Resize UI Element",
              "ui-designer: dragging its corner resizes it, the other corner staying (" + rect() + ", '" + lastStep() + "')");
    if (frame == 66) m_commands.undo();
    if (frame == 68) m_commands.undo();
    if (frame == 72) check(is(40, 40, 620, 220), "ui-designer: two undos put it back (" + rect() + ")");
    if (frame == 74) io.AddMousePosEvent(at({1200, 900}).x, at({1200, 900}).y); // over the canvas, off the panel
    if (frame == 80) io.AddKeyEvent(ImGuiKey_RightArrow, true);
    if (frame == 81) io.AddKeyEvent(ImGuiKey_RightArrow, false);
    if (frame == 86)
        check(is(41, 40, 620, 220) && m_ctx.selected == panel,
              "ui-designer: the right arrow nudges the selection one unit (" + rect() + ")");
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
            const char* names[] = {"Toggle", "Slider", "Progress Bar"};
            check(m_scene.name(e) == names[i], "ui-designer: Create makes a " + std::string(names[i]));
        }
        // A scroll view, scrolled partway: its items are clipped at its edges (D-110).
        const scene::EntityId sv = m_commands.create(C::UiScrollView, canvas);
        if (scene::UiRect* r = m_scene.get<scene::UiRect>(sv)) r->position = {560.0f, -60.0f};
        if (scene::UiScrollView* v = m_scene.get<scene::UiScrollView>(sv)) v->scroll.y = 100.0f;
        check(m_scene.name(sv) == "Scroll View", "ui-designer: Create makes a Scroll View");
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
            check(m_scene.name(field) == (i == 0 ? "Text Input" : "Text Input (1)"),
                  "ui-designer: Create makes a text input ('" + m_scene.name(field) + "')");
        }
    }
    if (frame == 100)
        for (const scene::EntityId e : m_scene.all())
            if (const scene::UiScrollView* v = m_scene.get<scene::UiScrollView>(e))
                check(v->maxScroll.y > 0.0f, std::format("ui-designer: '{}' has more content than room: it scrolls ({:.0f})",
                                                          m_scene.name(e), v->maxScroll.y));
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
        check(m_scene.name(m_ctx.selected) == "Button" && r.x + r.z * 0.5f == 960.0f && r.y + r.w * 0.5f == 160.0f,
              std::format("ui-designer: an element dropped at a point is centred there ('{}' at ({:.0f}, {:.0f}))",
                          m_scene.name(m_ctx.selected), r.x + r.z * 0.5f, r.y + r.w * 0.5f));
    }
    if (frame == 106) m_uiDesigner->setPreview(m_ctx, true);
    const auto click = [&](u64 start, scene::EntityId e) {
        if (e == scene::kNoEntity) return;
        if (frame == start) io.AddMousePosEvent(centre(e).x, centre(e).y);
        if (frame == start + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == start + 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    click(110, play);
    if (frame == 118)
        check(m_uiDesigner->previewMessage().find("On Click calls Play Button.count") != std::string::npos,
              "ui-designer: in Preview, clicking a button says what its On Click calls ('" + m_uiDesigner->previewMessage() +
                  "')");
    click(120, toggle);
    if (frame == 128 && toggle != scene::kNoEntity)
        check(!m_scene.get<scene::UiToggle>(toggle)->isOn &&
                  m_uiDesigner->previewMessage().find("On Value Changed") != std::string::npos,
              "ui-designer: in Preview, clicking the toggle switches it off ('" + m_uiDesigner->previewMessage() + "')");
    if (frame == 130) m_uiDesigner->setPreview(m_ctx, false);
    if (frame == 132 && toggle != scene::kNoEntity)
        check(m_scene.get<scene::UiToggle>(toggle)->isOn && lastStep() == "Create Button",
              "ui-designer: leaving Preview puts the toggle back, with no undo step of its own ('" + lastStep() + "')");
    // D-342: the align buttons, + Element, and the wheel.
    static std::vector<ui::DebugRect> rects;
    static ImVec2 mark;
    static float wide = 0.0f;
    const auto press = [&](u64 start, std::string_view name) {
        if (frame == start) {
            const auto r = std::ranges::find(rects, name, &ui::DebugRect::name);
            check(r != rects.end(), std::format("ui-designer: '{}' is on screen", name));
            if (r != rects.end()) io.AddMousePosEvent((r->min.x + r->max.x) * 0.5f, (r->min.y + r->max.y) * 0.5f);
        }
        if (frame == start + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (frame == start + 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    if (frame == 134) m_ctx.selectOnly(panel);
    press(138, "ui-designer.align.Center");
    if (frame == 146) {
        const math::vec4 r = m_scene.get<scene::UiRect>(panel)->rect;
        check(r.x + r.z * 0.5f == 960.0f && r.y == 40.0f && lastStep() == "Align UI Element",
              std::format("ui-designer: Align Center puts it in its parent's middle ({:.0f}, '{}')", r.x + r.z * 0.5f, lastStep()));
    }
    press(148, "ui-designer.add");
    press(158, "ui-designer.kind.Text");
    if (frame == 168)
        check(m_ctx.selected != panel && m_scene.parent(m_ctx.selected) == panel && m_scene.has<scene::UiText>(m_ctx.selected),
              "ui-designer: + Element adds one inside the selected ('" + lastStep() + "')");
    if (frame == 170) {
        mark = at({600, 700});
        wide = at({700, 700}).x - mark.x;
        io.AddMousePosEvent(mark.x, mark.y);
    }
    if (frame == 172) io.AddMouseWheelEvent(0.0f, 3.0f);
    if (frame == 178) {
        const ImVec2 now = at({600, 700});
        check(at({700, 700}).x - now.x > wide * 1.3f && std::abs(now.x - mark.x) < 2.0f && std::abs(now.y - mark.y) < 2.0f,
              "ui-designer: the wheel zooms where the mouse is");
    }
    // D-440: turned by hand from just outside a corner, then made larger at a corner while the opposite one stays where it's seen.
    static math::vec2 held{};
    const auto corner = [&](float x, float y) {
        const scene::UiRect& r = *m_scene.get<scene::UiRect>(panel);
        const math::vec4 s = r.screenRect;
        return scene::UiTurn{r.turned}.shown({s.x + s.z * x, s.y + s.w * y});
    };
    const auto seen = [&](math::vec2 pixel) { return at(pixel / m_scene.get<scene::UiCanvas>(scene::canvasOf(m_scene, panel))->scale); };
    if (frame == 180) io.AddMouseWheelEvent(0.0f, -3.0f);
    if (frame == 184) m_ctx.selectOnly(panel);
    if (frame == 188) {
        const math::vec2 around = m_scene.get<scene::UiRect>(panel)->pivot;
        const ImVec2 pivot = seen(corner(around.x, around.y)), c = seen(corner(1.0f, 1.0f));
        from = {c.x + 12.0f, c.y + 12.0f};
        const ImVec2 v{from.x - pivot.x, from.y - pivot.y};
        const float cs = std::cos(0.34906585f), sn = std::sin(0.34906585f); // 20 degrees, counter-clockwise
        to = {pivot.x + v.x * cs + v.y * sn, pivot.y - v.x * sn + v.y * cs};
    }
    drag(190, from, to);
    if (frame == 210) {
        const float turned = m_scene.get<scene::UiRect>(panel)->rotation;
        check(std::abs(turned - 20.0f) <= 1.0f && lastStep() == "Turn UI Element", std::format("ui-designer: dragging outside a corner turns it ({:.0f} degrees, '{}')", turned, lastStep()));
        held = corner(1.0f, 1.0f);
        from = seen(corner(0.0f, 0.0f));
        to = {from.x - 24.0f, from.y - 8.0f};
    }
    drag(212, from, to);
    if (frame == 234) {
        const math::vec2 now = corner(1.0f, 1.0f);
        check(std::abs(now.x - held.x) < 1.0f && std::abs(now.y - held.y) < 1.0f && lastStep() == "Resize UI Element" && m_scene.get<scene::UiRect>(panel)->size.x > 620.0f,
              std::format("ui-designer: a turned one grows at the corner that's dragged, and the opposite one stays ({:.1f}, {:.1f} to {:.1f}, {:.1f})", held.x, held.y, now.x, now.y));
        m_commands.undo();
    }
    if (frame == 236) m_commands.undo();
    if (frame == 240) {
        check(m_scene.get<scene::UiRect>(panel)->rotation == 0.0f, "ui-designer: undone, it's level again");
        ui::collectDebugRects(nullptr);
        endCheck();
        return;
    }
    rects.clear();
    if (frame >= 134) ui::collectDebugRects(&rects);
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
        if (frame == 10) toggleLocked(m_ctx, named("Hud Panel"));
        if (frame == 12) {
            m_ctx.selectOnly(named("Resume"));
            m_focusPanels = {"UiDesigner"};
            m_focusFrames = 2;
        }
        if (frame == 30) {
            const scene::EntityId menu = named("Pause Menu"), resume = named("Resume"), hud = named("Hud Panel");
            log::info("ui-inspector: Pause Menu active in the game: {}, shown in the designer: {}; Resume shown: {}",
                      m_scene.info(menu).active, uiShownInDesigner(m_scene, menu), uiShownInDesigner(m_scene, resume));
            log::info("ui-inspector: Hud Panel locked: {}, its first child locked: {}", lockedSelf(m_scene, hud),
                      !m_scene.children(hud).empty() && isLocked(m_scene, m_scene.children(hud).front()));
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
        check(play != scene::kNoEntity && coins != scene::kNoEntity, "ui-inspector: the scene has 'Play Button' and 'Coins'");
        if (play == scene::kNoEntity || coins == scene::kNoEntity) {
            endCheck();
            return;
        }
        m_ctx.selectOnly(play);
        m_focusPanels = {"UiDesigner"};
        m_focusFrames = 2;
    }
    if (play == scene::kNoEntity) return;
    // The placement on the 1920 x 1080 canvas (x, y, width, height), which the anchors mustn't change unless asked.
    const auto placed = [this](float x, float y, float w, float h) {
        const scene::UiRect* r = m_scene.get<scene::UiRect>(play);
        return r && r->rect.x == x && r->rect.y == y && r->rect.z == w && r->rect.w == h;
    };
    const auto anchored = [this](float x0, float y0, float x1, float y1, float px, float py) {
        const scene::UiRect* r = m_scene.get<scene::UiRect>(play);
        return r && r->anchorMin.x == x0 && r->anchorMin.y == y0 && r->anchorMax.x == x1 && r->anchorMax.y == y1 &&
               r->pivot.x == px && r->pivot.y == py;
    };
    if (frame == 20)
        check(anchored(1, 0, 1, 0, 1, 0) && placed(1600, 140, 280, 72),
              "ui-inspector: the Play Button starts anchored top right (" + rect() + ")");
    if (frame == 22) inspector::applyAnchorPreset(m_ctx, preset("Bottom Left"), {play}, false, false);
    if (frame == 24)
        check(anchored(0, 1, 0, 1, 1, 0) && placed(1600, 140, 280, 72),
              "ui-inspector: the Bottom Left preset moves the anchors, not the button (" + rect() + ")");
    if (frame == 26) inspector::applyAnchorPreset(m_ctx, preset("Bottom Left"), {play}, true, true);
    if (frame == 28)
        check(anchored(0, 1, 0, 1, 0, 1) && placed(0, 1008, 280, 72),
              "ui-inspector: with Alt and Shift it moves the button and its pivot there too (" + rect() + ")");
    if (frame == 30) inspector::applyAnchorPreset(m_ctx, preset("Stretch Top"), {play}, true, false);
    if (frame == 32)
        check(anchored(0, 0, 1, 0, 0, 1) && placed(0, 0, 1920, 72),
              "ui-inspector: Stretch Top with Alt fills the width (" + rect() + ")");
    if (frame == 34) {
        m_commands.undo();
        m_commands.undo();
        m_commands.undo();
    }
    if (frame == 36) {
        check(anchored(1, 0, 1, 0, 1, 0) && placed(1600, 140, 280, 72),
              "ui-inspector: three undos give it back (" + rect() + ")");
        if (m_options.debugUiInspector == "anchors") endCheck(); // the rest of "anchors" opens the popover for a picture
    }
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


