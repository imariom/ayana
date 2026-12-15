#pragma once

// What the editor does with an agent's tool calls (M3-B0, D-164, D-165), without any UI: who may call (the allow
// prompt's state), the read tools, and the Proposals waiting for Accept or Reject. The editor draws the prompt and
// the cards from this state and calls answer() / accept() / reject(); the tests call them directly.
//
// Everything runs on the thread that calls McpServer::poll() (the editor's main thread).

#include "Mcp.h"
#include "Proposal.h"

#include <ayana/core/Types.h>

#include <deque>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor::assist {

// Per project and per machine, in <project>/Library/ai.ayana (D-167): whether agents may connect, and the agents the
// user allowed. Library is the editor's per-machine folder, so one person's consent isn't committed for a team.
struct AgentSettings {
    bool enabled = false;             // off by default (D-164)
    std::vector<std::string> allowed; // client keys (AgentHost::clientKey)
    // Assist may send this project's data to this provider ("openai", "anthropic"; "" = to none). Kept as the
    // provider it was given for, so changing the provider asks again (D-198).
    std::string assistConsent;
    bool assistMaySend(std::string_view provider) const { return !provider.empty() && assistConsent == provider; }
};
AgentSettings loadAgentSettings(const std::filesystem::path& file); // defaults if missing
bool saveAgentSettings(const std::filesystem::path& file, const AgentSettings& settings);

// A Proposal waiting for the user.
struct PendingProposal {
    u64 id = 0;
    McpClient client;
    Proposal proposal;
    std::vector<std::string> summary; // describe(): one line per operation, as the card shows them
    std::function<void(ToolResult)> reply;
};

class AgentHost final : public McpHost {
public:
    // The editor's side. `check` returns "" when the Proposal applies cleanly to the current scene (assist::check
    // on a copy); `describe` gives the card's lines.
    struct Env {
        std::function<ToolContext()> context;
        std::function<std::string(const Proposal&)> check;
        std::function<std::vector<std::string>(const Proposal&)> describe;
        // Carries out a Run tool (play, stop, playtest, screenshot) with checked arguments; answers once, now or later.
        // Null: run tools aren't available (the tests).
        std::function<void(const Tool&, const Json&, std::function<void(ToolResult)>)> run;
    };
    explicit AgentHost(Env env) : m_env(std::move(env)) {}
    ~AgentHost() override;

    void callTool(const Tool& tool, const Json& arguments, const McpClient& client,
                  std::function<void(ToolResult)> reply) override;

    // Consent. A client is known by its name ("claude-code"), or what it shows when it has none; the spec says not
    // to trust it for security, and it isn't: the token is the lock, this is the user's say over who works here.
    static std::string clientKey(const McpClient& client);
    void setAllowed(std::vector<std::string> keys) { m_allowed = std::move(keys); }
    const std::vector<std::string>& allowed() const { return m_allowed; }
    // The first client waiting for an answer (the prompt shows it), or nullptr.
    const McpClient* asking() const { return m_asking.empty() ? nullptr : &m_asking.front().client; }
    // The user's answer for the client asking. Allow runs the calls that waited (and adds the key to allowed(),
    // which the caller saves); Deny refuses them and every call from that client until the project is closed.
    void answer(bool allow);

    // Proposals, oldest first.
    const std::deque<PendingProposal>& proposals() const { return m_proposals; }
    // Accept: `apply` makes the change (one undo step) and returns what happened; the agent gets the result.
    bool accept(u64 id, const std::function<ApplyResult(const PendingProposal&)>& apply);
    bool reject(u64 id);

    // Answers everything still waiting (the project closed, or agents were turned off).
    void cancelAll(const std::string& why);

private:
    struct Call {
        const Tool* tool = nullptr;
        Json arguments;
        std::function<void(ToolResult)> reply;
    };
    struct Asking {
        McpClient client;
        std::vector<Call> calls;
    };
    void run(const Tool& tool, const Json& arguments, const McpClient& client, std::function<void(ToolResult)> reply);
    bool isAllowed(const std::string& key) const;

    Env m_env;
    std::vector<std::string> m_allowed;
    std::vector<std::string> m_denied; // this session
    std::deque<Asking> m_asking;
    std::deque<PendingProposal> m_proposals;
    u64 m_nextProposal = 1;
};

} // namespace ayana::editor::assist
