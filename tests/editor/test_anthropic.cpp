// The Anthropic provider without the network (M3-B1 step 7): strict tool schemas within the request's limits, the
// request body and headers, the error messages, and streams (tests/assist/fixtures/anthropic/*.sse) parsed in
// pieces of every size, refusal fallbacks included.

#include "assist/Anthropic.h"

#include <doctest/doctest.h>

#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace ayana::editor::assist;
using Kind = ProviderEvent::Kind;
using Stop = ProviderEvent::Stop;

namespace {

std::string fixture(const std::string& name) {
    std::ifstream f(std::string(AYANA_TEST_FIXTURES) + "/anthropic/" + name, std::ios::binary);
    REQUIRE_MESSAGE(f, "missing fixture " << name);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

std::vector<const Tool*> allTools() {
    std::vector<const Tool*> list;
    for (const Tool& t : tools()) list.push_back(&t);
    return list;
}

// A stream fed in random pieces (seeded: the same every run), as the network would.
std::vector<ProviderEvent> parse(const std::string& stream, unsigned seed, int status = 200, const std::string& httpError = {}) {
    AnthropicStreamParser parser("claude-opus-5-5");
    parser.head(status, {});
    std::vector<ProviderEvent> out;
    std::mt19937 rng(seed);
    for (size_t i = 0; i < stream.size();) {
        const size_t n = std::min<size_t>(stream.size() - i, 1 + rng() % 40);
        for (ProviderEvent& e : parser.data(std::string_view(stream).substr(i, n))) out.push_back(std::move(e));
        i += n;
    }
    for (ProviderEvent& e : parser.end(httpError)) out.push_back(std::move(e));
    return out;
}

std::string textOf(const std::vector<ProviderEvent>& events) {
    std::string s;
    for (const ProviderEvent& e : events)
        if (e.kind == Kind::Text) s += e.text;
    return s;
}

std::vector<Block> callsOf(const std::vector<ProviderEvent>& events) {
    std::vector<Block> calls;
    for (const ProviderEvent& e : events)
        if (e.kind == Kind::ToolCall) calls.push_back(e.call);
    return calls;
}

// Strict tool use's subset (Anthropic's structured outputs guide), checked on a converted schema.
void checkStrict(const Json& s, const std::string& where) {
    CAPTURE(where);
    REQUIRE(s.is_object());
    for (const char* banned : {"oneOf", "not", "minimum", "maximum", "exclusiveMinimum", "exclusiveMaximum", "multipleOf",
                               "minLength", "maxLength", "maxItems"})
        CHECK_FALSE(s.contains(banned));
    if (s.contains("minItems")) CHECK(s["minItems"].get<int>() <= 1);
    if (s.contains("properties")) {
        CHECK(s.value("additionalProperties", true) == false);
        for (const auto& [k, v] : s["properties"].items()) checkStrict(v, where + "." + k);
    }
    if (s.contains("items")) checkStrict(s["items"], where + "[]");
    if (s.contains("anyOf"))
        for (const Json& sub : s["anyOf"]) checkStrict(sub, where + "|");
}

Json findTool(const Json& body, const std::string& name) {
    for (const Json& t : body["tools"])
        if (t["name"] == name) return t;
    return {};
}

} // namespace

TEST_CASE("anthropic: every tool but propose is strict, within the request's limits") {
    int strictTools = 0;
    StrictCost total;
    for (const Tool& tool : tools()) {
        CAPTURE(tool.name);
        const std::optional<Json> strict = anthropicStrictSchema(tool.inputSchema);
        if (tool.name == "propose") {
            CHECK_FALSE(strict); // "fields" takes any component's values
            continue;
        }
        REQUIRE(strict);
        checkStrict(*strict, tool.name);
        ++strictTools;
        const StrictCost cost = anthropicStrictCost(*strict);
        total.optional += cost.optional;
        total.unions += cost.unions;
    }
    // A new tool that would break a limit fails here first (the request would send it without strict).
    CHECK(strictTools <= kAnthropicMaxStrictTools);
    CHECK(total.optional <= kAnthropicMaxOptionalParameters);
    CHECK(total.unions <= kAnthropicMaxUnionParameters);

    // The bounds the tools check themselves are said in the description instead.
    const Json schema = Json::parse(R"({"type":"object","properties":{
        "limit":{"type":"integer","minimum":1,"maximum":500,"description":"the newest N entries"},
        "seconds":{"type":"number","exclusiveMinimum":0},
        "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3},
        "kind":{"oneOf":[{"type":"string"},{"type":"integer"}]}},
        "required":["limit"],"additionalProperties":false})");
    const Json strict = *anthropicStrictSchema(schema);
    CHECK(strict["properties"]["limit"]["description"] == "the newest N entries (at least 1, at most 500)");
    CHECK(strict["properties"]["seconds"]["description"] == "above 0");
    CHECK(strict["properties"]["position"]["description"] == "exactly 3 items");
    CHECK(strict["properties"]["kind"].contains("anyOf"));
    CHECK(strict["required"] == Json::array({"limit"})); // optional properties stay optional
    const StrictCost cost = anthropicStrictCost(strict);
    CHECK(cost.optional == 3);
    CHECK(cost.unions == 1);
    // An open object can't be strict.
    CHECK_FALSE(anthropicStrictSchema(Json::parse(R"({"type":"object","properties":{},"additionalProperties":true})")));
}

