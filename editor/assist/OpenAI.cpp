#include "OpenAI.h"

#include <ayana/core/Log.h>

#include <algorithm>
#include <format>
#include <fstream>

namespace ayana::editor::assist {

namespace {

std::string base64(std::string_view bytes) {
    static constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    usize i = 0;
    for (; i + 2 < bytes.size(); i += 3) {
        const u32 n = (u32(u8(bytes[i])) << 16) | (u32(u8(bytes[i + 1])) << 8) | u32(u8(bytes[i + 2]));
        out += kDigits[(n >> 18) & 63];
        out += kDigits[(n >> 12) & 63];
        out += kDigits[(n >> 6) & 63];
        out += kDigits[n & 63];
    }
    if (i < bytes.size()) {
        const bool two = i + 1 < bytes.size();
        const u32 n = (u32(u8(bytes[i])) << 16) | (two ? u32(u8(bytes[i + 1])) << 8 : 0u);
        out += kDigits[(n >> 18) & 63];
        out += kDigits[(n >> 12) & 63];
        out += two ? kDigits[(n >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

bool allowsNull(const Json& schema) {
    if (!schema.is_object()) return false;
    if (const auto t = schema.find("type"); t != schema.end()) {
        if (t->is_string()) return *t == "null";
        if (t->is_array()) return std::ranges::any_of(*t, [](const Json& v) { return v == "null"; });
    }
    for (const char* key : {"anyOf", "oneOf"})
        if (const auto a = schema.find(key); a != schema.end() && a->is_array())
            if (std::ranges::any_of(*a, [](const Json& s) { return allowsNull(s); })) return true;
    return false;
}

Json nullable(Json schema) {
    if (allowsNull(schema)) return schema;
    if (const auto t = schema.find("type"); t != schema.end() && (t->is_string() || t->is_array())) {
        Json types = t->is_string() ? Json::array({*t}) : *t;
        types.push_back("null");
        schema["type"] = types;
        if (const auto e = schema.find("enum"); e != schema.end() && e->is_array()) e->push_back(nullptr);
        return schema;
    }
    return {{"anyOf", Json::array({std::move(schema), {{"type", "null"}}})}};
}

// The strict form of a schema node; false when it can't be strict.
bool strictify(Json& s) {
    if (!s.is_object()) return true;
    s.erase("default"); // not part of strict mode's subset
    if (const auto one = s.find("oneOf"); one != s.end()) { // strict mode takes anyOf
        s["anyOf"] = *one;
        s.erase("oneOf");
    }
    for (const char* key : {"allOf", "not", "if", "then", "else", "dependentRequired", "dependentSchemas"})
        if (s.contains(key)) return false;
    const bool isObject = s.value("type", Json()) == "object" || s.contains("properties");
    if (isObject) {
        const auto props = s.find("properties");
        const auto extra = s.find("additionalProperties");
        // An open object (free-form values) can't be strict.
        if (props == s.end() || !props->is_object() || (extra != s.end() && *extra != false)) return false;
        if (extra == s.end() && props->empty()) return false;
        std::vector<std::string> wasRequired;
        if (const auto r = s.find("required"); r != s.end() && r->is_array())
            for (const Json& name : *r) wasRequired.push_back(name.get<std::string>());
        Json required = Json::array();
        for (auto& [name, prop] : props->items()) {
            if (!strictify(prop)) return false;
            if (std::ranges::find(wasRequired, name) == wasRequired.end()) prop = nullable(prop);
            required.push_back(name);
        }
        s["required"] = required;
        s["additionalProperties"] = false;
    }
    if (const auto items = s.find("items"); items != s.end() && !strictify(*items)) return false;
    for (const char* key : {"anyOf"})
        if (const auto a = s.find(key); a != s.end() && a->is_array())
            for (Json& sub : *a)
                if (!strictify(sub)) return false;
    return true;
}

std::string text(const Json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

} // namespace

const std::vector<OpenAIModel>& openAIModels() {
    // From OpenAI's model list, December 2026 (D-196). Sol is OpenAI's model "for everyday work, from coding to
    // powering agents"; Astra its flagship, about four times the price.
    static const std::vector<OpenAIModel> models = {
        {"gpt-6.2-sol", "GPT-6.2 Sol", "OpenAI's everyday model for coding and agents"},
        {"gpt-6.3-astra", "GPT-6.3 Astra", "OpenAI's flagship, for the hardest problems (about 4x the cost)"},
    };
    return models;
}

const OpenAIModel* findOpenAIModel(std::string_view id) {
    for (const OpenAIModel& m : openAIModels())
        if (id == m.id) return &m;
    return nullptr;
}

std::optional<Json> openAIStrictSchema(const Json& schema) {
    Json s = schema;
    if (!strictify(s)) return std::nullopt;
    return s;
}

Json stripAddedNulls(const Json& arguments, const Json& schema) {
    if (arguments.is_object() && schema.is_object()) {
        const auto props = schema.find("properties");
        Json out = Json::object();
        for (const auto& [name, value] : arguments.items()) {
            const Json sub = props != schema.end() && props->contains(name) ? (*props)[name] : Json();
            if (value.is_null() && !allowsNull(sub)) continue;
            out[name] = stripAddedNulls(value, sub);
        }
        return out;
    }
    if (arguments.is_array() && schema.is_object() && schema.contains("items")) {
        Json out = Json::array();
        for (const Json& v : arguments) out.push_back(stripAddedNulls(v, schema["items"]));
        return out;
    }
    return arguments;
}

Json openAIRequestBody(const ProviderRequest& request, const OpenAIConfig& config) {
    Json input = Json::array();
    for (const Turn& turn : request.turns) {
        switch (turn.role) {
        case Turn::Role::User: {
            Json content = Json::array();
            for (const Block& b : turn.blocks)
                if (b.kind == Block::Kind::Text) content.push_back({{"type", "input_text"}, {"text", b.text}});
            input.push_back({{"role", "user"}, {"content", content}});
            break;
        }
        case Turn::Role::Assistant:
            if (turn.rawFrom == "OpenAI" && turn.raw.is_array()) { // exactly as it came (encrypted reasoning)
                for (const Json& item : turn.raw) input.push_back(item);
                break;
            }
            for (const Block& b : turn.blocks) {
                if (b.kind == Block::Kind::Text && !b.text.empty())
                    input.push_back({{"role", "assistant"}, {"content", b.text}});
                else if (b.kind == Block::Kind::ToolCall)
                    input.push_back({{"type", "function_call"}, {"call_id", b.callId}, {"name", b.tool},
                                     {"arguments", b.input.dump()}});
            }
            break;
        case Turn::Role::ToolResults:
            for (const Block& b : turn.blocks) {
                Json output = b.text;
                if (!b.imagePng.empty())
                    output = Json::array({{{"type", "input_text"}, {"text", b.text}},
                                          {{"type", "input_image"},
                                           {"image_url", "data:image/png;base64," + base64(b.imagePng)}}});
                input.push_back({{"type", "function_call_output"}, {"call_id", b.callId}, {"output", output}});
            }
            break;
        }
    }
    Json tools = Json::array();
    for (const Tool* tool : request.tools) {
        const std::optional<Json> strict = openAIStrictSchema(tool->inputSchema);
        tools.push_back({{"type", "function"},
                         {"name", tool->name},
                         {"description", tool->description},
                         {"parameters", strict ? *strict : tool->inputSchema},
                         {"strict", strict.has_value()}});
    }
    return {{"model", config.model},
            {"instructions", request.system},
            {"input", input},
            {"tools", tools},
            {"tool_choice", "auto"},
            {"parallel_tool_calls", true},
            {"reasoning", {{"effort", config.effort}}},
            {"max_output_tokens", config.maxOutputTokens},
            {"store", false},
            {"include", Json::array({"reasoning.encrypted_content"})},
            {"stream", true}};
}

std::string openAIHttpError(int status, const HttpHeaders& headers, const std::string& body, const std::string& model) {
    const Json j = Json::parse(body, nullptr, false);
    const Json error = j.is_object() && j.contains("error") && j["error"].is_object() ? j["error"] : Json::object();
    const std::string message = text(error, "message");
    const std::string code = text(error, "code");
    const std::string detail = message.empty() ? std::string() : " (" + message + ")";
    switch (status) {
    case 401: return "OpenAI didn't accept the API key. Check it in Preferences > AI.";
    case 403: return "OpenAI refused the request" + detail + ".";
    case 404:
        if (code == "model_not_found")
            return std::format("This OpenAI key can't use {}. Pick another model in Preferences > AI.", model);
        return "OpenAI couldn't find that" + detail + ".";
    case 429: {
        static constexpr std::string_view kQuota[] = {"insufficient_quota",           "credit_balance_exhausted",
                                                      "organization_spend_limit_exceeded", "project_spend_limit_exceeded",
                                                      "api_key_spend_limit_exceeded", "organization_usage_limit_exceeded"};
        if (std::ranges::find(kQuota, code) != std::end(kQuota))
            return "Your OpenAI account is out of credit or over a spending limit" + detail + ".";
        const std::string_view wait = findHeader(headers, "retry-after");
        return wait.empty() ? "OpenAI's rate limit was reached. Wait a moment and send the request again."
                            : std::format("OpenAI's rate limit was reached. Try again in {} seconds.", wait);
    }
    case 500:
    case 502:
    case 503:
    case 504: return std::format("OpenAI is having trouble (HTTP {}). Try again in a moment.", status);
    default: return std::format("OpenAI couldn't take the request (HTTP {}){}.", status, detail);
    }
}

// --- The stream -------------------------------------------------------------------------------------------------

OpenAIStreamParser::OpenAIStreamParser(std::vector<const Tool*> tools, std::string model)
    : m_tools(std::move(tools)), m_model(std::move(model)) {}

void OpenAIStreamParser::head(int status, HttpHeaders headers) {
    m_status = status;
    m_headers = std::move(headers);
}

std::vector<ProviderEvent> OpenAIStreamParser::data(std::string_view bytes) {
    std::vector<ProviderEvent> out;
    if (m_finished) return out;
    if (m_status != 200) {
        if (m_errorBody.size() < 64 * 1024) m_errorBody.append(bytes);
        return out;
    }
    for (const SseEvent& e : m_sse.feed(bytes)) {
        event(e, out);
        if (m_finished) break;
    }
    return out;
}

void OpenAIStreamParser::finish(ProviderEvent e, std::vector<ProviderEvent>& out) {
    if (e.kind == ProviderEvent::Kind::Done) e.raw = m_raw;
    out.push_back(std::move(e));
    m_finished = true;
}

void OpenAIStreamParser::event(const SseEvent& e, std::vector<ProviderEvent>& out) {
    if (e.data == "[DONE]") return;
    const Json j = Json::parse(e.data, nullptr, false);
    if (!j.is_object()) return;
    const std::string type = text(j, "type");
    using Kind = ProviderEvent::Kind;
    using Stop = ProviderEvent::Stop;
    if (type == "response.output_text.delta" || type == "response.refusal.delta") {
        if (type == "response.refusal.delta") m_refused = true;
        if (const std::string delta = text(j, "delta"); !delta.empty()) out.push_back({Kind::Text, delta, {}, Stop::EndTurn, {}});
    } else if (type == "response.output_item.done") {
        const Json item = j.value("item", Json::object());
        m_raw.push_back(item);
        if (text(item, "type") != "function_call") return;
        m_calls = true;
        ProviderEvent call{Kind::ToolCall, {}, {}, Stop::EndTurn, {}};
        call.call.kind = Block::Kind::ToolCall;
        call.call.callId = text(item, "call_id");
        call.call.tool = text(item, "name");
        const std::string arguments = text(item, "arguments");
        Json input = Json::parse(arguments.empty() ? "{}" : arguments, nullptr, false);
        if (input.is_discarded()) input = arguments; // not an object: the session answers with an error
        for (const Tool* tool : m_tools)
            if (tool->name == call.call.tool) input = stripAddedNulls(input, tool->inputSchema);
        call.call.input = std::move(input);
        out.push_back(std::move(call));
    } else if (type == "response.completed") {
        finish({Kind::Done, {}, {}, m_calls ? Stop::ToolUse : m_refused ? Stop::Refusal : Stop::EndTurn, {}}, out);
    } else if (type == "response.incomplete") {
        const Json response = j.value("response", Json::object());
        const std::string reason = text(response.value("incomplete_details", Json::object()), "reason");
        if (reason == "max_output_tokens") finish({Kind::Done, {}, {}, Stop::MaxTokens, {}}, out);
        else if (reason == "content_filter") finish({Kind::Done, {}, {}, Stop::Refusal, {}}, out);
        else finish({Kind::Error, std::format("OpenAI stopped the reply early ({}).", reason.empty() ? "no reason given" : reason), {}, Stop::EndTurn, {}}, out);
    } else if (type == "response.failed") {
        const Json response = j.value("response", Json::object());
        const std::string message = text(response.value("error", Json::object()), "message");
        finish({Kind::Error, "OpenAI couldn't finish the reply" + (message.empty() ? "." : ": " + message), {}, Stop::EndTurn, {}}, out);
    } else if (type == "error") {
        std::string message = text(j, "message");
        if (message.empty() && j.contains("error") && j["error"].is_object()) message = text(j["error"], "message");
        finish({Kind::Error, "OpenAI: " + (message.empty() ? std::string("the request failed.") : message), {}, Stop::EndTurn, {}}, out);
    }
    // Other events (created, in_progress, output_item.added, argument deltas, ...) carry nothing the session needs:
    // a call is taken whole from output_item.done.
}

std::vector<ProviderEvent> OpenAIStreamParser::end(const std::string& error) {
    std::vector<ProviderEvent> out;
    if (m_finished) return out;
    using Kind = ProviderEvent::Kind;
    if (m_status != 0 && m_status != 200)
        finish({Kind::Error, openAIHttpError(m_status, m_headers, m_errorBody, m_model), {}, ProviderEvent::Stop::EndTurn, {}}, out);
    else if (!error.empty())
        finish({Kind::Error, "Couldn't reach OpenAI: " + error, {}, ProviderEvent::Stop::EndTurn, {}}, out);
    else
        finish({Kind::Error, "OpenAI's reply was cut off before it finished. Send the request again.", {}, ProviderEvent::Stop::EndTurn, {}}, out);
    return out;
}

// --- The provider -----------------------------------------------------------------------------------------------

OpenAIProvider::OpenAIProvider(OpenAIConfig config) : m_config(std::move(config)) {}
OpenAIProvider::~OpenAIProvider() = default;

std::string OpenAIProvider::model() const {
    const OpenAIModel* m = findOpenAIModel(m_config.model);
    return m ? m->name : m_config.model;
}

void OpenAIProvider::start(const ProviderRequest& request) {
    cancel();
    ++m_requests;
    const std::string body = openAIRequestBody(request, m_config).dump();
    record("request.json", body, false);
    HttpRequest http;
    http.method = "POST";
    http.url = m_config.baseUrl + "/responses";
    http.headers = {{"Authorization", "Bearer " + m_config.apiKey},
                    {"Content-Type", "application/json"},
                    {"Accept", "text/event-stream"}};
    http.body = body;
    m_parser = std::make_unique<OpenAIStreamParser>(request.tools, m_config.model);
    m_stream = std::make_unique<HttpStream>(std::move(http));
}

void OpenAIProvider::cancel() {
    m_stream.reset(); // cancels and joins
    m_parser.reset();
}

std::vector<ProviderEvent> OpenAIProvider::poll() {
    std::vector<ProviderEvent> out;
    if (!m_stream) return out;
    for (HttpEvent& e : m_stream->poll()) {
        std::vector<ProviderEvent> events;
        switch (e.kind) {
        case HttpEvent::Kind::Head:
            if (e.status != 200) log::warn("OpenAI answered HTTP {}", e.status);
            m_parser->head(e.status, std::move(e.headers));
            break;
        case HttpEvent::Kind::Data:
            record("stream.sse", e.data, true);
            events = m_parser->data(e.data);
            break;
        case HttpEvent::Kind::Done: events = m_parser->end({}); break;
        case HttpEvent::Kind::Error: events = m_parser->end(e.data); break;
        }
        for (ProviderEvent& p : events) out.push_back(std::move(p));
        if (m_parser->finished()) break;
    }
    if (m_parser->finished()) cancel(); // one Done or Error, then nothing
    return out;
}

void OpenAIProvider::record(const std::string& suffix, std::string_view bytes, bool append) {
    if (m_config.record.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(m_config.record, ec);
    std::ofstream f(m_config.record / std::format("openai-{:03}-{}", m_requests, suffix),
                    std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

} // namespace ayana::editor::assist
