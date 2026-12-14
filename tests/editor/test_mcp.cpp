// Ayana MCP's protocol (M3-B0, D-164): both generations, tools/list, tools/call, errors, replies that come later.

#include "assist/Mcp.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::editor;
using assist::Json;

namespace {

// Answers read tools at once from a small scene; keeps propose's reply for later, as the editor does.
struct Host final : assist::McpHost {
    scene::Scene scene{"Test"};
    assist::ToolContext ctx;
    std::function<void(assist::ToolResult)> pending;
    std::string lastClient;
    Host() {
        scene.create("Player");
        ctx.scene = &scene;
    }
    void callTool(const assist::Tool& tool, const Json& arguments, const assist::McpClient& client,
                  std::function<void(assist::ToolResult)> reply) override {
        lastClient = client.display();
        if (tool.kind == assist::Tool::Kind::Read) return reply(assist::runReadTool(tool, arguments, ctx));
        pending = std::move(reply);
    }
};

struct Connection {
    Host host;
    assist::McpSession session{host, "0.1.0"};
    std::vector<Json> sent;
    assist::McpSend send = [this](const Json& m) { sent.push_back(m); };

    // Sends one message and returns the reply (null if none).
    Json call(const Json& message) {
        const usize before = sent.size();
        session.handle(message.dump(), send);
        return sent.size() > before ? sent.back() : Json();
    }
    Json request(int id, const char* method, Json params = Json::object()) {
        return call({{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", std::move(params)}});
    }
};

Json meta(const char* version = assist::kMcpLatest) {
    return {{"io.modelcontextprotocol/protocolVersion", version},
            {"io.modelcontextprotocol/clientInfo", {{"name", "codex"}, {"version", "1.0"}}},
            {"io.modelcontextprotocol/clientCapabilities", Json::object()}};
}

} // namespace

TEST_CASE("mcp: the 2025 handshake fixes the version and the client") {
    Connection c;
    const Json init = c.request(1, "initialize", {{"protocolVersion", "2025-06-18"},
                                                  {"capabilities", Json::object()},
                                                  {"clientInfo", {{"name", "claude-code"}, {"title", "Claude Code"}, {"version", "2.1"}}}});
    CHECK(init["id"] == 1);
    CHECK(init["result"]["protocolVersion"] == "2025-06-18");
    CHECK(init["result"]["capabilities"].contains("tools"));
    CHECK(init["result"]["serverInfo"]["name"] == "ayana-editor");
    CHECK_FALSE(std::string(init["result"]["instructions"]).empty());
    CHECK(c.session.handshake());
    CHECK(c.session.client().display() == "Claude Code");
    // The initialized notification gets no reply.
    CHECK(c.call({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}).is_null());

    const Json list = c.request(2, "tools/list");
    CHECK(list["result"]["tools"].size() == assist::tools().size());
    CHECK(list["result"]["tools"][0]["name"] == "get_project");
    CHECK_FALSE(list["result"].contains("resultType")); // a 2026 field
    CHECK(c.request(3, "ping")["result"] == Json::object());

    // An unknown version gets the newest handshake version.
    Connection d;
    CHECK(d.request(1, "initialize", {{"protocolVersion", "2024-01-01"}})["result"]["protocolVersion"] == "2025-11-25");
}

TEST_CASE("mcp: 2026-07-28 is stateless: server/discover, versions per request, resultType") {
    Connection c;
    const Json discover = c.request(1, "server/discover", {{"_meta", meta()}});
    CHECK(discover["result"]["supportedVersions"][0] == "2026-07-28");
    CHECK(discover["result"]["resultType"] == "complete");
    CHECK(discover["result"]["ttlMs"].is_number());
    CHECK(discover["result"]["cacheScope"] == "private");
    CHECK(discover["result"]["_meta"]["io.modelcontextprotocol/serverInfo"]["name"] == "ayana-editor");
    CHECK_FALSE(c.session.handshake());

    const Json list = c.request(2, "tools/list", {{"_meta", meta()}});
    CHECK(list["result"]["resultType"] == "complete");
    CHECK(list["result"]["tools"].size() == assist::tools().size());

    const Json bad = c.request(3, "tools/list", {{"_meta", meta("1900-01-01")}});
    CHECK(bad["error"]["code"] == -32022);
    CHECK(bad["error"]["data"]["requested"] == "1900-01-01");
    CHECK(bad["error"]["data"]["supported"].size() == 4);

    const Json call = c.request(4, "tools/call", {{"_meta", meta()}, {"name", "get_scene"}, {"arguments", Json::object()}});
    CHECK(call["result"]["resultType"] == "complete");
    CHECK(call["result"]["isError"] == false);
    CHECK(call["result"]["structuredContent"]["objects"][0]["name"] == "Player");
    CHECK(call["result"]["content"][0]["type"] == "text");
    CHECK(c.host.lastClient == "codex");
}

TEST_CASE("mcp: tool errors are results; protocol errors are JSON-RPC errors") {
    Connection c;
    c.request(1, "initialize", {{"protocolVersion", "2025-11-25"}});
    const Json toolError = c.request(2, "tools/call", {{"name", "get_entity"}, {"arguments", {{"target", "nope"}}}});
    CHECK(toolError["result"]["isError"] == true);
    CHECK(std::string(toolError["result"]["content"][0]["text"]).find("no object with Guid") != std::string::npos);

    CHECK(c.request(3, "tools/call", {{"name", "fly"}})["error"]["code"] == -32602);
    CHECK(c.request(4, "tools/call", {{"name", "get_scene"}, {"arguments", 5}})["error"]["code"] == -32602);
    CHECK(c.request(5, "resources/list")["error"]["code"] == -32601);

    std::vector<Json> out;
    const assist::McpSend keep = [&](const Json& m) { out.push_back(m); };
    c.session.handle("{not json", keep);
    c.session.handle("[1, 2]", keep);
    c.session.handle(R"({"jsonrpc": "1.0", "id": 7, "method": "ping"})", keep);
    REQUIRE(out.size() == 3);
    CHECK(out[0]["error"]["code"] == -32700);
    CHECK(out[1]["error"]["code"] == -32600);
    CHECK(out[2]["error"]["code"] == -32600);
    CHECK(out[2]["id"] == 7);
}

TEST_CASE("mcp: a proposal's reply comes later, with the request's id") {
    Connection c;
    c.request(1, "initialize", {{"protocolVersion", "2025-11-25"}});
    const Json now = c.request(9, "tools/call", {{"name", "propose"}, {"arguments", {{"operations", Json::array()}}}});
    CHECK(now.is_null()); // no reply until the user decides
    CHECK(c.sent.size() == 1); // the initialize reply only
    REQUIRE(c.host.pending);
    c.host.pending({{{"status", "accepted"}}, ""});
    REQUIRE(c.sent.size() == 2);
    CHECK(c.sent.back()["id"] == 9);
    CHECK(c.sent.back()["result"]["structuredContent"]["status"] == "accepted");
}

TEST_CASE("mcp: a picture goes with the answer as base64 PNG content") {
    Connection c;
    c.request(1, "initialize", {{"protocolVersion", "2025-11-25"}});
    c.request(2, "tools/call", {{"name", "propose"}, {"arguments", {{"operations", Json::array()}}}});
    REQUIRE(c.host.pending);
    c.host.pending({{{"path", "shot.png"}}, "", std::string("abcd")}); // "abcd": one full group and a padded one
    const Json& content = c.sent.back()["result"]["content"];
    REQUIRE(content.size() == 2);
    CHECK(content[1]["type"] == "image");
    CHECK(content[1]["mimeType"] == "image/png");
    CHECK(content[1]["data"] == "YWJjZA==");
}