TEST_CASE("anthropic: the request body and headers") {
    ProviderRequest request;
    request.system = "You are Ayana Assist.";
    request.tools = allTools();
    Turn user{Turn::Role::User, {Block::textBlock("[Editor note] earlier"), Block::textBlock("Make a crate")}, {}, {}};
    Turn assistant{Turn::Role::Assistant, {Block::textBlock("Looking.")}, {}, {}};
    Block call;
    call.kind = Block::Kind::ToolCall;
    call.callId = "toolu_1";
    call.tool = "screenshot";
    call.input = Json::object();
    assistant.blocks.push_back(call);
    Block shot;
    shot.kind = Block::Kind::ToolResult;
    shot.callId = "toolu_1";
    shot.text = R"({"bytes":3})";
    shot.imagePng = "PNG";
    Turn results{Turn::Role::ToolResults, {shot}, {}, {}};
    // A reply Claude gave earlier goes back exactly as it came, thinking blocks and signatures included.
    const Json raw = Json::parse(R"([{"type":"thinking","thinking":"","signature":"sig"},
        {"type":"text","text":"Checking."},{"type":"tool_use","id":"toolu_2","name":"get_console","input":{}}])");
    Turn replayed{Turn::Role::Assistant, {Block::textBlock("Checking.")}, raw, "Anthropic"};
    Block failed;
    failed.kind = Block::Kind::ToolResult;
    failed.callId = "toolu_2";
    failed.text = "The user stopped the request before this finished.";
    failed.isError = true;
    Turn stopped{Turn::Role::ToolResults, {failed}, {}, {}};
    Turn next{Turn::Role::User, {Block::textBlock("Try again")}, {}, {}};
    request.turns = {user, assistant, results, replayed, stopped, next};

    AnthropicConfig config;
    config.apiKey = "test-key";
    config.effort = "high";
    Json body = anthropicRequestBody(request, config);
    CHECK(body["model"] == "claude-opus-5-5");
    CHECK(body["max_tokens"] == 64000);
    CHECK(body["stream"] == true);
    CHECK(body["system"] == Json::parse(R"([{"type":"text","text":"You are Ayana Assist.","cache_control":{"type":"ephemeral"}}])"));
    CHECK(body["cache_control"] == Json({{"type", "ephemeral"}}));
    CHECK(body["tool_choice"] == Json({{"type", "auto"}}));
    CHECK(body["thinking"] == Json({{"type", "adaptive"}, {"display", "updates"}}));
    CHECK(body["output_config"] == Json({{"effort", "high"}}));
    CHECK(body["fallbacks"] == "default");
    for (const char* never : {"temperature", "top_p", "top_k"}) CHECK_FALSE(body.contains(never)); // 400 on 2026-10-21

    const Json& messages = body["messages"];
    REQUIRE(messages.size() == 5);
    CHECK(messages[0]["role"] == "user");
    CHECK(messages[0]["content"].size() == 2);
    CHECK(messages[0]["content"][1] == Json({{"type", "text"}, {"text", "Make a crate"}}));
    CHECK(messages[1]["role"] == "assistant");
    CHECK(messages[1]["content"][0] == Json({{"type", "text"}, {"text", "Looking."}}));
    CHECK(messages[1]["content"][1] ==
          Json({{"type", "tool_use"}, {"id", "toolu_1"}, {"name", "screenshot"}, {"input", Json::object()}}));
    const Json& result = messages[2]["content"][0];
    CHECK(result["type"] == "tool_result");
    CHECK(result["tool_use_id"] == "toolu_1");
    REQUIRE(result["content"].is_array()); // a screenshot goes as an image
    CHECK(result["content"][0]["text"] == R"({"bytes":3})");
    CHECK(result["content"][1]["source"] ==
          Json({{"type", "base64"}, {"media_type", "image/png"}, {"data", "UE5H"}}));
    CHECK_FALSE(result.contains("is_error"));
    CHECK(messages[3] == Json({{"role", "assistant"}, {"content", raw}}));
    // A stopped round's results and the next request are one user message, the results first.
    REQUIRE(messages[4]["content"].size() == 2);
    CHECK(messages[4]["content"][0]["tool_use_id"] == "toolu_2");
    CHECK(messages[4]["content"][0]["is_error"] == true);
    CHECK(messages[4]["content"][1]["text"] == "Try again");

    REQUIRE(body["tools"].size() == tools().size());
    for (const Json& t : body["tools"]) {
        CAPTURE(t["name"]);
        CHECK(t.value("strict", false) == (t["name"] != "propose"));
        CHECK(t.contains("input_schema"));
    }
    CHECK(findTool(body, "get_console")["input_schema"]["properties"]["limit"]["description"].get<std::string>().find(
              "at most 500") != std::string::npos);

    HttpHeaders headers = anthropicHeaders(config);
    CHECK(findHeader(headers, "x-api-key") == "test-key");
    CHECK(findHeader(headers, "anthropic-version") == "2026-10-21");
    CHECK(findHeader(headers, "anthropic-beta") == "server-side-fallback-2026-07-01,thinking-display-updates-2026-08-18");

    // Haiku 5.5 has no server-side fallback, and progress updates aren't documented for it: neither is asked for.
    config.model = "claude-haiku-5-5";
    body = anthropicRequestBody(request, config);
    CHECK_FALSE(body.contains("fallbacks"));
    CHECK(body["thinking"] == Json({{"type", "adaptive"}}));
    headers = anthropicHeaders(config);
    CHECK(findHeader(headers, "anthropic-beta").empty());

    // The same conversation gives the same bytes every time, so the cache and the thinking blocks stay valid.
    CHECK(anthropicRequestBody(request, config).dump() == body.dump());
}

