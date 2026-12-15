// The OpenAI provider without the network (M3-B1 step 6): the request body, the strict schemas of every tool, the
// error messages, and streams (tests/assist/fixtures/openai/*.sse) parsed in pieces of every size.

#include "assist/OpenAI.h"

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
    std::ifstream f(std::string(AYANA_TEST_FIXTURES) + "/openai/" + name, std::ios::binary);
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
    OpenAIStreamParser parser(allTools(), "gpt-6.2-sol");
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

// Strict mode's rules (OpenAI's structured outputs guide), checked on a converted schema.
void checkStrict(const Json& s, const std::string& where) {
    CAPTURE(where);
    REQUIRE(s.is_object());
    for (const char* banned : {"default", "oneOf", "allOf", "not", "if", "then", "else"}) CHECK_FALSE(s.contains(banned));
    if (s.contains("properties")) {
        CHECK(s.value("additionalProperties", true) == false);
        std::vector<std::string> keys, required;
        for (const auto& [k, v] : s["properties"].items()) {
            keys.push_back(k);
            checkStrict(v, where + "." + k);
        }
        for (const Json& r : s.value("required", Json::array())) required.push_back(r.get<std::string>());
        std::ranges::sort(keys);
        std::ranges::sort(required);
        CHECK(keys == required); // every property is required
    }
    if (s.contains("items")) checkStrict(s["items"], where + "[]");
    if (s.contains("anyOf"))
        for (const Json& sub : s["anyOf"]) checkStrict(sub, where + "|");
}

} // namespace

TEST_CASE("openai: every tool converts to strict mode, except propose's open fields") {
    for (const Tool& tool : tools()) {
        CAPTURE(tool.name);
        const std::optional<Json> strict = openAIStrictSchema(tool.inputSchema);
        if (tool.name == "propose") {
            CHECK_FALSE(strict); // "fields" takes any component's values
            continue;
        }
        REQUIRE(strict);
        checkStrict(*strict, tool.name);
    }
    // An optional property becomes nullable; the nulls are taken out again before the tool runs.
    const Json schema = Json::parse(R"({"type":"object","properties":{"root":{"type":"string"},"depth":{"type":"integer"},
        "kind":{"type":"string","enum":["a","b"]}},"required":["depth"],"additionalProperties":false})");
    const Json strict = *openAIStrictSchema(schema);
    CHECK(strict["properties"]["root"]["type"] == Json::array({"string", "null"}));
    CHECK(strict["properties"]["depth"]["type"] == "integer");
    CHECK(strict["properties"]["kind"]["enum"].back().is_null());
    CHECK(stripAddedNulls(Json::parse(R"({"root":null,"depth":2,"kind":null})"), schema) == Json::parse(R"({"depth":2})"));
    // A property whose schema allows null keeps it: propose's "parent": null means the scene root.
    const Json parent = Json::parse(R"({"type":"object","properties":{"parent":{"type":["string","null"]}}})");
    CHECK(stripAddedNulls(Json::parse(R"({"parent":null})"), parent) == Json::parse(R"({"parent":null})"));
}

TEST_CASE("openai: the request body") {
    ProviderRequest request;
    request.system = "You are Ayana Assist.";
    request.tools = allTools();
    Turn user{Turn::Role::User, {Block::textBlock("[Editor note] earlier"), Block::textBlock("Make a crate")}, {}, {}};
    Turn assistant{Turn::Role::Assistant, {Block::textBlock("Looking.")}, {}, {}};
    Block call;
    call.kind = Block::Kind::ToolCall;
    call.callId = "call_1";
    call.tool = "screenshot";
    call.input = Json::object();
    assistant.blocks.push_back(call);
    Block shot;
    shot.kind = Block::Kind::ToolResult;
    shot.callId = "call_1";
    shot.text = R"({"bytes":3})";
    shot.imagePng = "PNG";
    Turn results{Turn::Role::ToolResults, {shot}, {}, {}};
    // A reply OpenAI gave earlier goes back exactly as it came, encrypted reasoning and all.
    const Json raw = Json::parse(R"([{"id":"rs_1","type":"reasoning","summary":[],"encrypted_content":"enc"},
        {"id":"msg_1","type":"message","role":"assistant","content":[{"type":"output_text","text":"Done.","annotations":[]}]}])");
    Turn replayed{Turn::Role::Assistant, {Block::textBlock("Done.")}, raw, "OpenAI"};
    request.turns = {user, assistant, results, replayed};

    OpenAIConfig config;
    config.model = "gpt-6.3-astra";
    config.effort = "high";
    const Json body = openAIRequestBody(request, config);
    CHECK(body["model"] == "gpt-6.3-astra");
    CHECK(body["instructions"] == "You are Ayana Assist.");
    CHECK(body["stream"] == true);
    CHECK(body["store"] == false);
    CHECK(body["tool_choice"] == "auto");
    CHECK(body["reasoning"]["effort"] == "high");
    CHECK(body["include"] == Json::array({"reasoning.encrypted_content"}));

    const Json& input = body["input"];
    REQUIRE(input.size() == 6);
    CHECK(input[0]["role"] == "user");
    CHECK(input[0]["content"].size() == 2);
    CHECK(input[0]["content"][1] == Json({{"type", "input_text"}, {"text", "Make a crate"}}));
    CHECK(input[1] == Json({{"role", "assistant"}, {"content", "Looking."}}));
    CHECK(input[2] == Json({{"type", "function_call"}, {"call_id", "call_1"}, {"name", "screenshot"}, {"arguments", "{}"}}));
    CHECK(input[3]["type"] == "function_call_output");
    CHECK(input[3]["call_id"] == "call_1");
    REQUIRE(input[3]["output"].is_array()); // a screenshot goes as an image
    CHECK(input[3]["output"][0]["text"] == R"({"bytes":3})");
    CHECK(input[3]["output"][1]["image_url"] == "data:image/png;base64,UE5H");
    CHECK(input[4] == raw[0]);
    CHECK(input[5] == raw[1]);

    REQUIRE(body["tools"].size() == tools().size());
    for (const Json& t : body["tools"]) {
        CAPTURE(t["name"]);
        CHECK(t["type"] == "function");
        CHECK(t["strict"] == (t["name"] != "propose"));
    }
}

