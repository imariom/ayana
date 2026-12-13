#pragma once

#include "../app/AssistMock.h"
#include "Panel.h"

#include <ayana/core/Types.h>

#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor {

// Assist, as a mock (D-091): a chat with scripted answers and proposal cards, to settle how it should look and
// feel. It talks to no service and has no way to change the project: it never touches the scene, the assets or
// the command stack. The working Assist is M3-B.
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

    std::vector<Message> m_messages;
    std::string m_pending; // the prompt being "thought about"
    float m_thinking = 0.0f;
    char m_input[512] = {};
    bool m_scrollToEnd = false;
    bool m_reduceMotion = false;
};

} // namespace ayana::editor