TEST_CASE("anthropic: streams") {
    for (unsigned seed : {1u, 2u, 3u}) {
        CAPTURE(seed);
        std::vector<ProviderEvent> e = parse(fixture("text.sse"), seed);
        CHECK(textOf(e) == "Hello there.");
        REQUIRE(e.back().kind == Kind::Done);
        CHECK(e.back().stop == Stop::EndTurn);
        REQUIRE(e.back().raw.size() == 2);
        CHECK(e.back().raw[0] == Json::parse(R"({"type":"thinking","thinking":"","signature":"EqQBCkYIBxgCKkA-test-signature"})"));
        CHECK(e.back().raw[1] == Json::parse(R"({"type":"text","text":"Hello there."})"));

        e = parse(fixture("tool_call.sse"), seed);
        // The progress update shows in the reply, on its own paragraph.
        CHECK(textOf(e) == "Looking at the scene.\n\nChecking the top of the scene first.");
        const std::vector<Block> calls = callsOf(e);
        REQUIRE(calls.size() == 2);
        CHECK(calls[0].callId == "toolu_01");
        CHECK(calls[0].tool == "get_scene");
        CHECK(calls[0].input == Json::parse(R"({"depth":1})"));
        CHECK(calls[1].tool == "get_selection");
        CHECK(calls[1].input == Json::object()); // no arguments
        REQUIRE(e.back().kind == Kind::Done);
        CHECK(e.back().stop == Stop::ToolUse);
        REQUIRE(e.back().raw.size() == 4);
        CHECK(e.back().raw[1]["signature"] == "EqQBCkYIBxgCKkB-progress");
        CHECK(e.back().raw[1]["thinking"] == "Checking the top of the scene first.");
        CHECK(e.back().raw[2]["input"] == Json::parse(R"({"depth":1})"));

        // A refusal fallback partway through: the declined model's thinking and calls are taken back, the fallback
        // block stays where it was, and only the calls after it run.
        e = parse(fixture("fallback.sse"), seed);
        CHECK(textOf(e) == "Sure.\n\nHere is the scene.");
        const std::vector<Block> kept = callsOf(e);
        REQUIRE(kept.size() == 1);
        CHECK(kept[0].callId == "toolu_kept");
        REQUIRE(e.back().kind == Kind::Done);
        CHECK(e.back().stop == Stop::ToolUse);
        std::vector<std::string> types;
        for (const Json& b : e.back().raw) types.push_back(b["type"]);
        CHECK(types == std::vector<std::string>{"text", "fallback", "text", "tool_use"});
    }
    std::vector<ProviderEvent> e = parse(fixture("refusal.sse"), 1);
    REQUIRE(e.back().kind == Kind::Done);
    CHECK(e.back().stop == Stop::Refusal);

    e = parse(fixture("max_tokens.sse"), 1);
    CHECK(textOf(e) == "A very long");
    CHECK(e.back().stop == Stop::MaxTokens);

    e = parse(fixture("error.sse"), 1);
    CHECK(textOf(e) == "Let me");
    CHECK(e.back().kind == Kind::Error);
    CHECK(e.back().text == "Anthropic is overloaded right now. Try again in a moment.");

    e = parse(fixture("cut.sse"), 1); // the connection ended without message_stop
    CHECK(e.back().kind == Kind::Error);
    CHECK(e.back().text.find("cut off") != std::string::npos);

    e = parse(fixture("text.sse").substr(0, 200), 1, 200, "The connection timed out.");
    CHECK(e.back().text == "Couldn't reach Anthropic: The connection timed out.");

    // A tool input that isn't JSON: the call carries what came (the session answers with an error), and what goes
    // back keeps a valid block.
    const std::string bad =
        "event: content_block_start\ndata: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"tool_use\","
        "\"id\":\"t\",\"name\":\"get_scene\",\"input\":{}}}\n\n"
        "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"input_json_delta\","
        "\"partial_json\":\"{\\\"depth\\\": \"}}\n\n"
        "event: content_block_stop\ndata: {\"type\":\"content_block_stop\",\"index\":0}\n\n"
        "event: message_delta\ndata: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"tool_use\"}}\n\n"
        "event: message_stop\ndata: {\"type\":\"message_stop\"}\n\n";
    e = parse(bad, 1);
    REQUIRE(callsOf(e).size() == 1);
    CHECK(callsOf(e)[0].input.is_string());
    CHECK(e.back().raw[0]["input"] == Json::object());

    const std::string tooLong =
        "event: message_delta\ndata: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"model_context_window_exceeded\"}}\n\n"
        "event: message_stop\ndata: {\"type\":\"message_stop\"}\n\n";
    e = parse(tooLong, 1);
    CHECK(e.back().kind == Kind::Error);
    CHECK(e.back().text.find("too long") != std::string::npos);

    // Exactly one Done or Error, whatever follows.
    int ends = 0;
    for (const ProviderEvent& x : parse(fixture("text.sse") + fixture("error.sse"), 1))
        ends += x.kind == Kind::Done || x.kind == Kind::Error;
    CHECK(ends == 1);
}

