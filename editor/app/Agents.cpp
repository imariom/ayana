// Ayana MCP in the editor (M3-B0, D-164, D-167): outside AI agents (Claude Code, Codex, ...) connect through
// `ayana-mcp` when Project Settings > AI allows it. This file starts and stops the server with the project, polls it
// every frame, and draws the allow prompt, the connected banner and the settings section.

#include "AssistApply.h"
#include "EditorApp.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include <ayana/core/Log.h>
#include <ayana/core/Paths.h>
#include <ayana/scripting/NativeModule.h>

#include "../panels/AssistPanel.h"
#include "assist/Socket.h"

#include <chrono>
#include <format>
#include <fstream>
#include <iterator>

namespace ayana::editor {

namespace fs = std::filesystem;
using assist::Json;

fs::path EditorApp::agentSettingsFile() const { return m_project ? m_project->root / "Library" / "ai.ayana" : fs::path{}; }

// The connections from agents the user allowed: the ones that count as working here.
std::vector<assist::McpServer::ConnectionInfo> EditorApp::connectedAgents() const {
    if (!m_mcp) return {};
    std::vector<assist::McpServer::ConnectionInfo> list = m_mcp->connections();
    std::erase_if(list, [this](const assist::McpServer::ConnectionInfo& i) {
        return std::ranges::find(m_agentHost->allowed(), assist::AgentHost::clientKey(i.client)) ==
               m_agentHost->allowed().end();
    });
    return list;
}

assist::ToolContext EditorApp::toolContext() {
    assist::ToolContext t;
    t.scene = &m_scene;
    t.scenePath = sceneAssetPath();
    t.sceneDirty = m_commands.dirty();
    t.project = m_project ? &*m_project : nullptr;
    t.assets = m_assets.isOpen() ? &m_assets : nullptr;
    t.selection = m_ctx.selectedEntities();
    if (m_project) t.manifest = m_project->root / "Library" / "ayana-manifest.json";
    t.playing = m_ctx.playing;
    t.nodes = &flowCatalog();
    if (m_hasReloadStatus) {
        const ScriptReloadEvent& r = m_reloadStatus;
        Json j = {{"language", r.language},
                  {"state", r.state == ScriptReloadEvent::State::Compiling  ? "compiling"
                            : r.state == ScriptReloadEvent::State::Reloaded ? "reloaded"
                                                                            : "failed"},
                  {"files", r.files},
                  {"milliseconds", r.milliseconds},
                  {"objects", r.instances},
                  {"secondsAgo", static_cast<int>(ImGui::GetTime() - m_reloadStatusTime)}};
        Json errors = Json::array();
        for (const Diagnostic& d : r.diagnostics)
            errors.push_back({{"file", d.file}, {"line", d.line}, {"column", d.column}, {"code", d.code}, {"message", d.message}});
        if (!errors.empty()) j["errors"] = std::move(errors);
        t.hotReload = std::move(j);
    }
    return t;
}

void EditorApp::startAgents() {
    if (!m_project) return;
    m_agentSettings = assist::loadAgentSettings(agentSettingsFile());
    if (!m_agentSettings.enabled || m_mcp) return;
    m_agentHost = std::make_unique<assist::AgentHost>(assist::AgentHost::Env{
        [this] { return toolContext(); },
        [this](const assist::Proposal& p) { return assist::check(p, m_scene, &m_prefabs, m_ctx.scriptTexts.read, [this](const std::string& f, const std::string& t) { return lookAtGraph(f, t); }); },
        [this](const assist::Proposal& p) { return assist::describe(p, m_scene, [this](const std::string& f, const std::string& t) { return lookAtGraph(f, t); }); },
        [this](const assist::Tool& tool, const Json& args, std::function<void(assist::ToolResult)> reply) {
            runAgentTool(tool, args, std::move(reply));
        },
    });
    m_agentHost->setAllowed(m_agentSettings.allowed);
    m_mcp = std::make_unique<assist::McpServer>(*m_agentHost, versionString());
    std::string error;
    if (!m_mcp->start(m_project->root / "Library" / "mcp.json", error)) {
        log::error("Ayana MCP couldn't start: {}", error);
        m_mcp.reset();
        m_agentHost.reset();
    }
}

void EditorApp::stopAgents(const std::string& why) {
    if (m_agentHost) m_agentHost->cancelAll(why); // replies go out before the connections close
    for (AgentShot& s : m_agentShots) s.reply({{}, why + "."});
    m_agentShots.clear();
    for (AgentPlaytest& p : m_agentPlaytests) p.reply({{}, why + "; the playtest's report was dropped."});
    m_agentPlaytests.clear(); // waits for running players (at most their --max-seconds)
    if (m_mcp) m_mcp->poll();
    m_mcp.reset(); // stops: closes connections, removes mcp.json
    m_agentHost.reset();
}

void EditorApp::setAgentsEnabled(bool on) {
    if (!m_project) return;
    m_agentSettings.enabled = on;
    if (!assist::saveAgentSettings(agentSettingsFile(), m_agentSettings))
        log::error("Couldn't write {}", agentSettingsFile().string());
    if (on) startAgents();
    else stopAgents("AI agents were turned off for this project");
}

void EditorApp::updateAgents() {
    if (m_assistPanel && !m_assistPanel->onAgentDecision)
        m_assistPanel->onAgentDecision = [this](u64 id, bool accept) { decideAgentProposal(id, accept); };
    pollAgentRuns(); // Assist's run tools too
    if (!m_mcp) {
        if (m_assistPanel && m_assistPanel->agentCardCount() > 0) m_assistPanel->setAgentCards({});
        if (m_assistPanel) m_assistPanel->setAgentsLine({});
        return;
    }
    m_mcp->poll();
    // The cards waiting (D-165). A new one brings Assist forward.
    if (m_assistPanel) {
        std::vector<AssistPanel::AgentCard> cards;
        for (const assist::PendingProposal& p : m_agentHost->proposals())
            cards.push_back({p.id, p.client.display(), p.proposal.title, p.summary});
        if (!cards.empty() && cards.back().id > m_lastAgentCard) {
            m_lastAgentCard = cards.back().id;
            showPanel("Assist");
        }
        m_assistPanel->setAgentCards(std::move(cards));
        std::string line;
        for (const assist::McpServer::ConnectionInfo& i : connectedAgents())
            line += (line.empty() ? "" : ", ") + i.client.display();
        m_assistPanel->setAgentsLine(line.empty() ? line : "Connected: " + line);
    }
    // Allow answers that added a client are kept for the next session.
    if (m_agentHost->allowed() != m_agentSettings.allowed) {
        m_agentSettings.allowed = m_agentHost->allowed();
        assist::saveAgentSettings(agentSettingsFile(), m_agentSettings);
    }
}

// Accept applies the Proposal through EditorCommands as one undo step named after the agent ("Claude Code: Add a
// crate"); Reject changes nothing. Either way the agent gets the answer.
void EditorApp::decideAgentProposal(u64 id, bool accept) {
    if (!m_agentHost || !m_assistPanel) return;
    if (!accept) {
        if (m_agentHost->reject(id)) m_assistPanel->agentDecided(id, "Rejected. Nothing changed.", false);
        return;
    }
    if (m_ctx.playing) return; // cards wait until Stop
    std::string step;
    const bool ok = m_agentHost->accept(id, [&](const assist::PendingProposal& p) {
        const std::string what = !p.proposal.title.empty() ? p.proposal.title
                                 : !p.summary.empty()      ? p.summary.front()
                                                           : std::string("Change");
        step = p.client.display() + ": " + what;
        return applyProposal(m_ctx, m_commands, p.proposal, step);
    });
    m_assistPanel->agentDecided(id,
                                ok ? std::format("Accepted. Applied as one undo step, \"{}\".", step)
                                   : std::string("It couldn't be applied, so nothing changed. The Console says why."),
                                ok);
}

// "Claude Code wants to work in this project": once per client name, remembered on Allow (D-164).
void EditorApp::drawAgentPrompt() {
    if (!m_agentHost || m_showHub) return;
    const assist::McpClient* asking = m_agentHost->asking();
    constexpr const char* kTitle = "Allow AI Agent";
    if (!asking) return;
    if (!ImGui::IsPopupOpen(kTitle)) ImGui::OpenPopup(kTitle);
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 14.0f});
    ImGui::SetNextWindowSize({460.0f, 0.0f});
    if (ui::beginDialog(kTitle, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings, false)) {
        const std::string who = asking->display();
        ui::text(std::format("{} wants to work in this project", who), fonts().semibold, m.fontUi + 1.5f,
                 c.textPrimary.u32());
        ImGui::Dummy({0, 4.0f});
        ImGui::PushStyleColor(ImGuiCol_Text, c.textSecondary.u32());
        ImGui::TextWrapped("%s", std::format("It will read the scene, assets and script API, and send what it reads to the "
                                             "AI model it uses. Every change it suggests shows as a card you Accept or "
                                             "Reject.")
                                     .c_str());
        ImGui::PopStyleColor();
        if (!asking->version.empty()) ImGui::TextColored(c.textMuted.vec4(), "%s %s", asking->name.c_str(), asking->version.c_str());
        ImGui::Dummy({0, 8.0f});
        if (ui::secondaryButton("##agentDeny", nullptr, "Deny", {90.0f, m.inputHeight}) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            m_agentHost->answer(false);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ui::primaryButton("##agentAllow", nullptr, "Allow", {90.0f, m.inputHeight})) {
            m_agentHost->answer(true);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

// While an agent is connected: a strip under the top bar with who, and Disconnect (D-164). Neutral surfaces with
// Assist's brand sparkle; the play banner takes the place while playing.
void EditorApp::drawAgentBanner() {
    if (!m_mcp || m_ctx.playing || m_showHub) return;
    const std::vector<assist::McpServer::ConnectionInfo> list = connectedAgents();
    if (list.empty()) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float h = m.fieldHeight + 4.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.bgWindow.u32());
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollWithMouse |
                                        ImGuiWindowFlags_NoNavFocus;
    const bool open = ImGui::BeginViewportSideBar("##AgentBanner", vp, ImGuiDir_Up, h + 6.0f, kFlags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (open) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 o = ImGui::GetWindowPos();
        const ImVec2 p0{o.x + m.windowPadding, o.y + 3.0f};
        const ImVec2 p1{o.x + vp->Size.x - m.windowPadding, o.y + 3.0f + h};
        dl->AddRectFilled(p0, p1, c.bgRaised.u32(), m.radiusButton);
        dl->AddRect(p0, p1, c.borderControl.u32(), m.radiusButton);
        const float cy = (p0.y + p1.y) * 0.5f;
        ui::drawIcon(dl, icons::kSparkles, {p0.x + 10.0f + m.iconSize * 0.5f, cy}, m.iconSize, c.brand.u32());
        std::string who = list.front().client.display();
        if (list.size() > 1) who += std::format(" and {} more", list.size() - 1);
        const std::string msg = std::format("{} {} connected. Its changes wait for you as cards in Assist.", who,
                                            list.size() > 1 ? "are" : "is");
        const float fs = m.fontUi + 0.5f;
        const ImVec2 ms = ui::textSize(fonts().regular, fs, msg);
        ui::drawText(dl, fonts().regular, fs, {p0.x + 18.0f + m.iconSize, IM_ROUND(cy - ms.y * 0.5f)},
                     c.textPrimary.u32(), msg);
        const char* label = "Disconnect";
        const ImVec2 ls = ui::textSize(fonts().semibold, fs, label);
        ImGui::SetCursorScreenPos({p1.x - ls.x - 16.0f, IM_ROUND(cy - ls.y * 0.5f)});
        if (ImGui::InvisibleButton("##agentDisconnect", ls))
            for (const assist::McpServer::ConnectionInfo& i : list) m_mcp->disconnect(i.id);
        const bool hovered = ImGui::IsItemHovered();
        ui::drawText(dl, fonts().semibold, fs, ImGui::GetItemRectMin(),
                     (hovered ? c.textPrimary : c.textSecondary).u32(), label);
        if (hovered) ImGui::SetTooltip("Closes the connection. The agent can connect again while AI is on.");
    }
    ImGui::End();
}

// Project Settings > AI (D-164, D-167).
void EditorApp::drawAgentSettings() {
    const ThemeColors& c = colors();
    bool on = m_agentSettings.enabled;
    if (ui::checkbox("##agentsOn", on)) setAgentsEnabled(on);
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(c.textPrimary.vec4(), "Let AI agents work in this project (Ayana MCP)");
    ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.u32());
    ImGui::TextWrapped("Agents such as Claude Code or Codex connect through ayana-mcp. They read the project and send "
                       "what they read to the AI model they use; their changes are cards you accept. This setting is "
                       "kept on this computer only.");
    ImGui::PopStyleColor();
    if (m_mcp) {
        const usize n = m_mcp->connections().size();
        ImGui::TextColored(c.statusOk.vec4(), "%s", std::format("Listening on 127.0.0.1:{}  ·  {} connected", m_mcp->port(), n).c_str());
    }
    if (!m_agentSettings.allowed.empty()) {
        ImGui::Dummy({0.0f, 2.0f});
        ImGui::TextColored(c.textSecondary.vec4(), "Allowed agents");
        std::string forget;
        for (const std::string& key : m_agentSettings.allowed) {
            ImGui::TextColored(c.textPrimary.vec4(), "%s", key.c_str());
            ImGui::SameLine(0.0f, 10.0f);
            if (ui::linkButton(std::format("##forget{}", key).c_str(), "Forget")) forget = key;
        }
        if (!forget.empty()) {
            std::erase(m_agentSettings.allowed, forget);
            if (m_agentHost) m_agentHost->setAllowed(m_agentSettings.allowed);
            assist::saveAgentSettings(agentSettingsFile(), m_agentSettings);
            log::info("Ayana MCP: {} will be asked again", forget);
        }
    }
    drawAssistConsent();
}

