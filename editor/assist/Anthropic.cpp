#include "Anthropic.h"

#include <ayana/core/Log.h>

#include <algorithm>
#include <cstddef>
#include <format>
#include <fstream>

namespace ayana::editor::assist {

namespace {

std::string text(const Json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

// The bounds strict mode doesn't take, said in words instead ("at least 1, at most 500").
std::string boundsInWords(Json& s) {
    std::vector<std::string> said;
    const auto take = [&](const char* key) -> std::optional<std::string> {
        const auto it = s.find(key);
        if (it == s.end()) return std::nullopt;
        std::string v = it->dump();
        s.erase(it);
        return v;
    };
    const auto items = [&](const char* min, const char* max, const char* unit) {
        std::optional<std::string> lo = take(min), hi = take(max);
        if (lo && hi && *lo == *hi) said.push_back(std::format("exactly {} {}", *lo, unit));
        else {
            if (lo) said.push_back(std::format("at least {} {}", *lo, unit));
            if (hi) said.push_back(std::format("at most {} {}", *hi, unit));
        }
    };
    if (auto v = take("minimum")) said.push_back("at least " + *v);
    if (auto v = take("exclusiveMinimum")) said.push_back("above " + *v);
    if (auto v = take("maximum")) said.push_back("at most " + *v);
    if (auto v = take("exclusiveMaximum")) said.push_back("below " + *v);
    if (auto v = take("multipleOf")) said.push_back("a multiple of " + *v);
    items("minLength", "maxLength", "characters");
    // minItems of 0 or 1 is fine in strict mode; more is said in words, with maxItems.
    const auto minItems = s.find("minItems");
    if ((minItems != s.end() && minItems->is_number_integer() && minItems->get<i64>() > 1) || s.contains("maxItems"))
        items("minItems", "maxItems", "items");
    std::string joined;
    for (const std::string& part : said) joined += (joined.empty() ? "" : ", ") + part;
    return joined;
}

bool strictify(Json& s) {
    if (!s.is_object()) return true;
    if (const auto one = s.find("oneOf"); one != s.end()) { // strict mode takes anyOf
        s["anyOf"] = *one;
        s.erase("oneOf");
    }
    for (const char* key : {"not", "allOf", "if", "then", "else", "dependentRequired", "dependentSchemas", "patternProperties"})
        if (s.contains(key)) return false;
    if (s.contains("anyOf") && (s.contains("type") || s.contains("properties"))) return false;
    if (const std::string bounds = boundsInWords(s); !bounds.empty()) {
        const std::string description = text(s, "description");
        s["description"] = description.empty() ? bounds : description + " (" + bounds + ")";
    }
    const bool isObject = s.value("type", Json()) == "object" || s.contains("properties");
    if (isObject) {
        const auto props = s.find("properties");
        const auto extra = s.find("additionalProperties");
        // An open object (free-form values) can't be strict.
        if (props == s.end() || !props->is_object() || (extra != s.end() && *extra != false)) return false;
        if (extra == s.end() && props->empty()) return false;
        for (auto& [name, prop] : props->items())
            if (!strictify(prop)) return false;
        s["additionalProperties"] = false;
    }
    if (const auto items = s.find("items"); items != s.end() && !strictify(*items)) return false;
    if (const auto any = s.find("anyOf"); any != s.end() && any->is_array())
        for (Json& sub : *any)
            if (!strictify(sub)) return false;
    return true;
}

void addCost(const Json& s, StrictCost& cost) {
    if (!s.is_object()) return;
    if (s.contains("anyOf") || (s.contains("type") && s["type"].is_array())) ++cost.unions;
    if (const auto props = s.find("properties"); props != s.end() && props->is_object()) {
        const Json required = s.value("required", Json::array());
        for (const auto& [name, prop] : props->items()) {
            if (std::ranges::find(required, Json(name)) == required.end()) ++cost.optional;
            addCost(prop, cost);
        }
    }
    if (const auto items = s.find("items"); items != s.end()) addCost(*items, cost);
    if (const auto any = s.find("anyOf"); any != s.end() && any->is_array())
        for (const Json& sub : *any) addCost(sub, cost);
}

Json textBlock(const std::string& s) { return {{"type", "text"}, {"text", s}}; }

} // namespace

const std::vector<AnthropicModel>& anthropicModels() {
    // D-196, D-202. Opus 5.5 is Anthropic's model for long agentic work; Sonnet 5.5 costs half as much; Haiku 5.5 is
    // the fast, cheap one. Haiku 5.5 has no server-side fallback, and progress updates aren't documented for it.
    static const std::vector<AnthropicModel> models = {
        {"claude-opus-5-5", "Claude Opus 5.5", "Anthropic's model for long agentic work, the best fit for Assist", true, true},
        {"claude-sonnet-5-5", "Claude Sonnet 5.5", "Faster, at about half the cost of Opus", true, true},
        {"claude-haiku-5-5", "Claude Haiku 5.5", "The fastest and cheapest, for simple requests", false, false},
    };
    return models;
}

const AnthropicModel* findAnthropicModel(std::string_view id) {
    for (const AnthropicModel& m : anthropicModels())
        if (id == m.id) return &m;
    return nullptr;
}

std::optional<Json> anthropicStrictSchema(const Json& schema) {
    Json s = schema;
    if (!strictify(s)) return std::nullopt;
    return s;
}

StrictCost anthropicStrictCost(const Json& strictSchema) {
    StrictCost cost;
    addCost(strictSchema, cost);
    return cost;
}

Json anthropicRequestBody(const ProviderRequest& request, const AnthropicConfig& config) {
    Json messages = Json::array();
    // Consecutive turns of the same role become one message (a stopped round's results, then the next request).
    const auto add = [&](const char* role, Json content) {
        if (!messages.empty() && messages.back()["role"] == role) {
            for (Json& c : content) messages.back()["content"].push_back(std::move(c));
            return;
        }
        messages.push_back({{"role", role}, {"content", std::move(content)}});
    };
    for (const Turn& turn : request.turns) {
        Json content = Json::array();
        switch (turn.role) {
        case Turn::Role::User:
            for (const Block& b : turn.blocks)
                if (b.kind == Block::Kind::Text && !b.text.empty()) content.push_back(textBlock(b.text));
            if (content.empty()) content.push_back(textBlock("(empty)"));
            add("user", std::move(content));
            break;
        case Turn::Role::Assistant:
            if (turn.rawFrom == "Anthropic" && turn.raw.is_array() && !turn.raw.empty()) {
                add("assistant", turn.raw); // exactly as it came: thinking blocks and their signatures
                break;
            }
            for (const Block& b : turn.blocks) {
                if (b.kind == Block::Kind::Text && !b.text.empty()) content.push_back(textBlock(b.text));
                else if (b.kind == Block::Kind::ToolCall)
                    content.push_back({{"type", "tool_use"}, {"id", b.callId}, {"name", b.tool},
                                       {"input", b.input.is_object() ? b.input : Json::object()}});
            }
            if (content.empty()) content.push_back(textBlock("[No reply]"));
            add("assistant", std::move(content));
            break;
        case Turn::Role::ToolResults:
            for (const Block& b : turn.blocks) {
                const std::string said = b.text.empty() ? std::string("(no output)") : b.text;
                Json result = {{"type", "tool_result"}, {"tool_use_id", b.callId}, {"content", said}};
                if (!b.imagePng.empty())
                    result["content"] = Json::array({textBlock(said),
                                                     {{"type", "image"},
                                                      {"source", {{"type", "base64"}, {"media_type", "image/png"},
                                                                  {"data", base64(b.imagePng)}}}}});
                if (b.isError) result["is_error"] = true;
                content.push_back(std::move(result));
            }
            add("user", std::move(content));
            break;
        }
    }

    // Strict where the schema allows it and the request's limits have room, in tools()' fixed order (D-202).
    Json tools = Json::array();
    int strictTools = 0;
    StrictCost spent;
    for (const Tool* tool : request.tools) {
        Json t = {{"name", tool->name}, {"description", tool->description}, {"input_schema", tool->inputSchema}};
        if (const std::optional<Json> strict = anthropicStrictSchema(tool->inputSchema)) {
            const StrictCost cost = anthropicStrictCost(*strict);
            if (strictTools < kAnthropicMaxStrictTools && spent.optional + cost.optional <= kAnthropicMaxOptionalParameters &&
                spent.unions + cost.unions <= kAnthropicMaxUnionParameters) {
                t["input_schema"] = *strict;
                t["strict"] = true;
                ++strictTools;
                spent.optional += cost.optional;
                spent.unions += cost.unions;
            }
        }
        tools.push_back(std::move(t));
    }

    const AnthropicModel* model = findAnthropicModel(config.model);
    Json thinking = {{"type", "adaptive"}};
    if (model && model->updates) thinking["display"] = "updates"; // a line before each tool call, for the panel
    Json body = {
        {"model", config.model},
        {"max_tokens", config.maxTokens},
        {"stream", true},
        // A cache breakpoint after the tools and the system prompt (they come first and never change), and the
        // top-level one at the end of the conversation, so each round reads the rounds before it from the cache.
        {"system", Json::array({{{"type", "text"}, {"text", request.system}, {"cache_control", {{"type", "ephemeral"}}}}})},
        {"cache_control", {{"type", "ephemeral"}}},
        {"messages", messages},
        {"tools", tools},
        {"tool_choice", {{"type", "auto"}}}, // forced tool choice is a 400 on Opus 5.5 and Sonnet 5.5
        {"thinking", thinking},
        {"output_config", {{"effort", config.effort}}},
    };
    if (model && model->fallbacks) body["fallbacks"] = "default"; // a declined request retries on another model
    return body;
}

HttpHeaders anthropicHeaders(const AnthropicConfig& config) {
    HttpHeaders headers = {{"x-api-key", config.apiKey},
                           {"anthropic-version", kAnthropicVersion},
                           {"Content-Type", "application/json"},
                           {"Accept", "text/event-stream"}};
    std::string betas;
    if (const AnthropicModel* model = findAnthropicModel(config.model)) {
        if (model->fallbacks) betas = "server-side-fallback-2026-07-01";
        if (model->updates) betas += std::string(betas.empty() ? "" : ",") + "thinking-display-updates-2026-08-18";
    }
    if (!betas.empty()) headers.emplace_back("anthropic-beta", betas);
    return headers;
}

std::string anthropicHttpError(int status, const HttpHeaders& headers, const std::string& body, const std::string& model) {
    const Json j = Json::parse(body, nullptr, false);
    const Json error = j.is_object() && j.contains("error") && j["error"].is_object() ? j["error"] : Json::object();
    const std::string message = text(error, "message");
    const std::string detail = message.empty() ? std::string() : " (" + message + ")";
    switch (status) {
    case 401: return "Anthropic didn't accept the API key. Check it in Preferences > AI.";
    case 402: return "Your Anthropic account has a billing problem" + detail + ". Check it in the Claude Console.";
    case 403: return "Anthropic refused the request" + detail + ".";
    case 404: return std::format("This Anthropic key can't use {}. Pick another model in Preferences > AI.", model);
    case 413: return "The request is too large for Anthropic. Clear the conversation and try again.";
    case 429: {
        const std::string_view wait = findHeader(headers, "retry-after");
        return wait.empty() ? "Anthropic's rate limit was reached" + detail + ". Wait a moment and send the request again."
                            : std::format("Anthropic's rate limit was reached. Try again in {} seconds.", wait);
    }
    case 529: return "Anthropic is overloaded right now. Try again in a moment.";
    case 500:
    case 502:
    case 503:
    case 504: return std::format("Anthropic is having trouble (HTTP {}). Try again in a moment.", status);
    default: return std::format("Anthropic couldn't take the request (HTTP {}){}.", status, detail);
    }
}

// --- The stream -------------------------------------------------------------------------------------------------

AnthropicStreamParser::AnthropicStreamParser(std::string model) : m_model(std::move(model)) {}

void AnthropicStreamParser::head(int status, HttpHeaders headers) {
    m_status = status;
    m_headers = std::move(headers);
}

std::vector<ProviderEvent> AnthropicStreamParser::data(std::string_view bytes) {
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

void AnthropicStreamParser::finish(ProviderEvent e, std::vector<ProviderEvent>& out) {
    out.push_back(std::move(e));
    m_finished = true;
}

// Text for the panel. Each block's text starts on its own paragraph, so a progress update and the reply after it
// don't run together.
void AnthropicStreamParser::show(Content& c, const std::string& s, std::vector<ProviderEvent>& out) {
    if (s.empty()) return;
    std::string piece = s;
    if (!c.shown && m_shownAny) piece = "\n\n" + piece;
    c.shown = true;
    m_shownAny = true;
    out.push_back({ProviderEvent::Kind::Text, std::move(piece), {}, ProviderEvent::Stop::EndTurn, {}});
}

void AnthropicStreamParser::event(const SseEvent& e, std::vector<ProviderEvent>& out) {
    const Json j = Json::parse(e.data, nullptr, false);
    if (!j.is_object()) return;
    const std::string type = text(j, "type");
    using Kind = ProviderEvent::Kind;
    using Stop = ProviderEvent::Stop;
    const auto at = [&]() -> Content* {
        const auto it = m_byIndex.find(j.value("index", i64(-1)));
        return it == m_byIndex.end() ? nullptr : &m_content[it->second];
    };
    if (type == "message_start") {
        const std::string served = text(j.value("message", Json::object()), "model");
        if (!served.empty() && served != m_model) log::info("Assist: {} is answering for {}", served, m_model);
    } else if (type == "content_block_start") {
        Json block = j.value("content_block", Json::object());
        if (text(block, "type") == "fallback")
            log::info("Assist: {} declined; {} continued", text(block.value("from", Json::object()), "model"),
                      text(block.value("to", Json::object()), "model"));
        m_byIndex[j.value("index", i64(-1))] = m_content.size();
        m_content.push_back({std::move(block), {}, false, {}, false});
    } else if (type == "content_block_delta") {
        Content* c = at();
        if (!c) return;
        const Json delta = j.value("delta", Json::object());
        const std::string kind = text(delta, "type");
        if (kind == "text_delta") {
            const std::string piece = text(delta, "text");
            c->block["text"] = text(c->block, "text") + piece;
            show(*c, piece, out);
        } else if (kind == "thinking_delta") { // with display "updates", only progress updates carry text
            const std::string piece = text(delta, "thinking");
            c->block["thinking"] = text(c->block, "thinking") + piece;
            show(*c, piece, out);
        } else if (kind == "signature_delta") {
            c->block["signature"] = text(c->block, "signature") + text(delta, "signature");
        } else if (kind == "input_json_delta") {
            c->partial += text(delta, "partial_json");
        } else if (kind == "citations_delta" && delta.contains("citation")) {
            if (!c->block.contains("citations") || !c->block["citations"].is_array()) c->block["citations"] = Json::array();
            c->block["citations"].push_back(delta["citation"]);
        }
    } else if (type == "content_block_stop") {
        Content* c = at();
        if (!c || text(c->block, "type") != "tool_use") return;
        Json input = c->partial.empty() ? Json::object() : Json::parse(c->partial, nullptr, false);
        if (!input.is_object()) { // the session answers with an error; the history keeps a valid block
            c->badInput = true;
            c->rawInput = c->partial;
            input = Json::object();
        }
        c->block["input"] = std::move(input);
    } else if (type == "message_delta") {
        if (const std::string reason = text(j.value("delta", Json::object()), "stop_reason"); !reason.empty())
            m_stopReason = reason;
    } else if (type == "message_stop") {
        complete(out);
    } else if (type == "error") {
        const Json error = j.value("error", Json::object());
        const std::string kind = text(error, "type");
        const std::string message = text(error, "message");
        if (kind == "overloaded_error") finish({Kind::Error, "Anthropic is overloaded right now. Try again in a moment.", {}, Stop::EndTurn, {}}, out);
        else if (kind == "rate_limit_error")
            finish({Kind::Error, "Anthropic's rate limit was reached. Wait a moment and send the request again.", {}, Stop::EndTurn, {}}, out);
        else finish({Kind::Error, "Anthropic: " + (message.empty() ? std::string("the request failed.") : message), {}, Stop::EndTurn, {}}, out);
    }
    // ping, and event types added later, carry nothing the session needs.
}

// The reply is whole. After a refusal fallback partway through, the thinking and tool calls before the last switch
// point are left out of what goes back (the fallback block stays where it was), and those calls don't run.
void AnthropicStreamParser::complete(std::vector<ProviderEvent>& out) {
    using Kind = ProviderEvent::Kind;
    using Stop = ProviderEvent::Stop;
    std::ptrdiff_t lastFallback = -1;
    for (usize i = 0; i < m_content.size(); ++i)
        if (text(m_content[i].block, "type") == "fallback") lastFallback = static_cast<std::ptrdiff_t>(i);
    Json raw = Json::array();
    bool calls = false;
    for (usize i = 0; i < m_content.size(); ++i) {
        Content& c = m_content[i];
        const std::string type = text(c.block, "type");
        const bool before = static_cast<std::ptrdiff_t>(i) < lastFallback;
        if (before && (type == "thinking" || type == "redacted_thinking" || type == "tool_use")) continue;
        raw.push_back(c.block);
        if (type != "tool_use") continue;
        calls = true;
        ProviderEvent call{Kind::ToolCall, {}, {}, Stop::EndTurn, {}};
        call.call.kind = Block::Kind::ToolCall;
        call.call.callId = text(c.block, "id");
        call.call.tool = text(c.block, "name");
        call.call.input = c.badInput ? Json(c.rawInput) : c.block["input"];
        out.push_back(std::move(call));
    }
    if (m_stopReason == "model_context_window_exceeded") {
        finish({Kind::Error, "The conversation is too long for the model. Clear it and start again.", {}, Stop::EndTurn, {}}, out);
        return;
    }
    Stop stop = Stop::EndTurn;
    if (m_stopReason == "tool_use" && calls) stop = Stop::ToolUse;
    else if (m_stopReason == "max_tokens") stop = Stop::MaxTokens;
    else if (m_stopReason == "refusal") stop = Stop::Refusal; // the fallbacks declined too, if the model has them
    else if (m_stopReason.empty()) {
        finish({Kind::Error, "Anthropic ended the reply without saying why. Send the request again.", {}, Stop::EndTurn, {}}, out);
        return;
    }
    finish({Kind::Done, {}, {}, stop, std::move(raw)}, out);
}

std::vector<ProviderEvent> AnthropicStreamParser::end(const std::string& error) {
    std::vector<ProviderEvent> out;
    if (m_finished) return out;
    using Kind = ProviderEvent::Kind;
    if (m_status != 0 && m_status != 200)
        finish({Kind::Error, anthropicHttpError(m_status, m_headers, m_errorBody, m_model), {}, ProviderEvent::Stop::EndTurn, {}}, out);
    else if (!error.empty())
        finish({Kind::Error, "Couldn't reach Anthropic: " + error, {}, ProviderEvent::Stop::EndTurn, {}}, out);
    else
        finish({Kind::Error, "Anthropic's reply was cut off before it finished. Send the request again.", {}, ProviderEvent::Stop::EndTurn, {}}, out);
    return out;
}

// --- The provider -----------------------------------------------------------------------------------------------

AnthropicProvider::AnthropicProvider(AnthropicConfig config) : m_config(std::move(config)) {}
AnthropicProvider::~AnthropicProvider() = default;

std::string AnthropicProvider::model() const {
    const AnthropicModel* m = findAnthropicModel(m_config.model);
    return m ? m->name : m_config.model;
}

void AnthropicProvider::start(const ProviderRequest& request) {
    cancel();
    ++m_requests;
    const std::string body = anthropicRequestBody(request, m_config).dump();
    record("request.json", body, false);
    HttpRequest http;
    http.method = "POST";
    http.url = m_config.baseUrl + "/messages";
    http.headers = anthropicHeaders(m_config);
    http.body = body;
    m_parser = std::make_unique<AnthropicStreamParser>(m_config.model);
    m_stream = std::make_unique<HttpStream>(std::move(http));
}

void AnthropicProvider::cancel() {
    m_stream.reset(); // cancels and joins
    m_parser.reset();
}

std::vector<ProviderEvent> AnthropicProvider::poll() {
    std::vector<ProviderEvent> out;
    if (!m_stream) return out;
    for (HttpEvent& e : m_stream->poll()) {
        std::vector<ProviderEvent> events;
        switch (e.kind) {
        case HttpEvent::Kind::Head:
            if (e.status != 200) log::warn("Anthropic answered HTTP {}", e.status);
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

void AnthropicProvider::record(const std::string& suffix, std::string_view bytes, bool append) {
    if (m_config.record.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(m_config.record, ec);
    std::ofstream f(m_config.record / std::format("anthropic-{:03}-{}", m_requests, suffix),
                    std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

} // namespace ayana::editor::assist
