#pragma once

#include "../app/AssistMock.h"
#include "Panel.h"

#include <ayana/core/Types.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor {

// Assist, as a mock (D-091): a chat with scripted answers and proposal cards, to settle how it should look and
// feel. It talks to no service and has no way to change the project: it never touches the scene, the assets or
// the command stack. The working Assist is M3-B.
//
// Real cards come from outside AI agents (Ayana MCP, M3-B0, D-165): the editor hands the waiting Proposals over every
// frame, and Accept / Reject call back into the editor, which applies them as one undo step. They're drawn above the
// scripted conversation.
class AssistPanel final : public Panel {
public:
    AssistPanel();
    SizeLimits sizeLimits() const override { return {{260.0f, 220.0f}, {FLT_MAX, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    void onHeaderAction(EditorContext& ctx, int index) override;

    // What the composer and the cards do (also used by --debug-assist).
    void submit(std::string_view prompt);
    void decide(usize message, bool accept);
    void clear();
    bool thinking() const { return m_thinking > 0.0f; }
    usize messageCount() const { return m_messages.size(); }
    bool hasProposal(usize message) const { return message < m_messages.size() && m_messages[message].reply.proposal; }

    // Agents' Proposals (D-165).
    struct AgentCard {
        u64 id = 0;
        std::string agent; // "Claude Code"
        std::string title;
        std::vector<std::string> lines; // one per change
    };
    // Every frame, from the editor: the cards waiting, and whether Accept can apply now (not during Play).
    void setAgentCards(std::vector<AgentCard> waiting, bool canApply);
    // The agents connected now ("" = none): the panel's first line names them instead of the preview badge.
    void setAgentsLine(std::string line) { m_agentsLine = std::move(line); }
    // Accept or Reject was pressed (after the panel is drawn, never in the middle of it).
    std::function<void(u64 id, bool accept)> onAgentDecision;
    // What happened, shown in place of the buttons from then on.
    void agentDecided(u64 id, std::string outcome, bool ok);
    usize agentCardCount() const { return m_agentWaiting.size(); }
    u64 agentCardId(usize i) const { return i < m_agentWaiting.size() ? m_agentWaiting[i].id : 0; }
    // What the card's buttons do (also used by --debug-mcp).
    void decideAgent(u64 id, bool accept) {
        if (onAgentDecision) onAgentDecision(id, accept);
    }

private:
    enum class Decision { Pending, Accepted, Rejected };
    struct Message {
        bool fromUser = false;
        std::string prompt;  // the user's words
        assist::mock::Reply reply; // Assist's
        Decision decision = Decision::Pending;
    };

    void drawConversation(float height);
    void drawProposal(usize message);
    void drawComposer();
    struct AgentDecided {
        AgentCard card;
        std::string outcome;
        bool ok = false;
    };
    void drawAgentCard(const AgentCard& card, const AgentDecided* decided);

    std::vector<AgentCard> m_agentWaiting;
    std::vector<AgentDecided> m_agentDecided; // oldest first
    bool m_agentCanApply = true;
    std::string m_agentsLine;
    u64 m_agentPressed = 0; // a button pressed this frame
    bool m_agentPressedAccept = false;

    std::vector<Message> m_messages;
    std::string m_pending; // the prompt being "thought about"
    float m_thinking = 0.0f;
    char m_input[512] = {};
    bool m_scrollToEnd = false;
    bool m_reduceMotion = false;
};

} // namespace ayana::editor