TEST_CASE("anthropic: error replies say what to do") {
    const std::string model = "claude-opus-5-5";
    const auto err = [](const char* type, const char* message) {
        return Json({{"type", "error"}, {"error", {{"type", type}, {"message", message}}}}).dump();
    };
    CHECK(anthropicHttpError(401, {}, err("authentication_error", "invalid x-api-key"), model).find("Preferences > AI") !=
          std::string::npos);
    CHECK(anthropicHttpError(402, {}, err("billing_error", "Your credit balance is too low."), model)
              .find("Your credit balance is too low.") != std::string::npos);
    CHECK(anthropicHttpError(404, {}, err("not_found_error", "model: claude-opus-5-5"), model).find("can't use claude-opus-5-5") !=
          std::string::npos);
    CHECK(anthropicHttpError(429, {{"retry-after", "7"}}, err("rate_limit_error", "x"), model).find("Try again in 7 seconds") !=
          std::string::npos);
    CHECK(anthropicHttpError(529, {}, err("overloaded_error", "Overloaded"), model).find("overloaded") != std::string::npos);
    CHECK(anthropicHttpError(503, {}, "", model).find("HTTP 503") != std::string::npos);
    // A status before the stream: the body is the error.
    const std::vector<ProviderEvent> e = parse(err("invalid_request_error", "bad"), 1, 400);
    REQUIRE(e.size() == 1);
    CHECK(e[0].text == "Anthropic couldn't take the request (HTTP 400) (bad).");
}
