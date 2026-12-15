#pragma once

// The OpenAI provider (M3-B1 step 6, D-196): the Responses API (POST /v1/responses), streamed as server-sent events,
// with B0's tools as function tools. Requests are stateless (store: false): each one carries the whole conversation,
// and the reasoning and output items of earlier rounds go back exactly as they came (Turn::raw), as OpenAI asks for
// reasoning models that call tools. Editor-only (D-043).
//
// The pieces are separate so the tests can check each without the network: the request body, the strict-schema
// conversion, the stream parser and the error messages. OpenAIProvider ties them to HttpStream.

#include "Http.h"
#include "Provider.h"
#include "Sse.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ayana::editor::assist {

// The models Preferences > AI offers (a small table, easy to update). The first is the default.
struct OpenAIModel {
    const char* id;   // "gpt-6.2-sol"
    const char* name; // "GPT-6.2 Sol"
    const char* note; // one line for Preferences
};
const std::vector<OpenAIModel>& openAIModels();
const OpenAIModel* findOpenAIModel(std::string_view id);
// Reasoning effort: "medium" (the default) or "high".
inline constexpr const char* kOpenAIEfforts[] = {"medium", "high"};

struct OpenAIConfig {
    std::string apiKey;
    std::string model = "gpt-6.2-sol";
    std::string effort = "medium";
    std::string baseUrl = "https://api.openai.com/v1";
    int maxOutputTokens = 32000;   // reasoning counts too; OpenAI suggests leaving at least 25,000
    std::filesystem::path record; // non-empty: each request body and raw stream is written here (AYANA_ASSIST_RECORD)
};

// A tool's input schema in strict mode: every object lists all its properties as required and allows no others, and
// a property that was optional becomes nullable. Nullopt when the schema can't be strict (an object whose properties
// are open, like propose's "fields"): then the tool goes without strict and its input is checked here as before.
std::optional<Json> openAIStrictSchema(const Json& schema);
// The nulls strict mode adds for optional properties, taken out again, so a tool sees what it would have without
// strict. A property whose own schema allows null keeps it (propose's "parent": null means the scene root).
Json stripAddedNulls(const Json& arguments, const Json& schema);

// The request body for one request.
Json openAIRequestBody(const ProviderRequest& request, const OpenAIConfig& config);

// What an error reply (or a status before the stream) means, for the user.
std::string openAIHttpError(int status, const HttpHeaders& headers, const std::string& body, const std::string& model);

// Reads one streamed reply into ProviderEvents.
class OpenAIStreamParser {
public:
    OpenAIStreamParser(std::vector<const Tool*> tools, std::string model);
    void head(int status, HttpHeaders headers);
    std::vector<ProviderEvent> data(std::string_view bytes);
    // The HTTP stream ended: `error` is HttpStream's error, "" when it ended cleanly.
    std::vector<ProviderEvent> end(const std::string& error);
    bool finished() const { return m_finished; }

private:
    void event(const SseEvent& e, std::vector<ProviderEvent>& out);
    void finish(ProviderEvent e, std::vector<ProviderEvent>& out);

    std::vector<const Tool*> m_tools;
    std::string m_model;
    int m_status = 0;
    HttpHeaders m_headers;
    std::string m_errorBody; // a non-200 reply's body
    SseParser m_sse;
    Json m_raw = Json::array(); // output items, as they came
    bool m_calls = false;
    bool m_refused = false;
    bool m_finished = false;
};

class OpenAIProvider final : public IAIProvider {
public:
    explicit OpenAIProvider(OpenAIConfig config);
    ~OpenAIProvider() override;

    std::string name() const override { return "OpenAI"; }
    std::string model() const override;
    bool sendsProjectData() const override { return true; }

    void start(const ProviderRequest& request) override;
    void cancel() override;
    bool busy() const override { return m_stream != nullptr; }
    std::vector<ProviderEvent> poll() override;

private:
    void record(const std::string& suffix, std::string_view bytes, bool append);

    OpenAIConfig m_config;
    std::unique_ptr<HttpStream> m_stream;
    std::unique_ptr<OpenAIStreamParser> m_parser;
    int m_requests = 0;
};

} // namespace ayana::editor::assist
