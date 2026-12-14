#pragma once

// The Model Context Protocol side of Ayana MCP (M3-B0, D-164): JSON-RPC messages in, replies out, for one
// connection. Transport-free, so tests drive it with strings.
//
// Two protocol generations:
//  * 2026-07-28, stateless: no handshake; each request names its version (and client) in `_meta`, `server/discover`
//    describes the server, every result says `resultType`.
//  * 2025-11-25 back to 2025-03-26: an `initialize` handshake fixes the version for the connection; what most
//    agents released before 2026-07-28 speak.
// Only tools are offered (no resources, prompts, sampling or roots).

#include "Tools.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor::assist {

inline constexpr const char* kMcpLatest = "2026-07-28";
// The `initialize` generation, newest first.
inline const std::vector<std::string>& mcpHandshakeVersions() {
    static const std::vector<std::string> v = {"2025-11-25", "2025-06-18", "2025-03-26"};
    return v;
}

// Who is calling, as the client says (for display and logs only; never trusted for decisions, per the spec).
struct McpClient {
    std::string name;    // "claude-code"
    std::string title;   // "Claude Code" (optional)
    std::string version;
    // The name shown on cards and in undo steps.
    std::string display() const { return !title.empty() ? title : !name.empty() ? name : "AI agent"; }
};

// What the editor provides: runs a tool and answers exactly once, now or later (a Proposal waits for the user).
class McpHost {
public:
    virtual ~McpHost() = default;
    virtual void callTool(const Tool& tool, const Json& arguments, const McpClient& client,
                          std::function<void(ToolResult)> reply) = 0;
};

using McpSend = std::function<void(const Json& message)>;

class McpSession {
public:
    McpSession(McpHost& host, std::string serverVersion) : m_host(host), m_serverVersion(std::move(serverVersion)) {}

    // Handles one message (one line of newline-delimited JSON). Replies go through `send`, which tool calls may keep
    // and call later: it must stay safe to call after the connection closed.
    void handle(std::string_view line, const McpSend& send);

    const McpClient& client() const { return m_client; }
    // The version in use: the handshake's, or the last stateless request's ("" before either).
    const std::string& version() const { return m_version; }
    bool handshake() const { return m_handshake; }

private:
    void request(const Json& id, const std::string& method, const Json& params, const McpSend& send);
    Json decorate(Json result, bool cacheable) const;

    McpHost& m_host;
    std::string m_serverVersion;
    McpClient m_client;
    std::string m_version;
    bool m_handshake = false;
};

// MCP's text for the model: what Ayana is and how to use the tools well.
const char* mcpInstructions();

} // namespace ayana::editor::assist
