// Ayana Assist in the editor (M3-B1, D-195): one conversation per open project. The session runs B0's tools against
// the open scene and turns Proposals into cards; Accept applies one through EditorCommands as one undo step named
// "Assist: <title>". The provider is the mock for now (no network, nothing sent); OpenAI and Anthropic come with
// consent and keys (steps 5 to 7).

#include "AssistApply.h"
#include "EditorApp.h"

#include "../panels/AssistPanel.h"
#include "assist/MockProvider.h"

namespace ayana::editor {

void EditorApp::startAssist() {
    if (!m_project) return;
    m_assist = std::make_unique<assist::AssistSession>(
        assist::AssistSession::Env{
            [this] { return toolContext(); },
            [this](const assist::Proposal& p) { return assist::check(p, m_scene, &m_prefabs); },
            [this](const assist::Proposal& p) { return assist::describe(p, m_scene); },
            [this](const assist::Proposal& p) {
                if (m_ctx.playing) return assist::ApplyResult{"The game is running: changes wait until Stop.", {}};
                return applyProposal(m_ctx, m_commands, p, "Assist: " + (p.title.empty() ? std::string("Change") : p.title));
            },
            // Play, stop, playtest and screenshot act at once, as for agents (D-168, D-199).
            [this](const assist::Tool& tool, const assist::Json& args, std::function<void(assist::ToolResult)> reply) {
                runAgentTool(tool, args, std::move(reply));
            },
        },
        std::make_unique<assist::MockProvider>(3)); // a few words a frame, so replies stream in
}

void EditorApp::updateAssist() {
    if (m_assist) m_assist->update();
    if (m_assistPanel) m_assistPanel->setSession(m_assist.get(), !m_ctx.playing);
}

} // namespace ayana::editor
