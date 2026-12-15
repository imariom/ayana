#pragma once

// The Anthropic provider (M3-B1 step 7, D-196, D-202): the Messages API (POST /v1/messages, anthropic-version
// 2026-10-21), streamed as server-sent events, with B0's tools as client tools. Each request carries the whole
// conversation; Claude's own content blocks (thinking blocks with their signatures included) go back exactly as they
// came (Turn::raw), which the models need to keep their reasoning across tool calls. The history only ever grows, so
// the prompt cache and the thinking blocks stay valid from one round to the next. Editor-only (D-043).
//
// As for OpenAI, the pieces are separate so the tests can check each without the network: the request body, the
// strict-schema conversion, the stream parser and the error messages. AnthropicProvider ties them to HttpStream.

#include "Http.h"
#include "Provider.h"
#include "Sse.h"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ayana::editor::assist {

inline constexpr const char* kAnthropicVersion = "2026-10-21";

// The models Preferences > AI offers (a small table, easy to update). The first is the default.
struct AnthropicModel {
    const char* id;   // "claude-opus-5-5"
    const char* name; // "Claude Opus 5.5"
    const char* note; // one line for Preferences
    bool fallbacks;   // takes server-side refusal fallbacks (fallbacks: "default")
    bool updates;     // writes progress updates between tool calls (thinking.display: "updates")
};
const std::vector<AnthropicModel>& anthropicModels();
const AnthropicModel* findAnthropicModel(std::string_view id);
// Effort: "medium" (the default) or "high".
inline constexpr const char* kAnthropicEfforts[] = {"medium", "high"};

struct AnthropicConfig {
    std::string apiKey;
    std::string model = "claude-opus-5-5";
    std::string effort = "medium";
    std::string baseUrl = "https://api.anthropic.com/v1";
    int maxTokens = 64000;        // thinking counts too; Anthropic suggests 64K for long agentic turns
    std::filesystem::path record; // non-empty: each request body and raw stream is written here (AYANA_ASSIST_RECORD)
};

// Strict tool use's limits for one request (Anthropic's structured outputs guide).
inline constexpr int kAnthropicMaxStrictTools = 20;
inline constexpr int kAnthropicMaxOptionalParameters = 24;
inline constexpr int kAnthropicMaxUnionParameters = 16;

// A tool's input schema for strict tool use: the keywords strict mode doesn't take (number and length bounds, more
// than one minItems) move into the property's description, and oneOf becomes anyOf; the tool checks them itself
// when it runs. Optional properties stay optional. Nullopt when the schema can't be strict (an object whose
// properties are open, like propose's "fields"): then the tool goes without strict.
std::optional<Json> anthropicStrictSchema(const Json& schema);
// What a strict schema spends of a request's limits.
struct StrictCost {
    int optional = 0; // properties not in their object's "required"
    int unions = 0;   // anyOf, or a list of types
};
StrictCost anthropicStrictCost(const Json& strictSchema);

// The request body for one request, and its headers (the key, the version, the betas the model needs).
Json anthropicRequestBody(const ProviderRequest& request, const AnthropicConfig& config);
HttpHeaders anthropicHeaders(const AnthropicConfig& config);

// What an error reply (or a status before the stream) means, for the user.
std::string anthropicHttpError(int status, const HttpHeaders& headers, const std::string& body, const std::string& model);

// Reads one streamed reply into ProviderEvents. Text and progress updates stream as Text; tool calls are held until
// the reply ends, because a refusal fallback partway through takes back the calls made before it.
class AnthropicStreamParser {
public:
    explicit AnthropicStreamParser(std::string model);
    void head(int status, HttpHeaders headers);
    std::vector<ProviderEvent> data(std::string_view bytes);
    // The HTTP stream ended: `error` is HttpStream's error, "" when it ended cleanly.
    std::vector<ProviderEvent> end(const std::string& error);
    bool finished() const { return m_finished; }

private:
    struct Content {
        Json block;          // as it will go back: text, thinking, redacted_thinking, tool_use, fallback, ...
        std::string partial; // tool_use: the input's JSON as it streams
        bool badInput = false;
        std::string rawInput; // tool_use whose input wasn't JSON: what came
        bool shown = false;   // some of its text was streamed to the panel
    };
    void event(const SseEvent& e, std::vector<ProviderEvent>& out);
    void show(Content& c, const std::string& text, std::vector<ProviderEvent>& out);
    void complete(std::vector<ProviderEvent>& out);
    void finish(ProviderEvent e, std::vector<ProviderEvent>& out);

    std::string m_model;
    int m_status = 0;
    HttpHeaders m_headers;
    std::string m_errorBody; // a non-200 reply's body
    SseParser m_sse;
    std::vector<Content> m_content;
    std::map<i64, usize> m_byIndex; // the stream's block index -> m_content
    std::string m_stopReason;
    bool m_shownAny = false;
    bool m_finished = false;
};

class AnthropicProvider final : public IAIProvider {
public:
    explicit AnthropicProvider(AnthropicConfig config);
    ~AnthropicProvider() override;

    std::string name() const override { return "Anthropic"; }
    std::string model() const override;
    bool sendsProjectData() const override { return true; }

    void start(const ProviderRequest& request) override;
    void cancel() override;
    bool busy() const override { return m_stream != nullptr; }
    std::vector<ProviderEvent> poll() override;

private:
    void record(const std::string& suffix, std::string_view bytes, bool append);

    AnthropicConfig m_config;
    std::unique_ptr<HttpStream> m_stream;
    std::unique_ptr<AnthropicStreamParser> m_parser;
    int m_requests = 0;
};

} // namespace ayana::editor::assist