// --- Run tools (step 7, D-168): play, stop, screenshot, playtest -----------------------------------------------------

namespace {

std::string readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// ayana-player, next to the editor.
fs::path playerExecutable() {
    const fs::path& dir = executableDir(); // not SDL_GetBasePath(): that's Contents/Resources in Ayana.app
#if defined(_WIN32)
    return dir / "ayana-player.exe";
#else
    return dir / "ayana-player";
#endif
}

} // namespace

void EditorApp::runAgentTool(const assist::Tool& tool, const Json& args, std::function<void(assist::ToolResult)> reply) {
    if (!m_project) return reply({{}, "No project is open."});
    if (tool.name == "play") {
        if (!m_ctx.playing) play();
        return reply({{{"playing", m_ctx.playing},
                       {"message", "Playing. Use get_console for the game's output and screenshot to see it; stop ends Play."}},
                      {}});
    }
    if (tool.name == "stop") {
        const bool was = m_ctx.playing;
        if (was) stop();
        return reply({{{"playing", m_ctx.playing}, {"message", was ? "Stopped." : "It wasn't playing."}}, {}});
    }
    if (tool.name == "screenshot") {
        static int n = 0;
        const fs::path dir = m_project->root / "Library" / "Screenshots";
        std::error_code ec;
        fs::create_directories(dir, ec);
        const fs::path file = dir / std::format("agent-{}.png", ++n);
        fs::remove(file, ec);
        m_agentShots.push_back({file, std::move(reply), m_timer.frameIndex(), false});
        return;
    }
    if (tool.name == "playtest") {
        std::string error;
        std::vector<std::string> options = assist::playtestArguments(args, error);
        if (!error.empty()) return reply({{}, error});
        const fs::path player = playerExecutable();
        std::error_code ec;
        if (!fs::exists(player, ec)) return reply({{}, "ayana-player wasn't found next to the editor (" + player.string() + ")."});
        if (!args.contains("scene")) {
            const std::string scene = !sceneAssetPath().empty() ? sceneAssetPath() : m_project->startScene;
            if (scene.empty()) return reply({{}, "The open scene was never saved and the project has no start scene: save it first."});
            options.insert(options.end(), {"--scene", scene});
        }
        static int n = 0;
        const fs::path dir = m_project->root / "Library" / "Playtests";
        fs::create_directories(dir, ec);
        const fs::path report = dir / std::format("agent-{}.json", ++n);
        fs::remove(report, ec);
        // Every string was checked by playtestArguments (plain inside double quotes), and the paths are the project's.
        std::string command = "\"" + player.string() + "\" --headless --project \"" + m_project->root.string() +
                              "\" --report-file \"" + report.string() + "\"";
        for (const std::string& o : options) command += " \"" + o + "\"";
        const bool unsaved = m_commands.dirty() && !args.contains("scene");
        log::info("Ayana MCP: playtest {}", command);
        AgentPlaytest p;
        p.report = report;
        p.reply = std::move(reply);
        p.unsaved = unsaved;
        p.run = std::async(std::launch::async, [command] {
            std::string output;
            const int code = scripting::runProcess(command, output);
            return std::pair{code, std::move(output)};
        });
        m_agentPlaytests.push_back(std::move(p));
        return;
    }
    reply({{}, "Unknown run tool " + tool.name});
}

