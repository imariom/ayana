// Ayana MCP in the editor (M3-B0, D-164, D-167): outside AI agents (Claude Code, Codex, ...) connect through
// `ayana-mcp` when Project Settings > AI allows it. This file starts and stops the server with the project, polls it
// every frame, and draws the allow prompt, the connected banner and the settings section.

#include "EditorApp.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include <ayana/core/Log.h>

#include <format>

namespace ayana::editor {

namespace fs = std::filesystem;

fs::path EditorApp::agentSettingsFile() const { return m_project ? m_project->root / "Library" / "ai.ayana" : fs::path{}; }

void EditorApp::startAgents() {
    if (!m_project) return;
    m_agentSettings = assist::loadAgentSettings(agentSettingsFile());
    if (!m_agentSettings.enabled || m_mcp) return;
    m_agentHost = std::make_unique<assist::AgentHost>(assist::AgentHost::Env{
        [this] {
            assist::ToolContext t;
            t.scene = &m_scene;
            t.scenePath = sceneAssetPath();
            t.sceneDirty = m_commands.dirty();
            t.project = m_project ? &*m_project : nullptr;
            t.assets = m_assets.isOpen() ? &m_assets : nullptr;
            t.selection = m_ctx.selectedEntities();
            if (m_project) t.manifest = m_project->root / "Library" / "ayana-manifest.json";
            return t;
        },
        [this](const assist::Proposal& p) { return assist::check(p, m_scene, &m_prefabs); },
        [this](const assist::Proposal& p) { return assist::describe(p, m_scene); },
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
    if (!m_mcp) return;
    m_mcp->poll();
    // Allow answers that added a client are kept for the next session.
    if (m_agentHost->allowed() != m_agentSettings.allowed) {
        m_agentSettings.allowed = m_agentHost->allowed();
        assist::saveAgentSettings(agentSettingsFile(), m_agentSettings);
    }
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
    std::vector<assist::McpServer::ConnectionInfo> list = m_mcp->connections();
    std::erase_if(list, [this](const assist::McpServer::ConnectionInfo& i) {
        // Only agents the user allowed count as working here.
        return std::ranges::find(m_agentHost->allowed(), assist::AgentHost::clientKey(i.client)) ==
               m_agentHost->allowed().end();
    });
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
}

} // namespace ayana::editor
