#pragma once

// AI providers for Ayana Assist (M3-B1, D-046, D-195). A provider sends one request (a system prompt, the conversation
// so far and the tools) and streams the reply back as events. It knows nothing about the editor: AssistSession runs
// the tools and Proposals, the panel draws the conversation.
//
// Providers: MockProvider (scripted, no network: tests, CI, the default), then OpenAI and Anthropic over HTTPS
// (steps 6 and 7). Editor-only (D-043).

#include "Tools.h"
#include "ValueJson.h"

#include <ayana/core/Types.h>

#include <string>
#include <vector>

namespace ayana::editor::assist {

// One block of a turn. A user turn holds Text; an assistant turn Text and ToolCalls; a tool-results turn ToolResults,
// one for each call of the assistant turn before it, in the same order.
struct Block {
    enum class Kind { Text, ToolCall, ToolResult };
    Kind kind = Kind::Text;
    std::string text;     // Text; ToolResult: the result as text (JSON, or the error message)
    std::string callId;   // ToolCall, ToolResult: the provider's id for the call
    std::string tool;     // ToolCall: the tool's name
    Json input;           // ToolCall: its arguments
    bool isError = false; // ToolResult
    std::string imagePng; // ToolResult: a picture (screenshot), PNG bytes

    static Block textBlock(std::string s) { return {Kind::Text, std::move(s), {}, {}, {}, false, {}}; }
};

struct Turn {
    enum class Role { User, Assistant, ToolResults };
    Role role = Role::User;
    std::vector<Block> blocks;
    // Assistant: the provider's own record of this reply (OpenAI's output items, with their encrypted reasoning),
    // sent back as it came when the same provider continues the conversation. Null for other providers.
    Json raw;
    std::string rawFrom; // the provider's name(), for raw
};

struct ProviderRequest {
    std::string system;
    std::vector<Turn> turns;
    std::vector<const Tool*> tools; // in tools()' fixed order
};

// What a provider streams back. A request ends with exactly one Done or Error.
struct ProviderEvent {
    enum class Kind { Text, ToolCall, Done, Error };
    enum class Stop { EndTurn, ToolUse, MaxTokens, Refusal };
    Kind kind = Kind::Text;
    std::string text; // Text: the next piece of the reply; Error: what went wrong, for the user
    Block call;       // ToolCall: a whole call (Kind::ToolCall), its input parsed
    Stop stop = Stop::EndTurn;
    Json raw;         // Done: the provider's own record of the reply (Turn::raw), if it keeps one
};

class IAIProvider {
public:
    virtual ~IAIProvider() = default;
    // "OpenAI", "Anthropic", "Mock": who the panel says it talks to.
    virtual std::string name() const = 0;
    // The model's display name ("Claude Opus 5.5"); "" for the mock.
    virtual std::string model() const = 0;
    // True when requests leave the machine, so the project's consent is needed (D-198).
    virtual bool sendsProjectData() const = 0;

    // Starts a request. One at a time: start() while busy() is a caller error. Events arrive through poll().
    virtual void start(const ProviderRequest& request) = 0;
    // Ends the request now: no more events (not even Done) until the next start().
    virtual void cancel() = 0;
    virtual bool busy() const = 0;
    // The events that arrived since the last call, in order, on the caller's thread.
    virtual std::vector<ProviderEvent> poll() = 0;
};

} // namespace ayana::editor::assist