// Answers screenshots once their file is written, and playtests once the player is done.
void EditorApp::pollAgentRuns() {
    for (auto it = m_agentShots.begin(); it != m_agentShots.end();) {
        std::error_code ec;
        if (!it->requested && m_shotNow.empty() && m_shotWrite.empty()) { // one picture at a time (checks use it too)
            m_shotNow = it->file.string();
            it->requested = true;
            it->frame = m_timer.frameIndex();
        }
        if (it->requested && m_shotNow.empty() && m_shotWrite.empty() && fs::exists(it->file, ec)) {
            std::string png = readFile(it->file);
            it->reply({{{"path", it->file.generic_string()}, {"bytes", png.size()}}, {}, std::move(png)});
            it = m_agentShots.erase(it);
        } else if (m_timer.frameIndex() > it->frame + 300) {
            it->reply({{}, "The screenshot wasn't written (is the window minimized?)."});
            it = m_agentShots.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = m_agentPlaytests.begin(); it != m_agentPlaytests.end();) {
        if (it->run.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            ++it;
            continue;
        }
        auto [code, output] = it->run.get();
        Json result = {{"exitCode", code}};
        const Json report = Json::parse(readFile(it->report), nullptr, false);
        if (!report.is_discarded()) result["report"] = report;
        // The log's last lines: what went wrong when there's no report, and the errors' text when there is.
        std::vector<std::string> lines;
        for (usize start = 0; start < output.size();) {
            const usize end = std::min(output.find('\n', start), output.size());
            if (end > start) lines.push_back(output.substr(start, end - start));
            start = end + 1;
        }
        if (lines.size() > 40) lines.erase(lines.begin(), lines.end() - 40);
        result["log"] = lines;
        if (it->unsaved) result["note"] = "The open scene has unsaved changes; the playtest used the saved file.";
        if (report.is_discarded()) it->reply({{}, "The playtest didn't produce a report (exit code " + std::to_string(code) + "):\n" + output.substr(output.size() > 4000 ? output.size() - 4000 : 0)});
        else it->reply({std::move(result), {}});
        log::info("Ayana MCP: playtest finished (exit code {})", code);
        it = m_agentPlaytests.erase(it);
    }
}

// --debug-mcp (on a project copy; with --screenshot, a card in Assist): AI turned on in Project Settings, an agent that
// connects over the real socket with the token, the allow prompt, a Proposal's card, Accept as one named undo step, the
// agent's answer, undo, a rejected card that changes nothing, and AI turned off again (mcp.json gone, the connection
// closed). The agent side is a plain socket here; tests/mcp drives the same through ayana-mcp.
void EditorApp::debugMcp(u64 frame) {
    static net::Socket client = net::kNoSocket;
    static std::string buffer;
    static std::vector<assist::Json> replies;
    static int stage = 0;
    static u64 at = 0;
    static usize steps = 0;
    const fs::path endpoint = m_project ? m_project->root / "Library" / "mcp.json" : fs::path{};
    const auto send = [](const assist::Json& m) { return net::sendAll(client, m.dump() + "\n"); };
    const auto pump = [] { // reads what the editor answered, without waiting
        char chunk[8192];
        while (client != net::kNoSocket && net::waitReadable(client, 0) == 1) {
            const long n = net::receive(client, chunk, sizeof(chunk));
            if (n <= 0) return false;
            buffer.append(chunk, static_cast<usize>(n));
        }
        for (usize nl; (nl = buffer.find('\n')) != std::string::npos; buffer.erase(0, nl + 1))
            replies.push_back(assist::Json::parse(buffer.substr(0, nl), nullptr, false));
        return true;
    };
    const auto reply = [](int id) -> const assist::Json* {
        for (const assist::Json& r : replies)
            if (r.is_object() && r.value("id", -1) == id) return &r;
        return nullptr;
    };
    const auto propose = [&](int id, const char* title, const char* name) {
        send({{"jsonrpc", "2.0"}, {"id", id}, {"method", "tools/call"},
              {"params", {{"name", "propose"},
                          {"arguments", {{"title", title},
                                         {"operations", {{{"op", "create"}, {"kind", "Cube"}, {"name", name},
                                                          {"position", {2, 0, 0}}}}}}}}}});
    };
    const auto named = [this](std::string_view name) {
        for (const scene::EntityId e : m_scene.roots())
            if (m_scene.name(e) == name) return true;
        return false;
    };
    const auto fail = [&](const std::string& what) {
        check(false, "mcp: " + what);
        if (client != net::kNoSocket) net::close(client);
        client = net::kNoSocket;
        stage = 99;
        endCheck();
    };
    const auto waited = [&](const char* what) {
        if (frame < at + 600) return false;
        fail(std::format("{} (nothing after 600 frames)", what));
        return true;
    };
    if (stage == 99) return;
    pump();

    if (frame == 10) {
        showPanel("Assist");
        check(!m_mcp && !fs::exists(endpoint), "mcp: off by default, no mcp.json");
        setAgentsEnabled(true);
        check(m_mcp && m_mcp->running() && fs::exists(endpoint), "mcp: Project Settings > AI starts the server and writes mcp.json");
        check(assist::loadAgentSettings(agentSettingsFile()).enabled, "mcp: the switch is saved in Library/ai.ayana");
        steps = m_commands.undoCount();
        std::ifstream in(endpoint);
        const assist::Json ep = assist::Json::parse(in, nullptr, false);
        client = ep.is_object() ? net::connectLocal(ep.value("port", 0)) : net::kNoSocket;
        if (client == net::kNoSocket) return fail("an agent can connect to 127.0.0.1 at mcp.json's port");
        net::sendAll(client, "AYANA-MCP " + ep.value("token", std::string()) + "\n");
        send({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"},
              {"params", {{"protocolVersion", "2025-11-25"}, {"capabilities", assist::Json::object()},
                          {"clientInfo", {{"name", "check-agent"}, {"title", "Check Agent"}, {"version", "1"}}}}}});
        send({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}});
        propose(2, "Add a crate", "Agent Crate");
        stage = 1;
        at = frame;
        return;
    }
    if (stage == 1) { // the allow prompt
        const assist::McpClient* asking = m_agentHost ? m_agentHost->asking() : nullptr;
        if (!asking) {
            waited("the first call from a new agent asks to be allowed");
            return;
        }
        check(asking->display() == "Check Agent", "mcp: the prompt names the agent (" + asking->display() + ")");
        check(m_assistPanel->agentCardCount() == 0, "mcp: nothing shows before the agent is allowed");
        m_agentHost->answer(true); // what Allow does
        stage = 2;
        at = frame;
        return;
    }
    if (stage == 2) { // the card
        if (m_assistPanel->agentCardCount() == 0) {
            waited("an allowed agent's Proposal shows as a card in Assist");
            return;
        }
        const std::vector<std::string> allowed = assist::loadAgentSettings(agentSettingsFile()).allowed;
        check(allowed == std::vector<std::string>{"check-agent"}, "mcp: Allow is remembered in Library/ai.ayana");
        check(!named("Agent Crate") && m_commands.undoCount() == steps, "mcp: the card changes nothing by itself");
        check(connectedAgents().size() == 1, "mcp: the banner and Assist show the connected agent");
        stage = 3;
        at = frame;
        return;
    }
    if (stage == 3 && frame == at + 30) { // time for a screenshot of the card; then Accept
        m_assistPanel->decideAgent(m_assistPanel->agentCardId(0), true);
        check(named("Agent Crate"), "mcp: Accept creates the object");
        check(m_commands.undoCount() == steps + 1 && m_commands.undoName(steps) == "Check Agent: Add a crate",
              std::format("mcp: as one undo step named after the agent ({} steps, '{}')", m_commands.undoCount() - steps,
                          m_commands.undoCount() > steps ? m_commands.undoName(m_commands.undoCount() - 1) : ""));
        stage = 4;
        at = frame;
        return;
    }
    if (stage == 4) {
        const assist::Json* r = reply(2);
        if (!r) {
            waited("the agent hears that its Proposal was accepted");
            return;
        }
        const assist::Json sc = (*r)["result"].value("structuredContent", assist::Json::object());
        check(sc.value("accepted", false) && sc["created"].is_object(), "mcp: the agent hears it was accepted: " + sc.dump());
        m_commands.undo();
        check(!named("Agent Crate") && m_commands.undoCount() == steps, "mcp: one undo removes it");
        propose(3, "Add another crate", "Second Crate");
        stage = 5;
        at = frame;
        return;
    }
    if (stage == 5) {
        if (m_assistPanel->agentCardCount() == 0) {
            waited("a second Proposal shows as a card");
            return;
        }
        m_assistPanel->decideAgent(m_assistPanel->agentCardId(0), false);
        check(!named("Second Crate") && m_commands.undoCount() == steps, "mcp: Reject changes nothing");
        stage = 6;
        at = frame;
        return;
    }
    if (stage == 6) {
        const assist::Json* r = reply(3);
        if (!r) {
            waited("the agent hears that its Proposal was rejected");
            return;
        }
        check(!(*r)["result"].value("structuredContent", assist::Json::object()).value("accepted", true),
              "mcp: the agent hears it was rejected");
        // The run tools (step 7): the console, a screenshot, Play / Stop, a headless playtest.
        const auto call = [&](int id, const char* name, const Json& arguments) {
            send({{"jsonrpc", "2.0"}, {"id", id}, {"method", "tools/call"}, {"params", {{"name", name}, {"arguments", arguments}}}});
        };
        log::info("mcp check: a line for get_console");
        call(10, "get_console", {{"query", "a line for get_console"}});
        call(11, "screenshot", Json::object());
        call(12, "play", Json::object());
        call(14, "playtest", {{"seconds", 1}, {"watch", {"=1 + 2"}}});
        call(15, "playtest", {{"watch", {"$(boom)"}}});
        stage = 10;
        at = frame;
        return;
    }
    if (stage == 10) {
        const auto content = [&](int id) { return reply(id) ? (*reply(id))["result"] : Json(); };
        if (!reply(10) || !reply(11) || !reply(12) || !reply(14) || !reply(15)) {
            if (reply(12) && m_ctx.playing && !reply(13)) { // Stop once Play has answered
                send({{"jsonrpc", "2.0"}, {"id", 13}, {"method", "tools/call"}, {"params", {{"name", "stop"}, {"arguments", Json::object()}}}});
                replies.push_back({{"id", 13}, {"sent", true}});
            }
            waited("the run tools answer (get_console, screenshot, play, playtest)");
            return;
        }
        const Json console = content(10).value("structuredContent", Json::object());
        check(console.contains("entries") && console["entries"].size() == 1, "mcp: get_console finds a logged line: " + console.dump().substr(0, 200));
        const Json shot = content(11);
        bool image = false;
        for (const Json& c : shot.value("content", Json::array()))
            image |= c.value("type", "") == "image" && c.value("mimeType", "") == "image/png" && c.value("data", "").size() > 1000;
        check(image, "mcp: screenshot returns a PNG image");
        check(content(12)["structuredContent"].value("playing", false), "mcp: play starts Play mode");
        const Json test = content(14);
        check(!test.value("isError", true) && test["structuredContent"]["report"].value("format", "") == "ayana-playtest",
              "mcp: playtest runs ayana-player headless and returns its report: " + test.dump().substr(0, 300));
        check(content(15).value("isError", false), "mcp: playtest refuses characters a shell would read");
        stage = 11;
        at = frame;
        return;
    }
    if (stage == 11) {
        if (m_ctx.playing) {
            waited("stop ends Play mode");
            return;
        }
        check(true, "mcp: stop ends Play mode");
        setAgentsEnabled(false);
        check(!m_mcp && !fs::exists(endpoint), "mcp: turning AI off stops the server and removes mcp.json");
        stage = 7;
        at = frame;
        return;
    }
    if (stage == 7) {
        if (pump()) {
            waited("the agent's connection closes when AI is turned off");
            return;
        }
        check(true, "mcp: the agent's connection is closed");
        net::close(client);
        client = net::kNoSocket;
        stage = 8;
        endCheck();
    }
}

} // namespace ayana::editor
