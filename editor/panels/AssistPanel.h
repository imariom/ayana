#pragma once

#include "Panel.h"

#include <ayana/core/Types.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor {

namespace assist {
class AssistSession;
}

// Ayana Assist (M3-B1, D-195): a conversation with an AI provider. The panel draws the session's entries (your
// requests, the replies as they stream, a muted line per tool it used, Proposal cards) and sends what you type. It
// changes nothing itself: Accept goes through the session, which applies the Proposal as one undo step.
//
// Cards from outside AI agents (Ayana MCP, M3-B0, D-165) are drawn above the conversation: the editor hands the
// waiting Proposals over every frame, and Accept / Reject call back into the editor.
class AssistPanel final : public Panel {
public:
    AssistPanel();
    SizeLimits sizeLimits() const override { return {{260.0f, 220.0f}, {FLT_MAX, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;
    std::vector<HeaderAction> headerActions() const override;
    void onHeaderAction(EditorContext& ctx, int index) override;

    // Every frame, from the editor: the conversation (null: no project open), and whether Accept can apply now
    // (not during Play).
    void setSession(assist::AssistSession* session, bool canApply) {
        m_session = session;
        m_canApply = canApply;
    }
    // Why there's no session although a project is open (a key or consent missing), with a button that fixes it.
    void setBlocked(std::string message, std::string button, std::function<void()> fix) {
        m_blocked = std::move(message);
        m_blockedButton = std::move(button);
        m_blockedFix = std::move(fix);
    }
    // What the composer and the buttons do (also used by --debug-assist).
    bool submit(std::string_view prompt);
    void clear();

    // Agents' Proposals (D-165).
    struct AgentCard {
        u64 id = 0;
        std::string agent; // "Claude Code"
        std::string title;
        std::vector<std::string> lines; // one per change
    };
    // Every frame, from the editor: the cards waiting.
    void setAgentCards(std::vector<AgentCard> waiting);
    // The agents connected now ("" = none): the panel's first line names them.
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
    struct AgentDecided {
        AgentCard card;
        std::string outcome;
        bool ok = false;
    };
    // A Proposal card; true when one of its buttons was pressed (`accept` says which).
    struct CardView {
        std::string caption; // "Proposal · Assist"
        std::string title;
        const std::vector<std::string>* lines = nullptr;
        bool waiting = true;
        std::string outcome; // shown when it isn't waiting
        bool ok = false;
    };
    bool drawCard(const char* id, const CardView& card, bool& accept);

    void drawFirstLine(EditorContext& ctx);
    void drawConversation(float height);
    void drawEmpty();
    void drawEntries();
    void drawComposer();
    float composerHeight(float width) const; // as much as what's typed needs

    assist::AssistSession* m_session = nullptr;
    std::string m_blocked, m_blockedButton;
    std::function<void()> m_blockedFix;
    bool m_canApply = true;
    std::vector<AgentCard> m_agentWaiting;
    std::vector<AgentDecided> m_agentDecided; // oldest first
    std::string m_agentsLine;

    // A button pressed this frame, acted on after drawing (the decision changes the lists drawn).
    enum class Pressed { None, Agent, Assist };
    Pressed m_pressed = Pressed::None;
    u64 m_pressedId = 0;
    bool m_pressedAccept = false;

    char m_input[4096] = {};
    bool m_focusInput = false;
    bool m_scrollToEnd = false;
    int m_atEnd = 0; // frames that it has been there
    usize m_seenEntries = 0;
    usize m_seenText = 0;
    bool m_reduceMotion = false;
};

} // namespace ayana::editor