TEST_CASE("openai: streams") {
    for (unsigned seed : {1u, 2u, 3u}) {
        CAPTURE(seed);
        std::vector<ProviderEvent> e = parse(fixture("text.sse"), seed);
        CHECK(textOf(e) == "Hello there.");
        REQUIRE(e.back().kind == Kind::Done);
        CHECK(e.back().stop == Stop::EndTurn);
        CHECK(e.back().raw.size() == 1);

        e = parse(fixture("tool_call.sse"), seed);
        CHECK(textOf(e) == "Looking at the scene.");
        std::vector<ProviderEvent> calls;
        for (const ProviderEvent& x : e)
            if (x.kind == Kind::ToolCall) calls.push_back(x);
        REQUIRE(calls.size() == 1);
        CHECK(calls[0].call.callId == "call_1");
        CHECK(calls[0].call.tool == "get_scene");
        CHECK(calls[0].call.input == Json::parse(R"({"depth":1})")); // strict mode's nulls taken out
        REQUIRE(e.back().kind == Kind::Done);
        CHECK(e.back().stop == Stop::ToolUse);
        REQUIRE(e.back().raw.size() == 3); // reasoning, message, call: sent back next time
        CHECK(e.back().raw[0]["encrypted_content"] == "gAAAAB-test-encrypted");
    }
    std::vector<ProviderEvent> e = parse(fixture("incomplete.sse"), 1);
    CHECK(e.back().kind == Kind::Done);
    CHECK(e.back().stop == Stop::MaxTokens);

    e = parse(fixture("refusal.sse"), 1);
    CHECK(textOf(e) == "I can't help with that.");
    CHECK(e.back().stop == Stop::Refusal);

    e = parse(fixture("failed.sse"), 1);
    CHECK(e.back().kind == Kind::Error);
    CHECK(e.back().text.find("The server had an error.") != std::string::npos);

    e = parse(fixture("error.sse"), 1);
    CHECK(e.back().kind == Kind::Error);
    CHECK(e.back().text.find("Rate limit reached.") != std::string::npos);

    e = parse(fixture("cut.sse"), 1); // the connection ended without a last event
    CHECK(e.back().kind == Kind::Error);
    CHECK(e.back().text.find("cut off") != std::string::npos);

    e = parse(fixture("text.sse").substr(0, 200), 1, 200, "The connection timed out.");
    CHECK(e.back().text == "Couldn't reach OpenAI: The connection timed out.");

    // Exactly one Done or Error, whatever follows.
    int ends = 0;
    for (const ProviderEvent& x : parse(fixture("text.sse") + fixture("failed.sse"), 1))
        ends += x.kind == Kind::Done || x.kind == Kind::Error;
    CHECK(ends == 1);
}

TEST_CASE("openai: error replies say what to do") {
    const std::string model = "gpt-6.2-sol";
    CHECK(openAIHttpError(401, {}, R"({"error":{"message":"Incorrect API key provided","type":"invalid_request_error"}})", model)
              .find("Preferences > AI") != std::string::npos);
    CHECK(openAIHttpError(404, {}, R"({"error":{"code":"model_not_found","message":"x"}})", model).find("can't use gpt-6.2-sol") !=
          std::string::npos);
    CHECK(openAIHttpError(429, {{"retry-after", "7"}}, R"({"error":{"code":"rate_limit_exceeded","message":"x"}})", model)
              .find("Try again in 7 seconds") != std::string::npos);
    CHECK(openAIHttpError(429, {}, R"({"error":{"code":"insufficient_quota","message":"You exceeded your quota."}})", model)
              .find("out of credit") != std::string::npos);
    CHECK(openAIHttpError(503, {}, "", model).find("HTTP 503") != std::string::npos);
    // A status before the stream: the body is the error.
    const std::vector<ProviderEvent> e = parse(R"({"error":{"message":"bad","type":"invalid_request_error"}})", 1, 400);
    REQUIRE(e.size() == 1);
    CHECK(e[0].text == "OpenAI couldn't take the request (HTTP 400) (bad).");
}
