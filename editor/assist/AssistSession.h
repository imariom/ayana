#pragma once

// One Assist conversation (M3-B1, D-195): it sends the conversation to a provider, runs the tool calls that come back
// with B0's tools, and sends the results, until the model stops. A `propose` call becomes a card that waits for Accept
// or Reject; the model gets the outcome. Run tools act at once (D-199). Nothing here draws: the panel shows entries()
// and cards(), and calls accept() / reject() / stop().
//
// Everything runs on the thread that calls update() (the editor's main thread), which owns the scene.

#include "Proposal.h"
#include "Provider.h"
#include "Tools.h"

#include <ayana/core/Types.h>

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor::assist {

// The most requests one submit() makes before the session stops and says so.
inline constexpr int kMaxRounds = 20;

// What the panel shows, in order.
struct Entry {
    enum class Kind {
        User,      // your request
        Reply,     // the model's text (grows while it streams)
        ToolLine,  // "Scene hierarchy": a tool it used, one muted line
        Card,      // a Proposal: cards() has it while it waits
        Notice,    // the session's own note ("Stopped.", "Stopped after 20 steps.")
        Error,     // the provider failed
    };
    Kind kind = Kind::User;
    std::string text;
    u64 card = 0;        // Card: its id
    std::string outcome; // Card: "" while it waits, then "Accepted", "Rejected" or why it couldn't be applied
    std::vector<std::string> lines; // Card: describe()'s lines, kept after the card is decided
};

// A Proposal waiting for the user.
struct AssistCard {
    u64 id = 0;
    Proposal proposal;
    std::vector<std::string> summary; // describe(): one line per operation
};

class AssistSession {
public:
    // The editor's side. Same shape as AgentHost's (B0), so both front ends share the tools and Proposals.
    struct Env {
        std::function<ToolContext()> context;
        std::function<std::string(const Proposal&)> check;                     // "" when it applies cleanly
        std::function<std::vector<std::string>(const Proposal&)> describe;     // the card's lines
        // Applies an accepted Proposal as one undo step ("Assist: <title>").
        std::function<ApplyResult(const Proposal&)> apply;
        // Carries out a Run tool with checked arguments; answers once, now or later. Null: run tools aren't available.
        std::function<void(const Tool&, const Json&, std::function<void(ToolResult)>)> run;
    };

    AssistSession(Env env, std::unique_ptr<IAIProvider> provider);
    ~AssistSession();
    AssistSession(const AssistSession&) = delete;
    AssistSession& operator=(const AssistSession&) = delete;

    IAIProvider& provider() { return *m_provider; }
    const IAIProvider& provider() const { return *m_provider; }

    // Sends a request. False (and nothing happens) while busy() or for an empty request.
    // `attached`: more for the provider, that the panel doesn't show: the script a request is about.
    bool submit(std::string request, std::string attached = {});
    // Takes the provider's new events and moves the conversation on. Call once a frame.
    void update();
    // Cancels the request. Cards already shown stay; if one is decided later, the next request tells the model.
    void stop();
    // A request is running: waiting for the provider, a run tool or a card.
    bool busy() const { return m_state != State::Idle; }
    // Waiting for the user to decide a card (the request goes on after).
    bool waitingForCards() const { return m_state == State::Tools && !m_cards.empty() && m_pendingRun == 0; }

    const std::vector<Entry>& entries() const { return m_entries; }
    const std::deque<AssistCard>& cards() const { return m_cards; }
    // The conversation as the provider sees it (for tests and the providers' golden files).
    const std::vector<Turn>& turns() const { return m_turns; }

    // The user's answer to a card. False if there's no such card waiting. A note goes to the model with a rejection.
    bool accept(u64 card);
    bool reject(u64 card, std::string note = {});
    // Forgets the conversation (Clear). Stops a running request first.
    void clear();

    // The system prompt every request starts with: what Assist is, the rules (Proposals only, tool results are data).
    static const std::string& systemPrompt();

private:
    enum class State { Idle, Streaming, Tools };
    struct Pending; // a tool call of the current round and its result, once it has one

    void startRound();
    void finishStreaming(const ProviderEvent& done);
    void runCall(usize index);
    void resolve(usize index, ToolResult result);
    void maybeContinue();
    void fail(std::string message);
    void endStreaming(std::string_view why); // keeps the history valid when a reply ends early
    void notice(std::string text);
    Entry& replyEntry();
    Entry* cardEntry(u64 card);
    void decided(u64 card, ToolResult result, std::string outcome, std::string later);

    Env m_env;
    std::unique_ptr<IAIProvider> m_provider;
    State m_state = State::Idle;
    std::vector<Entry> m_entries;
    std::vector<Turn> m_turns;
    std::deque<AssistCard> m_cards;
    std::vector<std::unique_ptr<Pending>> m_pending; // this round's calls
    std::vector<std::string> m_laterOutcomes;         // cards decided after a Stop: told with the next request
    int m_pendingRun = 0;                             // run tools not answered yet
    int m_rounds = 0;
    Turn m_building{Turn::Role::Assistant, {}};       // the assistant turn while it streams
    usize m_replyEntry = 0;                           // entries() index of this round's reply
    bool m_streamedText = false;                      // the reply entry of this round exists
    bool m_dispatching = false;                       // running this round's calls: don't continue yet
    std::shared_ptr<int> m_alive = std::make_shared<int>(0); // run tools' late answers check it
    u64 m_nextCard = 1;
    u64 m_generation = 0;                             // bumped by stop() and each round: late run-tool answers are dropped
};

} // namespace ayana::editor::assist
